#include "mes_shell_widget.h"

#include "mes/result_table_builder.h"
#include "ui/batch_query_page.h"
#include "ui/batch_cross_station_page.h"
#include "ui/preset_library_page.h"
#include "ui/cross_station_page.h"
#include "ui/table_copy.h"

#include <QComboBox>
#include <QEvent>
#include <QFileOpenEvent>
#include <QDateTime>
#include <QDebug>
#include <QFileInfo>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMessageBox>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QSizePolicy>
#include <QSplitter>
#include <QStatusBar>
#include <QSysInfo>
#include <QToolButton>
#include <QIntValidator>
#include <QVBoxLayout>
#include <QWidget>

namespace {

ApiResult local_failure(const QString& message) {
    ApiResult result;
    result.fail_description = message;
    return result;
}

bool integer_value(const QString& text, int* value) {
    bool ok = false;
    const int parsed = text.toInt(&ok);
    if (ok && value != nullptr) {
        *value = parsed;
    }
    return ok;
}

QString field_value(const MesShellWidget::ApiPage& page, int index) {
    return index >= 0 && index < page.fields.size()
        ? page.fields.at(index)->text().trimmed() : QString{};
}

bool is_hidden_api(const QString& english_name) {
    static const QSet<QString> kHidden = {
        QStringLiteral("AutoGenerateSsn"),
        QStringLiteral("SSN_LINK"),
        QStringLiteral("GetTestItemValue"),
        QStringLiteral("GetMoSn"),
        QStringLiteral("RoutingUpdate"),
        QStringLiteral("QueryMOList"),
        QStringLiteral("GetMoInfo"),
        QStringLiteral("GetMoProcessInfo"),
        QStringLiteral("AutomaticCheckList"),
        QStringLiteral("FlexibleLink"),
        QStringLiteral("SnLinkCover"),
    };
    return kHidden.contains(english_name);
}

}  // namespace

MesShellWidget::MesShellWidget(QWidget* parent)
    : QWidget(parent)
    , service_(config_, this)
    , preset_repository_(this)
    , api_list_(new QListWidget(this))
    , page_stack_(new QStackedWidget(this))
    , invoke_button_(new QPushButton(QStringLiteral("调用当前接口"), this))
    , status_label_(new QLabel(QStringLiteral("状态：就绪"), this))
    , result_table_(new QTableWidget(this))
    , json_toggle_button_(new QToolButton(this))
    , json_panel_(nullptr)
    , result_view_(new QTextEdit(this))
    , result_splitter_(nullptr) {
    resize(1200, 820);

    auto* root_layout = new QVBoxLayout(this);
    root_layout->setContentsMargins(0, 0, 0, 0);

    api_list_->setMinimumWidth(200);
    api_list_->setMaximumWidth(260);
    api_list_->setSpacing(2);

    create_api_page(QStringLiteral("获取工单列表"), QStringLiteral("QueryMOList"),
        QStringLiteral("获取 MES 工单列表。Factory / Employee No 使用默认值。"),
        {QStringLiteral("GetDataType（默认0）"), QStringLiteral("MoType（默认0）"),
         QStringLiteral("LineName（可为空）")});
    create_api_page(QStringLiteral("查询线段组站"), QStringLiteral("QueryLineInfo"),
        QStringLiteral("查询指定线别的段、组、站信息。"),
        {QStringLiteral("LineName（可填ALL）")});
    create_api_page(QStringLiteral("治具使用次数"), QStringLiteral("JigUseTimes"),
        QStringLiteral("查询治具使用次数。"),
        {QStringLiteral("Cover SN / Fixture ID"), QStringLiteral("LineName（可为空）")});
    create_api_page(QStringLiteral("查询序号信息"), QStringLiteral("GetSnInfo"),
        QStringLiteral("根据 SN / MAC / CASE / SHIPPING 查询序号详细信息。"),
        {QStringLiteral("SN")});
    create_api_page(QStringLiteral("查询途程记录"), QStringLiteral("GetSnRouteInfo"),
        QStringLiteral("查询序号已经过的途程信息。"),
        {QStringLiteral("SN（内部序号）")});
    create_api_page(QStringLiteral("查询连片子板"), QStringLiteral("PanelSubsnQuery"),
        QStringLiteral("根据基板或子板序号查询所有连片子板。"),
        {QStringLiteral("Panel SN 或 SubSN")});
    create_api_page(QStringLiteral("自动生成客户序号"), QStringLiteral("AutoGenerateSsn"),
        QStringLiteral("先自动调用 GetSnInfo，再生成客户序号。"),
        {QStringLiteral("SN"), QStringLiteral("EncryptType")});
    create_api_page(QStringLiteral("客户序号关联"), QStringLiteral("SSN_LINK"),
        QStringLiteral("先自动调用 GetSnInfo，再关联客户序号。"),
        {QStringLiteral("SN"), QStringLiteral("SSN")});
    create_api_page(QStringLiteral("查询测试值"), QStringLiteral("TestValueQuery"),
        QStringLiteral("先自动调用 GetSnInfo 取内部序号，再用输入的 WipGroup 查询测试值。"),
        {QStringLiteral("SN"), QStringLiteral("WipGroup"), QStringLiteral("TestItem"),
         QStringLiteral("TestSpec（必填，与 TestItem 独立）")});
    create_api_page(QStringLiteral("查询打印测试项"), QStringLiteral("GetTestItemValue"),
        QStringLiteral("查询需要单独上传/打印的测试项目。"),
        {QStringLiteral("Model"), QStringLiteral("Group")});
    create_api_page(QStringLiteral("获取工单序号"), QStringLiteral("GetMoSn"),
        QStringLiteral("先自动调用 GetSnInfo，再获取内部/客户序号。"),
        {QStringLiteral("SN"), QStringLiteral("SnType（0内部/1客户）"),
         QStringLiteral("ReturnValue（必须大于0）")});
    create_api_page(QStringLiteral("查询站点数量"), QStringLiteral("GetStationQty"),
        QStringLiteral("先输入 SN 并点击「获取SN信息」填充参数；参数可自由修改，"
                       "再点击「调用当前接口」查询站点 PASS/FAIL 数量。"),
        {QStringLiteral("SN"), QStringLiteral("工单（MO）"), QStringLiteral("机种（Model）"),
         QStringLiteral("线（WipLine）"), QStringLiteral("段（WipSection）"),
         QStringLiteral("组（WipGroup）"), QStringLiteral("站（WipStation）")});
    create_api_page(QStringLiteral("查询工单信息"), QStringLiteral("GetMoInfo"),
        QStringLiteral("根据工单查询目标数量、客户代码等信息。"),
        {QStringLiteral("MoType（默认0）"), QStringLiteral("MO")});
    create_api_page(QStringLiteral("查询工单生产信息"), QStringLiteral("GetMoProcessInfo"),
        QStringLiteral("先自动调用 GetSnInfo，再查询工单各站 PASS/FAIL。"),
        {QStringLiteral("SN"), QStringLiteral("OpCodeFlag（默认0）")});
    create_api_page(QStringLiteral("检查产品途程"), QStringLiteral("RoutingCheck"),
        QStringLiteral("先自动调用 GetSnInfo，再检查途程是否正确。"),
        {QStringLiteral("SN")});
    create_api_page(QStringLiteral("自动检查清单"), QStringLiteral("AutomaticCheckList"),
        QStringLiteral("先自动调用 GetSnInfo。JSON 参数填写 CHECKVALUE 对象。"),
        {QStringLiteral("SN")}, true);
    create_api_page(QStringLiteral("过站上传测试结果"), QStringLiteral("RoutingUpdate"),
        QStringLiteral("先自动调用 GetSnInfo。下方 JSON 可填写二维 testData 数组。"),
        {QStringLiteral("SN"), QStringLiteral("ErrorCode"), QStringLiteral("Result（PASS/FAIL）"),
         QStringLiteral("Employee"), QStringLiteral("MachineNo"),
         QStringLiteral("TestProgram"), QStringLiteral("TestDesc"),
         QStringLiteral("SubTestProgram"), QStringLiteral("SubTestProgramVersion"),
         QStringLiteral("JIG1"), QStringLiteral("JIG2"), QStringLiteral("JIG3"),
         QStringLiteral("ErrorMark")}, true, true);
    create_api_page(QStringLiteral("灵活关联"), QStringLiteral("FlexibleLink"),
        QStringLiteral("先自动调用 GetSnInfo，再执行灵活 Link。"),
        {QStringLiteral("SN"), QStringLiteral("LinkType"),
         QStringLiteral("SnList（用分号分隔）")});
    create_api_page(QStringLiteral("查询灵活关联"), QStringLiteral("QueryFlexibleLink"),
        QStringLiteral("先自动调用 GetSnInfo，再查询灵活 Link 信息。"),
        {QStringLiteral("SN"), QStringLiteral("Group（可为空）")});
    create_api_page(QStringLiteral("产品关联盖板"), QStringLiteral("SnLinkCover"),
        QStringLiteral("先自动调用 GetSnInfo，再关联盖板。"),
        {QStringLiteral("SN"), QStringLiteral("CoverSN"),
         QStringLiteral("SnList（用分号分隔）")});
    create_api_page(QStringLiteral("单独上传测试项"), QStringLiteral("UpLoadTestItem"),
        QStringLiteral("请手动填写 SN、MO、Model、Line、Section、Group、Station 和 10 项测试数据；")
            + QStringLiteral("测试开始时间和结束时间在上传时自动填入当前时间。"),
        {QStringLiteral("SN"), QStringLiteral("MO"), QStringLiteral("Model"),
         QStringLiteral("Line"), QStringLiteral("Section"), QStringLiteral("Group"),
         QStringLiteral("Station"), QStringLiteral("测试项目名称"),
         QStringLiteral("测试参数类型（I/O）"), QStringLiteral("测试参数名称"),
         QStringLiteral("单位"), QStringLiteral("测试参数上限值"),
         QStringLiteral("测试参数下限值"),
         QStringLiteral("测试参数判定结果（0通过/1失败）"), QStringLiteral("测试参数值"),
         QStringLiteral("备注"), QStringLiteral("测试项判定结果（0通过/1失败）")},
        false, true);
    create_api_page(QStringLiteral("关键件关联"), QStringLiteral("KeyPartLink"),
        QStringLiteral("先自动调用 GetSnInfo，再执行关键件关联。"),
        {QStringLiteral("SN"), QStringLiteral("Flag（默认0）")});
    create_api_page(QStringLiteral("按盖板查询"), QStringLiteral("CoverSnQuery"),
        QStringLiteral("根据盖板 SN 查询关联信息。"),
        {QStringLiteral("Cover SN")});
    create_api_page(QStringLiteral("按Case查询序号"), QStringLiteral("QuerrySnByCase"),
        QStringLiteral("根据 Case 序号查询内部序号。"),
        {QStringLiteral("Case SN")});

    batch_page_ = new BatchQueryPage(&service_, &preset_repository_, this);
    batch_page_->setProperty("chineseName", QStringLiteral("批量查询导出"));
    batch_page_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    ApiPage batch_page_entry;
    batch_page_entry.english_name = QStringLiteral("BatchQueryExport");
    batch_page_entry.widget = batch_page_;
    batch_page_entry.is_batch_page = true;
    pages_.prepend(batch_page_entry);
    page_stack_->insertWidget(0, batch_page_);

    connect(batch_page_, &BatchQueryPage::running_changed, this,
            &MesShellWidget::on_batch_running_changed);


    QString preset_error;
    if (!preset_repository_.open(&preset_error)) {
        QMessageBox::warning(this, QStringLiteral("测试项库"),
                             QStringLiteral("无法打开测试项库数据库：%1").arg(preset_error));
    }
    PresetLibraryPage* preset_library_widget =
        new PresetLibraryPage(&preset_repository_, this);
    ApiPage preset_library_page;
    preset_library_page.english_name = QStringLiteral("PresetLibrary");
    preset_library_page.widget = preset_library_widget;
    preset_library_page.is_preset_page = true;
    pages_.insert(1, preset_library_page);
    page_stack_->insertWidget(1, preset_library_widget);

    cross_station_page_ = new CrossStationPage(&service_, &preset_repository_, this);
    ApiPage cross_station_page;
    cross_station_page.english_name = QStringLiteral("CrossStationQuery");
    cross_station_page.widget = cross_station_page_;
    cross_station_page.is_cross_station_page = true;
    pages_.insert(2, cross_station_page);
    page_stack_->insertWidget(2, cross_station_page_);

    batch_cross_station_page_ =
        new BatchCrossStationPage(&service_, &preset_repository_, this);
    ApiPage batch_cross_station_page;
    batch_cross_station_page.english_name = QStringLiteral("BatchCrossStationQuery");
    batch_cross_station_page.widget = batch_cross_station_page_;
    batch_cross_station_page.is_batch_cross_station_page = true;
    pages_.insert(3, batch_cross_station_page);
    page_stack_->insertWidget(3, batch_cross_station_page_);

    if (ApiPage* test_value_page = find_page(QStringLiteral("TestValueQuery"))) {
        auto* root = qobject_cast<QVBoxLayout*>(test_value_page->widget->layout());
        if (root != nullptr) {
            auto* import_row = new QHBoxLayout();
            auto* import_button = new QPushButton(
                QStringLiteral("从测试项库导入"), test_value_page->widget);
            import_row->addWidget(import_button);
            import_row->addStretch(1);
            root->insertLayout(2, import_row);
            connect(import_button, &QPushButton::clicked, this, [this]() {
                open_preset_import(PresetImportMode::SingleTestValue);
            });
        }
    }

    for (const ApiPage& page : pages_) {
        const QString list_name = page.is_preset_page
            ? QStringLiteral("测试项库管理")
            : page.is_cross_station_page
            ? QStringLiteral("跨站别查询")
            : page.is_batch_cross_station_page
            ? QStringLiteral("批量跨站查询")
            : page.widget->property("chineseName").toString();
        QListWidgetItem* item = new QListWidgetItem(list_name, api_list_);
        if (page.is_batch_page) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
            item->setForeground(QColor(QStringLiteral("#0D47A1")));
        }
        const bool hidden_api = is_hidden_api(page.english_name);
        if (hidden_api && !is_privileged_machine()) {
            item->setHidden(true);
        }
        if (page.is_preset_page) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
            item->setForeground(QColor(QStringLiteral("#2E7D32")));
        }
        if (page.is_cross_station_page) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
            item->setForeground(QColor(QStringLiteral("#1565C0")));
        }
        if (page.is_batch_cross_station_page) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
            item->setForeground(QColor(QStringLiteral("#0D47A1")));
        }
    }
    api_list_->setCurrentRow(0);

    QSplitter* splitter = new QSplitter(Qt::Horizontal, this);
    QWidget* left_panel = new QWidget(splitter);
    QVBoxLayout* left_layout = new QVBoxLayout(left_panel);
    left_layout->setContentsMargins(8, 8, 8, 8);
    QLabel* left_title = new QLabel(QStringLiteral("接口列表"), left_panel);
    left_title->setStyleSheet(QStringLiteral("font-weight:600;font-size:14px;"));
    left_layout->addWidget(left_title);
    left_layout->addWidget(api_list_);

    QWidget* right_panel = new QWidget(splitter);
    right_panel_layout_ = new QVBoxLayout(right_panel);
    right_panel_layout_->setContentsMargins(8, 8, 8, 8);
    right_panel_layout_->setSpacing(8);

    page_stack_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    page_stack_->setMinimumHeight(0);
    right_panel_layout_->addWidget(page_stack_, 0);

    const QString primary_button_style = QStringLiteral(
        "QPushButton{background-color:#1565C0;color:white;border:none;border-radius:4px;"
        "padding:6px 12px;font-size:14px;font-weight:600;}"
        "QPushButton:hover{background-color:#0D47A1;}"
        "QPushButton:pressed{background-color:#0A3D91;}"
        "QPushButton:disabled{background-color:#90CAF9;color:#E3F2FD;}");
    const QString secondary_button_style = QStringLiteral(
        "QPushButton{background-color:#1E88E5;color:white;border:none;border-radius:4px;"
        "padding:6px 12px;font-size:13px;}"
        "QPushButton:hover{background-color:#1565C0;}"
        "QPushButton:pressed{background-color:#0D47A1;}"
        "QPushButton:disabled{background-color:#BBDEFB;color:#E3F2FD;}");

    invoke_button_->setMinimumHeight(36);
    invoke_button_->setStyleSheet(primary_button_style);
    right_panel_layout_->addWidget(invoke_button_);

    fetch_sn_info_button_ = new QPushButton(
        QStringLiteral("获取SN信息（填充参数）"), this);
    fetch_sn_info_button_->setMinimumHeight(32);
    fetch_sn_info_button_->setStyleSheet(secondary_button_style);
    fetch_sn_info_button_->setToolTip(
        QStringLiteral("调用 GetSnInfo，把返回的工单/机种/线/段/组/站填入上方参数，可修改后再查询。"));
    right_panel_layout_->addWidget(fetch_sn_info_button_);

    status_label_->setStyleSheet(
        QStringLiteral("QLabel{padding:6px 8px;border-radius:4px;background:#f0f0f0;}"));
    right_panel_layout_->addWidget(status_label_);

    result_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    install_table_copy(result_table_);
    result_table_->setAlternatingRowColors(true);
    result_table_->setSortingEnabled(false);
    result_table_->setWordWrap(true);
    result_table_->horizontalHeader()->setStretchLastSection(true);
    result_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    result_table_->verticalHeader()->setVisible(false);
    result_table_->setMinimumHeight(320);
    result_table_->setToolTip(QStringLiteral("表格只读，可选中后 Ctrl+C 复制。"));

    result_view_->setReadOnly(true);
    result_view_->setPlaceholderText(QStringLiteral("原始 JSON 将显示在这里，便于核对。"));
    result_view_->setMinimumHeight(140);

    result_splitter_ = new QSplitter(Qt::Vertical, right_panel);
    QWidget* table_panel = new QWidget(result_splitter_);
    QVBoxLayout* table_layout = new QVBoxLayout(table_panel);
    table_layout->setContentsMargins(0, 0, 0, 0);
    table_layout->setSpacing(4);
    table_layout->addWidget(new QLabel(QStringLiteral("解析结果（表格，可复制不可修改）"),
                                       table_panel));
    table_layout->addWidget(result_table_);

    json_panel_ = new QWidget(result_splitter_);
    QVBoxLayout* json_layout = new QVBoxLayout(json_panel_);
    json_layout->setContentsMargins(0, 0, 0, 0);
    json_layout->setSpacing(4);
    json_toggle_button_->setText(QStringLiteral("▶ 原始 JSON（已折叠，点击展开）"));
    json_toggle_button_->setCheckable(true);
    json_toggle_button_->setChecked(false);
    json_toggle_button_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    json_toggle_button_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    json_toggle_button_->setStyleSheet(
        QStringLiteral("QToolButton{text-align:left;padding:6px 8px;border:1px solid #ccc;"
                       "border-radius:4px;background:#f7f7f7;}"));
    json_layout->addWidget(json_toggle_button_);
    json_layout->addWidget(result_view_);
    result_view_->setVisible(false);

    result_splitter_->addWidget(table_panel);
    result_splitter_->addWidget(json_panel_);
    result_splitter_->setStretchFactor(0, 1);
    result_splitter_->setStretchFactor(1, 0);
    result_splitter_->setSizes({700, 36});
    right_panel_layout_->addWidget(result_splitter_, 1);

    splitter->addWidget(left_panel);
    splitter->addWidget(right_panel);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({220, 980});
    root_layout->addWidget(splitter);

    connect(api_list_, &QListWidget::currentRowChanged, this, &MesShellWidget::select_api);
    connect(invoke_button_, &QPushButton::clicked, this, &MesShellWidget::invoke_selected_api);
    connect(fetch_sn_info_button_, &QPushButton::clicked, this,
            &MesShellWidget::fetch_station_qty_sn_info);
    connect(json_toggle_button_, &QToolButton::toggled, this, &MesShellWidget::set_raw_json_expanded);
    select_api(0);
}

MesShellWidget::~MesShellWidget() = default;

MesShellWidget::ApiPage* MesShellWidget::create_api_page(const QString& chinese_name,
    const QString& english_name, const QString& description,
    const QStringList& field_names, bool json_editor, bool use_two_columns) {
    ApiPage page;
    page.english_name = english_name;
    page.widget = new QWidget(page_stack_);
    page.widget->setProperty("chineseName", chinese_name);
    page.widget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

    QVBoxLayout* root = new QVBoxLayout(page.widget);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);
    root->setAlignment(Qt::AlignTop);

    QLabel* title = new QLabel(
        QStringLiteral("<b>%1</b>（%2）").arg(chinese_name, english_name),
        page.widget);
    title->setStyleSheet(QStringLiteral("font-size:15px;"));
    root->addWidget(title);

    QLabel* description_label = new QLabel(description, page.widget);
    description_label->setWordWrap(true);
    description_label->setStyleSheet(QStringLiteral("color:#555;margin-bottom:2px;"));
    root->addWidget(description_label);

    QWidget* form_host = new QWidget(page.widget);
    form_host->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    page.names = field_names;

    if (use_two_columns) {
        QGridLayout* grid = new QGridLayout(form_host);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);
        grid->setContentsMargins(0, 0, 0, 0);
        const int half = (field_names.size() + 1) / 2;
        for (int index = 0; index < field_names.size(); ++index) {
            QLineEdit* edit = new QLineEdit(form_host);
            edit->setMinimumHeight(26);
            page.fields.append(edit);
            const int column = index < half ? 0 : 1;
            const int row = index < half ? index : index - half;
            grid->addWidget(new QLabel(field_names.at(index), form_host), row, column * 2);
            grid->addWidget(edit, row, column * 2 + 1);
        }
        grid->setColumnStretch(1, 1);
        grid->setColumnStretch(3, 1);
    } else {
        QFormLayout* form = new QFormLayout(form_host);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
        form->setHorizontalSpacing(10);
        form->setVerticalSpacing(6);
        form->setContentsMargins(0, 0, 0, 0);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        for (const QString& name : field_names) {
            QLineEdit* edit = new QLineEdit(form_host);
            edit->setMinimumHeight(26);
            form->addRow(name, edit);
            page.fields.append(edit);
        }
    }

    if (use_two_columns || field_names.size() > 6 || json_editor) {
        QScrollArea* scroll = new QScrollArea(page.widget);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        scroll->setMaximumHeight(use_two_columns ? 220 : 160);
        scroll->setWidget(form_host);
        root->addWidget(scroll);
    } else {
        root->addWidget(form_host);
    }

    if (json_editor) {
        page.json_editor = new QTextEdit(page.widget);
        page.json_editor->setPlaceholderText(QStringLiteral(
            "JSON 参数：\n"
            "- AutomaticCheckList：CHECKVALUE 对象\n"
            "- RoutingUpdate：二维 testData 数组"));
        page.json_editor->setFixedHeight(80);
        root->addWidget(new QLabel(QStringLiteral("JSON 参数（可选）"), page.widget));
        root->addWidget(page.json_editor);
    }

    page_stack_->addWidget(page.widget);
    pages_.append(page);
    return &pages_.last();
}

const MesShellWidget::ApiPage& MesShellWidget::current_page() const {
    return pages_.at(api_list_->currentRow());
}

void MesShellWidget::select_api(int index) {
    if (index >= 0 && index < page_stack_->count()) {
        page_stack_->setCurrentIndex(index);
        const bool is_batch_page = pages_.at(index).is_batch_page;
        const bool is_preset_page = pages_.at(index).is_preset_page;
        const bool is_cross_station_page = pages_.at(index).is_cross_station_page;
        const bool is_batch_cross_station_page = pages_.at(index).is_batch_cross_station_page;
        const bool full_page = is_batch_page || is_preset_page || is_cross_station_page
            || is_batch_cross_station_page;
        invoke_button_->setVisible(!full_page);
        fetch_sn_info_button_->setVisible(
            !full_page && pages_.at(index).english_name == QLatin1String("GetStationQty"));
        status_label_->setVisible(!full_page);
        result_splitter_->setVisible(!full_page);

        const int stack_index = right_panel_layout_->indexOf(page_stack_);
        const int result_index = right_panel_layout_->indexOf(result_splitter_);
        if (full_page) {
            pages_.at(index).widget->setSizePolicy(QSizePolicy::Expanding,
                                                   QSizePolicy::Expanding);
            page_stack_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            page_stack_->setMinimumHeight(300);
            page_stack_->setMaximumHeight(QWIDGETSIZE_MAX);
            right_panel_layout_->setStretch(stack_index, 1);
            right_panel_layout_->setStretch(result_index, 0);
        } else if (QWidget* current = page_stack_->currentWidget()) {
            current->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
            current->adjustSize();
            const QSize current_size_hint = current->sizeHint();
            const int height = qBound(50, current_size_hint.height(), 280);
            page_stack_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
            page_stack_->setMinimumHeight(0);
            page_stack_->setMaximumHeight(height);
            page_stack_->setFixedHeight(height);
            right_panel_layout_->setStretch(stack_index, 0);
            right_panel_layout_->setStretch(result_index, 1);
        }

        if (is_batch_page) {
            batch_page_->setVisible(true);
        }
        result_table_->clear();
        result_table_->setRowCount(0);
        result_table_->setColumnCount(0);
        result_view_->clear();
        status_label_->setText(QStringLiteral("状态：就绪"));
        status_label_->setStyleSheet(
            QStringLiteral("QLabel{padding:6px 8px;border-radius:4px;background:#f0f0f0;}"));
        emit navigation_changed();
    }
}

void MesShellWidget::set_busy(bool busy) {
    single_request_running_ = busy;
    invoke_button_->setEnabled(!busy);
    fetch_sn_info_button_->setEnabled(!busy);
    api_list_->setEnabled(!busy);
}

void MesShellWidget::set_raw_json_expanded(bool expanded) {
    result_view_->setVisible(expanded);
    if (expanded) {
        json_toggle_button_->setText(QStringLiteral("▼ 原始 JSON（点击折叠）"));
        result_splitter_->setStretchFactor(0, 3);
        result_splitter_->setStretchFactor(1, 1);
        result_splitter_->setSizes({520, 180});
    } else {
        json_toggle_button_->setText(QStringLiteral("▶ 原始 JSON（已折叠，点击展开）"));
        result_splitter_->setStretchFactor(0, 1);
        result_splitter_->setStretchFactor(1, 0);
        result_splitter_->setSizes({700, 36});
    }
}

bool MesShellWidget::is_privileged_machine() const {
    // Change this constant in source code when the designated machine changes.
    constexpr auto kPrivilegedMachineName = "CNWJ7MFNB023";
    return QSysInfo::machineHostName().compare(
        QString::fromLatin1(kPrivilegedMachineName), Qt::CaseInsensitive) == 0;
}

MesShellWidget::ApiPage* MesShellWidget::find_page(const QString& english_name) {
    for (ApiPage& page : pages_) {
        if (page.english_name == english_name) {
            return &page;
        }
    }
    return nullptr;
}

int MesShellWidget::page_index_by_english_name(const QString& english_name) const {
    for (int index = 0; index < pages_.size(); ++index) {
        if (pages_.at(index).english_name == english_name) {
            return index;
        }
    }
    return -1;
}

void MesShellWidget::select_page_by_english_name(const QString& english_name) {
    const int index = page_index_by_english_name(english_name);
    if (index >= 0) {
        api_list_->setCurrentRow(index);
    }
}

void MesShellWidget::open_cross_station_profile(const QString& path) {
    if (path.isEmpty() || cross_station_page_ == nullptr) {
        return;
    }
    select_page_by_english_name(QStringLiteral("CrossStationQuery"));
    QString error;
    if (!cross_station_page_->open_profile_file(path, false, &error)) {
        QMessageBox::warning(this, QStringLiteral("打开方案失败"), error);
    }
}

void MesShellWidget::open_preset_import(PresetImportMode mode) {
    PresetImportDialog dialog(&preset_repository_, mode, this);
    if (dialog.exec() != QDialog::Accepted || !dialog.has_selection()) {
        return;
    }
    const PresetImportSelection selected = dialog.selection();
    if (mode != PresetImportMode::SingleTestValue) {
        return;
    }
    ApiPage* page = find_page(QStringLiteral("TestValueQuery"));
    if (page == nullptr || page->fields.size() < 4 || selected.items.isEmpty()) {
        return;
    }
    page->fields.at(1)->setText(selected.group.name);
    page->fields.at(2)->setText(selected.items.first().test_item);
    page->fields.at(3)->setText(selected.items.first().test_spec);
    status_label_->setText(QStringLiteral(
        "状态：已从测试项库导入 [%1 / %2]")
        .arg(selected.items.first().test_item, selected.items.first().test_spec));
}

void MesShellWidget::show_result(const ApiResult& result, const QString& api_override) {
    QJsonObject output = result.raw_json;
    output.insert(QStringLiteral("_clientResult"), result.result);
    output.insert(QStringLiteral("_httpStatus"), result.http_status);
    if (!result.fail_description.isEmpty()) {
        output.insert(QStringLiteral("_failDescription"), result.fail_description);
    }
    if (!result.hint.isEmpty()) {
        output.insert(QStringLiteral("_hint"), result.hint);
    }
    if (result.object.isValid()) {
        output.insert(QStringLiteral("_parsedObject"), QJsonValue::fromVariant(result.object));
    }
    result_view_->setPlainText(QString::fromUtf8(
        QJsonDocument(output).toJson(QJsonDocument::Indented)));

    if (result.result) {
        status_label_->setText(QStringLiteral("状态：OK"));
        status_label_->setStyleSheet(
            QStringLiteral("QLabel{padding:6px 8px;border-radius:4px;"
                           "background:#dcf4dc;color:#1e7e34;font-weight:600;}"));
    } else {
        status_label_->setText(QStringLiteral("状态：FAIL  %1")
                                   .arg(result.fail_description));
        status_label_->setStyleSheet(
            QStringLiteral("QLabel{padding:6px 8px;border-radius:4px;"
                           "background:#f8d7da;color:#721c24;font-weight:600;}"));
    }

    const int index = api_list_->currentRow();
    const QString api_name = !api_override.isEmpty()
        ? api_override
        : ((index >= 0 && index < pages_.size())
            ? pages_.at(index).english_name : QString{});
    populate_result_table(api_name, result);
    set_busy(false);
}

void MesShellWidget::populate_result_table(const QString& api_name, const ApiResult& result) {
    const ResultTableModel model = build_result_table(api_name, result);
    result_table_->clear();
    result_table_->setColumnCount(model.columns.size());
    result_table_->setHorizontalHeaderLabels(model.columns);
    result_table_->setRowCount(model.rows.size());
    for (int row = 0; row < model.rows.size(); ++row) {
        const QStringList& values = model.rows.at(row);
        for (int column = 0; column < model.columns.size(); ++column) {
            const QString text = column < values.size() ? values.at(column) : QString{};
            QTableWidgetItem* item = new QTableWidgetItem(text);
            item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            item->setToolTip(text);
            result_table_->setItem(row, column, item);
        }
    }
    result_table_->resizeColumnsToContents();
    result_table_->resizeRowsToContents();
}

void MesShellWidget::invoke_with_sn_info(const QString& sn,
                                     const std::function<void(const SnInfo&)>& action) {
    if (sn.isEmpty()) {
        show_result(local_failure(QStringLiteral("请输入 SN。")));
        return;
    }
    service_.get_sn_info(sn, [this, action](const ApiResult& result) {
        if (!result.result || !result.raw_json.value(QStringLiteral("description")).isObject()) {
            show_result(result);
            return;
        }
        const SnInfo info = sn_info_from_json(
            result.raw_json.value(QStringLiteral("description")).toObject());
        action(info);
    });
}

void MesShellWidget::fetch_station_qty_sn_info() {
    ApiPage* page = find_page(QStringLiteral("GetStationQty"));
    if (page == nullptr || page->fields.isEmpty()) {
        return;
    }
    const QString sn = field_value(*page, 0);
    if (sn.isEmpty()) {
        show_result(local_failure(QStringLiteral("请输入 SN 后再获取信息。")));
        return;
    }
    const auto set_params_enabled = [this](bool enabled) {
        if (ApiPage* p = find_page(QStringLiteral("GetStationQty"))) {
            for (int i = 1; i < p->fields.size(); ++i) {
                p->fields.at(i)->setEnabled(enabled);
            }
        }
    };
    set_params_enabled(false);
    set_busy(true);
    service_.get_sn_info(sn, [this, set_params_enabled](const ApiResult& result) {
        set_params_enabled(true);
        if (!result.result
            || !result.raw_json.value(QStringLiteral("description")).isObject()) {
            show_result(result, QStringLiteral("GetSnInfo"));
            return;
        }
        const SnInfo info = sn_info_from_json(
            result.raw_json.value(QStringLiteral("description")).toObject());
        ApiPage* target = find_page(QStringLiteral("GetStationQty"));
        if (target == nullptr || target->fields.size() < 7) {
            show_result(result, QStringLiteral("GetSnInfo"));
            return;
        }
        target->fields.at(1)->setText(info.mo);
        target->fields.at(2)->setText(info.model);
        target->fields.at(3)->setText(info.wip_line);
        target->fields.at(4)->setText(info.wip_section);
        target->fields.at(5)->setText(info.wip_group);
        target->fields.at(6)->setText(info.wip_station);
        show_result(result, QStringLiteral("GetSnInfo"));
        status_label_->setText(QStringLiteral(
            "状态：已按 GetSnInfo 返回填充参数，可修改后点击「调用当前接口」查询。"));
    });
}

void MesShellWidget::invoke_selected_api() {
    const int index = api_list_->currentRow();
    if (index < 0 || index >= pages_.size()) {
        return;
    }
    if (pages_.at(index).is_batch_page || pages_.at(index).is_preset_page
        || pages_.at(index).is_cross_station_page
        || pages_.at(index).is_batch_cross_station_page) {
        return;
    }
    const ApiPage page = current_page();
    const auto value = [&page](int position) { return field_value(page, position); };
    const auto callback = [this](const ApiResult& result) { show_result(result); };
    set_busy(true);

    const QString& api = page.english_name;
    if (api == QLatin1String("QueryMOList")) {
        service_.query_mo_list({config_.employee_no, value(2), config_.factory},
            value(0).isEmpty() ? QStringLiteral("0") : value(0),
            value(1).isEmpty() ? QStringLiteral("0") : value(1), callback);
    } else if (api == QLatin1String("QueryLineInfo")) {
        service_.query_line_info({config_.employee_no, value(0), config_.factory}, callback);
    } else if (api == QLatin1String("JigUseTimes")) {
        service_.jig_use_times({config_.employee_no, value(1), config_.factory},
                                value(0), callback);
    } else if (api == QLatin1String("GetSnInfo")) {
        service_.get_sn_info(value(0), callback);
    } else if (api == QLatin1String("GetSnRouteInfo")) {
        service_.get_sn_route_info(value(0), callback);
    } else if (api == QLatin1String("PanelSubsnQuery")) {
        service_.panel_subsn_query(value(0), callback);
    } else if (api == QLatin1String("AutoGenerateSsn")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            int encrypt_type = 0;
            if (!integer_value(field_value(page, 1), &encrypt_type)) {
                show_result(local_failure(QStringLiteral("EncryptType 必须是整数。")));
                return;
            }
            service_.auto_generate_ssn(info.sn, info, encrypt_type, callback);
        });
    } else if (api == QLatin1String("SSN_LINK")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            service_.ssn_link(info, field_value(page, 1), callback);
        });
    } else if (api == QLatin1String("TestValueQuery")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            SnInfo query_info = info;
            const QString wip_group = field_value(page, 1);
            if (wip_group.isEmpty()) {
                show_result(local_failure(QStringLiteral("请填写 WipGroup。")));
                return;
            }
            query_info.wip_group = wip_group;
            const QString test_item = field_value(page, 2);
            const QString test_spec = field_value(page, 3);
            if (test_item.isEmpty()) {
                show_result(local_failure(QStringLiteral("请填写 TestItem。")));
                return;
            }
            if (test_spec.isEmpty()) {
                show_result(local_failure(QStringLiteral("请填写 TestSpec。")));
                return;
            }
            service_.test_value_query(query_info, test_item, test_spec, callback);
        });
    } else if (api == QLatin1String("GetTestItemValue")) {
        service_.get_test_item_value(value(0), value(1), callback);
    } else if (api == QLatin1String("GetMoSn")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            int sn_type = 0;
            int return_value = 0;
            if (!integer_value(field_value(page, 1), &sn_type)
                || !integer_value(field_value(page, 2), &return_value)) {
                show_result(local_failure(QStringLiteral("SnType 和 ReturnValue 必须是整数。")));
                return;
            }
            service_.get_mo_sn(info, sn_type, return_value, callback);
        });
    } else if (api == QLatin1String("GetStationQty")) {
        SnInfo info;
        info.mo = value(1);
        info.model = value(2);
        info.wip_line = value(3);
        info.wip_section = value(4);
        info.wip_group = value(5);
        info.wip_station = value(6);
        service_.get_station_qty(info, callback);
    } else if (api == QLatin1String("GetMoInfo")) {
        service_.get_mo_info(value(0).isEmpty() ? QStringLiteral("0") : value(0),
                              value(1), callback);
    } else if (api == QLatin1String("GetMoProcessInfo")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            int opcode_flag = 0;
            if (!field_value(page, 1).isEmpty()
                && !integer_value(field_value(page, 1), &opcode_flag)) {
                show_result(local_failure(QStringLiteral("OpCodeFlag 必须是整数。")));
                return;
            }
            service_.get_mo_process_info(info, opcode_flag, callback);
        });
    } else if (api == QLatin1String("RoutingCheck")) {
        invoke_with_sn_info(value(0), [this, callback](const SnInfo& info) {
            service_.routing_check(info, callback);
        });
    } else if (api == QLatin1String("AutomaticCheckList")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            QJsonParseError error;
            const QJsonDocument json = QJsonDocument::fromJson(
                page.json_editor->toPlainText().toUtf8(), &error);
            if (!json.isObject()) {
                show_result(local_failure(QStringLiteral("CHECKVALUE 必须是 JSON 对象：")
                                          + error.errorString()));
                return;
            }
            service_.automatic_check_list(json.object(), info, 1, callback);
        });
    } else if (api == QLatin1String("RoutingUpdate")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            SnTestResult test;
            test.error_code = field_value(page, 1);
            test.result = field_value(page, 2);
            test.employee = field_value(page, 3);
            test.machine_no = field_value(page, 4);
            test.test_program = field_value(page, 5);
            test.test_desc = field_value(page, 6);
            test.sub_test_program = field_value(page, 7);
            test.sub_test_program_version = field_value(page, 8);
            test.jig1 = field_value(page, 9);
            test.jig2 = field_value(page, 10);
            test.jig3 = field_value(page, 11);
            test.error_mark = field_value(page, 12);
            QJsonParseError error;
            const QString json_text = page.json_editor->toPlainText().trimmed();
            const QJsonDocument json = QJsonDocument::fromJson(json_text.toUtf8(), &error);
            if (!json_text.isEmpty() && !json.isArray()) {
                show_result(local_failure(QStringLiteral("testData 必须是二维 JSON 数组：")
                                          + error.errorString()));
                return;
            }
            if (json.isArray()) {
                for (const QJsonValue& row_value : json.array()) {
                    QVector<QString> row;
                    for (const QJsonValue& cell : row_value.toArray()) {
                        row.append(cell.toVariant().toString());
                    }
                    test.test_data.append(row);
                }
            }
            service_.routing_update(info, test, callback);
        });
    } else if (api == QLatin1String("FlexibleLink")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            int link_type = 0;
            if (!integer_value(field_value(page, 1), &link_type)) {
                show_result(local_failure(QStringLiteral("LinkType 必须是整数。")));
                return;
            }
            service_.flexible_link(link_type,
                field_value(page, 2).split(';', Qt::SkipEmptyParts), info, callback);
        });
    } else if (api == QLatin1String("QueryFlexibleLink")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            service_.query_flexible_link(info, field_value(page, 1), callback);
        });
    } else if (api == QLatin1String("SnLinkCover")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            service_.sn_link_cover(field_value(page, 1),
                field_value(page, 2).split(';', Qt::SkipEmptyParts), info, callback);
        });
    } else if (api == QLatin1String("UpLoadTestItem")) {
        constexpr int kRoutingFieldCount = 7;
        QStringList routing_values;
        routing_values.reserve(kRoutingFieldCount);
        for (int field_index = 0; field_index < kRoutingFieldCount; ++field_index) {
            const QString input = value(field_index);
            if (input.isEmpty()) {
                show_result(local_failure(QStringLiteral("请填写“%1”。")
                                          .arg(page.names.value(field_index))));
                return;
            }
            routing_values.append(input);
        }

        QStringList test_item_values;
        test_item_values.reserve(page.fields.size() - kRoutingFieldCount);
        for (int field_index = kRoutingFieldCount; field_index < page.fields.size();
             ++field_index) {
            const QString input = value(field_index);
            if (input.isEmpty()) {
                show_result(local_failure(QStringLiteral("请填写“%1”。")
                                          .arg(page.names.value(field_index))));
                return;
            }
            test_item_values.append(input);
        }

        const QString parameter_type = test_item_values.value(1).toUpper();
        if (parameter_type != QLatin1String("I")
            && parameter_type != QLatin1String("O")) {
            show_result(local_failure(QStringLiteral("测试参数类型请输入 I 或 O。")));
            return;
        }
        if (test_item_values.value(6) != QLatin1String("0")
            && test_item_values.value(6) != QLatin1String("1")) {
            show_result(local_failure(
                QStringLiteral("测试参数判定结果请输入 0（通过）或 1（失败）。")));
            return;
        }
        if (test_item_values.value(9) != QLatin1String("0")
            && test_item_values.value(9) != QLatin1String("1")) {
            show_result(local_failure(
                QStringLiteral("测试项判定结果请输入 0（通过）或 1（失败）。")));
            return;
        }

        SnInfo info;
        info.sn = routing_values.value(0);
        info.mo = routing_values.value(1);
        info.model = routing_values.value(2);
        info.wip_line = routing_values.value(3);
        info.wip_section = routing_values.value(4);
        info.wip_group = routing_values.value(5);
        info.wip_station = routing_values.value(6);

        const QString current_time = QDateTime::currentDateTime().toString(
            QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const QStringList test_result{
            test_item_values.value(0),
            current_time,
            parameter_type,
            test_item_values.value(2),
            test_item_values.value(3),
            test_item_values.value(4),
            test_item_values.value(5),
            test_item_values.value(6),
            test_item_values.value(7),
            test_item_values.value(8),
            current_time,
            test_item_values.value(9)
        };
        service_.upload_test_item(info, test_result, callback);
    } else if (api == QLatin1String("KeyPartLink")) {
        invoke_with_sn_info(value(0), [this, page, callback](const SnInfo& info) {
            int flag = 0;
            if (!field_value(page, 1).isEmpty()
                && !integer_value(field_value(page, 1), &flag)) {
                show_result(local_failure(QStringLiteral("Flag 必须是整数。")));
                return;
            }
            service_.key_part_link(info, flag, callback);
        });
    } else if (api == QLatin1String("CoverSnQuery")) {
        service_.cover_sn_query(value(0), callback);
    } else if (api == QLatin1String("QuerrySnByCase")) {
        service_.query_sn_by_case(value(0), callback);
    } else {
        show_result(local_failure(QStringLiteral("未知接口。")));
    }
}


bool MesShellWidget::has_running_query() const {
    return single_request_running_ || (batch_page_ && batch_page_->is_running())
        || (cross_station_page_ && cross_station_page_->is_running())
        || (batch_cross_station_page_ && batch_cross_station_page_->is_running());
}

bool MesShellWidget::is_batch_page_active() const {
    const int index = api_list_->currentRow();
    return index >= 0 && index < pages_.size() && pages_.at(index).is_batch_page;
}

void MesShellWidget::on_batch_running_changed(bool /*running*/) {
    // Keep left navigation usable while a batch job runs in the background.
}
