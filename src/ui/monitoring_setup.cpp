#include "ui/monitoring_commands.h"

#include "application/monitoring_analysis.h"
#include "application/monitoring_report.h"
#include "ui/analysis_setup_dialog.h"
#include "ui/app_ui_tr.h"
#include "ui/monitoring_task.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>

#include <algorithm>

namespace analysis_commands {
namespace {

using namespace datalab::application;
using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;
using datalab::ui::ui_tr;

QString issue(const std::string& code)
{
    return ui_tr(QString::fromStdString(monitoring_message(code)));
}

void initial_integer(AnalysisSetupDialog& dialog, const char* id, int value)
{
    auto* spin = dialog.findChild<QSpinBox*>(id);
    spin->setValue(value);
    spin->setProperty("defaultValue", spin->value());
    spin->setToolTip(spin->accessibleName() + ui_tr("，默认值：") + QString::number(spin->value()));
}

void setup_shift(AnalysisSetupDialog& dialog, std::size_t rows)
{
    initial_integer(dialog, "min_segment", static_cast<int>(std::clamp<std::size_t>(rows / 4, 2, 10)));
    auto* range = dialog.findChild<QLineEdit*>("shift_rows");
    range->setMaxLength(40);
    range->setPlaceholderText(ui_tr("留空用全表，例 21-80（含首尾）"));
    range->setToolTip(ui_tr("按工作表原始行号指定连续区间。框选单元格不会限定分析范围。"));
    auto* choice = dialog.findChild<QComboBox*>("penalty_mode");
    auto* penalty = dialog.findChild<QLineEdit*>("shift_penalty");
    penalty->setPlaceholderText(ui_tr("正数，单位为测量单位的平方"));
    penalty->setMaxLength(40);
    dialog.set_run_button_text(ui_tr("检测变点"));
    const auto update = [&dialog, choice] {
        const bool manual = choice->currentData() == "manual";
        dialog.set_input_visible("shift_penalty", manual);
        dialog.set_description(manual
            ? ui_tr("按工作表顺序分析，标签不参与排序。惩罚越大，保留的变点通常越少。")
            : ui_tr("按工作表行序分析，标签只用于回查。自动惩罚取决于相邻差值，正自相关可能导致过多分段。"));
    };
    QObject::connect(choice, &QComboBox::currentIndexChanged, &dialog, update);
    QObject::connect(choice, &QComboBox::currentIndexChanged, &dialog, [&dialog, penalty] {
        QTimer::singleShot(0, &dialog, [&dialog, penalty] {
            if (!penalty->isVisible()) return;
            if (auto* scroll = dialog.findChild<QScrollArea*>()) scroll->ensureWidgetVisible(penalty);
            penalty->setFocus();
            penalty->selectAll();
        });
    });
    update();
}

QPushButton* action(QHBoxLayout* row, const char* id, const char* caption)
{
    auto* button = new QPushButton(ui_tr(caption));
    button->setObjectName(id);
    button->setAutoDefault(false);
    button->setMinimumHeight(32);
    row->addWidget(button);
    return button;
}

QString file_filter()
{
    return ui_tr("DataLab T² 基准 (*.dlt2)");
}

void save_from_prefix(AnalysisSetupDialog& dialog, const DataTable& table, AnalysisConfiguration c)
{
    c.variable_columns.clear();
    for (const int index : dialog.role_indices("variables"))
        if (index >= 0) c.variable_columns.push_back(static_cast<std::size_t>(index));
    c.historical_t2 = {};
    c.historical_t2.history_end = dialog.line_text("history_end").toUInt();
    c.historical_t2.label = dialog.line_text("history_label").trimmed().toStdString();
    const auto reference = run_monitoring_work(table.rows.size(), [&] {
        return build_t2_reference(table, c);
    });
    if (!reference.error.empty()) {
        dialog.set_field_error("history_end", issue(reference.error));
        return;
    }
    QFileDialog chooser(&dialog, ui_tr("保存历史基准"), {}, file_filter());
    chooser.setAcceptMode(QFileDialog::AcceptSave);
    chooser.setDefaultSuffix("dlt2");
    if (chooser.exec() != QDialog::Accepted || chooser.selectedFiles().isEmpty()) return;

    const auto error = save_baseline(chooser.selectedFiles().front(), encode_t2_reference(reference));
    if (!error.isEmpty()) {
        QMessageBox::warning(&dialog, ui_tr("无法保存基准"), error);
        return;
    }
    dialog.clear_errors();
    QMessageBox::information(&dialog, ui_tr("基准已保存"),
        ui_tr("基准 %1\n有效历史行 %2，跳过 %3 行。\n文件仅包含统计量、列名和基准信息。")
            .arg(QString::fromStdString(reference.id)).arg(reference.model.count).arg(reference.skipped));
}

QString prefix_description(int last, std::size_t n)
{
    if (static_cast<std::size_t>(last) == n)
        return ui_tr("整表用于建立基准。请点“保存基准”，再到待测工作表载入。");
    if (static_cast<std::size_t>(last) > n)
        return ui_tr("基准末行超出了工作表范围。当前有 %1 行。").arg(n);
    return ui_tr("历史行 1–%1，待测行 %2–%3。先分区，再跳过不完整行。请将单位写入列名。")
        .arg(last).arg(last + 1).arg(n);
}

QString saved_description(const QLineEdit* payload)
{
    if (payload->text().isEmpty())
        return ui_tr("载入文件后按列名自动匹配。核对单位后监控当前整表，基准不会更新。");
    const auto ref = decode_t2_reference(payload->text().toStdString());
    if (!ref.error.empty()) return issue(ref.error);
    const auto label = QString::fromStdString(ref.label).simplified();
    const auto id = QString::fromStdString(ref.id);
    return ui_tr("基准 %1，历史 %2 行，%3 个变量。监控当前整表，请核对单位。")
        .arg(label.isEmpty() ? id : label + " · " + id, QString::number(ref.model.count),
             QString::number(ref.columns.size()));
}

void setup_history(AnalysisSetupDialog& dialog, const DataTable& table, const AnalysisConfiguration& c)
{
    const auto n = table.rows.size();
    initial_integer(dialog, "history_end", static_cast<int>(std::clamp<std::size_t>(n * 2 / 3, 1, 1000000)));
    auto* end = dialog.findChild<QSpinBox*>("history_end");
    auto* label = dialog.findChild<QLineEdit*>("history_label");
    auto* mode = dialog.findChild<QComboBox*>("baseline_source");
    label->setPlaceholderText(ui_tr("可选，如 2026-12 A 批"));
    label->setMaxLength(64);
    auto* alpha = dialog.findChild<QDoubleSpinBox*>("monitor_alpha");
    alpha->setSingleStep(0.001);
    const auto risk = ui_tr("α 是在控时单个新点的名义误报概率。一批内至少一次误报的概率通常更高。");
    alpha->setAccessibleDescription(risk);
    alpha->setToolTip(alpha->toolTip() + "\n" + risk);
    dialog.set_run_button_text(ui_tr("开始监控"));

    // A hidden snapshot field participates in restore/reset but is deliberately
    // absent from the human-readable command settings and contains no file path.
    auto* payload = qobject_cast<QLineEdit*>(dialog.add_input({"baseline_payload", {}, {}}));
    payload->setMaxLength(static_cast<int>(reference_byte_limit));
    payload->setReadOnly(true);
    dialog.set_input_visible("baseline_payload", false);
    auto* actions = new QWidget(&dialog);
    auto* row = new QHBoxLayout(actions);
    row->setContentsMargins(0, 0, 0, 0);
    auto* all = action(row, "baseline_all", "使用整表");
    auto* save = action(row, "baseline_save", "保存基准…");
    auto* open = action(row, "baseline_open", "载入基准…");
    row->addStretch();
    dialog.add_action_row(actions);

    const auto update = [=, &dialog] {
        const bool saved = mode->currentData() == "saved";
        dialog.set_input_visible("history_end", !saved);
        dialog.set_input_visible("history_label", !saved);
        all->setVisible(!saved);
        all->setEnabled(n > 0 && n <= 1000000);
        save->setVisible(!saved);
        open->setVisible(saved);
        if (!saved) payload->clear();
        dialog.set_description(saved ? saved_description(payload) : prefix_description(end->value(), n));
    };
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, update);
    QObject::connect(end, &QSpinBox::valueChanged, &dialog, update);
    QObject::connect(payload, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(all, &QPushButton::clicked, &dialog, [end, n] { end->setValue(static_cast<int>(n)); });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&dialog, &table, c] {
        save_from_prefix(dialog, table, c);
    });
    QObject::connect(open, &QPushButton::clicked, &dialog, [&dialog, &table] {
        const auto file = QFileDialog::getOpenFileName(&dialog, ui_tr("载入历史基准"), {}, file_filter());
        if (file.isEmpty()) return;
        const auto error = load_baseline(dialog, table, file);
        if (!error.isEmpty()) dialog.set_field_error("baseline_source", error);
    });
    update();
}

}  // namespace

QString load_baseline(AnalysisSetupDialog& dialog, const DataTable& table, const QString& path)
{
    // Once a new file is chosen, an error must never silently reuse the old model.
    dialog.findChild<QLineEdit*>("baseline_payload")->clear();
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) return input.errorString();
    const auto bytes = input.read(static_cast<qint64>(reference_byte_limit) + 1);
    if (input.error() != QFileDevice::NoError) return input.errorString();
    const auto reference = decode_t2_reference(bytes.toStdString());
    if (!reference.error.empty()) return issue(reference.error);

    QList<int> matching;
    for (const auto& name : reference.columns) {
        if (std::count(table.columns.begin(), table.columns.end(), name) != 1)
            return ui_tr("工作表缺少唯一的基准列“%1”。请核对名称和单位。").arg(QString::fromStdString(name));
        const auto it = std::find(table.columns.begin(), table.columns.end(), name);
        matching.push_back(static_cast<int>(it - table.columns.begin()));
    }
    dialog.clear_errors();
    dialog.findChild<QComboBox*>("baseline_source")->setCurrentIndex(1);
    dialog.findChild<QListWidget*>("variables")->clear();
    dialog.preselect_columns(matching);
    dialog.findChild<QLineEdit*>("baseline_payload")->setText(
        QString::fromStdString(encode_t2_reference(reference)));
    return {};
}

QString save_baseline(const QString& path, const std::string& model_json)
{
    const auto reference = decode_t2_reference(model_json);
    if (!reference.error.empty()) return issue(reference.error);
    QSaveFile file(path);
    const auto data = QByteArray::fromStdString(model_json);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return file.errorString();
    return {};
}

void setup_monitoring(AnalysisSetupDialog& dialog, const QString& id, const DataTable& table,
                      const AnalysisConfiguration& defaults)
{
    dialog.set_help_entry(id);
    if (auto* description = dialog.findChild<QLabel*>("dialog_description"))
        description->setTextFormat(Qt::PlainText);
    if (auto* scroll = dialog.findChild<QScrollArea*>("analysis_settings_scroll")) {
        scroll->viewport()->setAutoFillBackground(false);
        scroll->widget()->setAutoFillBackground(false);
    }
    dialog.resize(880, id == "mean_shift_pelt" ? 600 : 650);
    if (id == "historical_t2") setup_history(dialog, table, defaults);
    if (id == "mean_shift_pelt") setup_shift(dialog, table.rows.size());
}

void collect_monitoring(const AnalysisSetupDialog& dialog, const DataTable& table, AnalysisIntent& intent)
{
    if (intent.command_id != "historical_t2" && intent.command_id != "mean_shift_pelt") return;
    intent.inputs["worksheet_rows"] = std::to_string(table.rows.size());
    if (intent.line_text("baseline_source") != "saved") return;
    auto& model = intent.inputs["baseline_payload"];
    model = dialog.line_text("baseline_payload").toStdString();
    const auto ref = decode_t2_reference(model);
    std::vector<std::string> names;
    for (const auto i : intent.roles["variables"])
        if (i < table.columns.size()) names.push_back(table.columns[i]);
    if (names != ref.columns) intent.inputs["column_mismatch"] = "1";
}

}  // namespace analysis_commands
