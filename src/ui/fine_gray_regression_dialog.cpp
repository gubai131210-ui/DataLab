#include "ui/fine_gray_regression_dialog.h"

#include "ui/input_option_catalog.h"

#include <QAbstractItemView>

#include <QFormLayout>

#include <QHBoxLayout>

#include <QLabel>

#include <QMessageBox>

#include <QVBoxLayout>



namespace {



QWidget* make_page(const QString& title, QWidget* body, QWidget* parent)

{

    auto* page = new QWidget(parent);

    auto* layout = new QVBoxLayout(page);

    auto* heading = new QLabel(title, page);

    heading->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));

    layout->addWidget(heading);

    layout->addWidget(body, 1);

    return page;

}



}  // namespace



FineGrayRegressionDialog::FineGrayRegressionDialog(

    const QStringList& column_labels, QWidget* parent)

    : QDialog(parent)

    , column_labels_(column_labels)

{

    setWindowTitle(QStringLiteral("Fine-Gray 竞争风险回归"));

    setMinimumSize(720, 520);

    resize(860, 600);



    auto* root = new QVBoxLayout(this);

    stack_ = new QStackedWidget(this);



    auto* p1_body = new QWidget(stack_);

    auto* p1_form = new QFormLayout(p1_body);

    time_combo_ = new QComboBox(p1_body);

    event_combo_ = new QComboBox(p1_body);

    failure_mode_combo_ = new QComboBox(p1_body);

    target_mode_edit_ = new QLineEdit(p1_body);

    target_mode_edit_->setPlaceholderText(QStringLiteral("留空则自动选择首个失效原因"));

    populate_column_combo(time_combo_, 0);

    populate_column_combo(event_combo_, column_labels.size() > 1 ? 1 : 0);

    populate_column_combo(failure_mode_combo_, column_labels.size() > 2 ? 2 : 0);

    p1_form->addRow(QStringLiteral("时间列"), time_combo_);

    p1_form->addRow(QStringLiteral("事件/删失列"), event_combo_);

    p1_form->addRow(QStringLiteral("失效原因列"), failure_mode_combo_);

    p1_form->addRow(QStringLiteral("目标失效原因"), target_mode_edit_);

    stack_->addWidget(make_page(QStringLiteral("时间、事件与失效原因"), p1_body, stack_));



    auto* p2_body = new QWidget(stack_);

    auto* p2_form = new QFormLayout(p2_body);

    covariate_mode_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("fine_gray_covariate_mode"),
        QStringLiteral("binary"),
        p2_body);
    Q_ASSERT(covariate_mode_combo_ != nullptr);

    group_combo_ = new QComboBox(p2_body);

    continuous_covariate_combo_ = new QComboBox(p2_body);

    multi_covariate_list_ = new QListWidget(p2_body);

    multi_covariate_list_->setSelectionMode(QAbstractItemView::MultiSelection);

    populate_column_combo(group_combo_, column_labels.size() > 3 ? 3 : 0);

    populate_column_combo(continuous_covariate_combo_, column_labels.size() > 3 ? 3 : 0);

    for (int i = 0; i < column_labels.size(); ++i) {

        multi_covariate_list_->addItem(column_labels[i]);

    }

    group_row_widget_ = new QWidget(p2_body);

    auto* group_layout = new QFormLayout(group_row_widget_);

    group_layout->addRow(QStringLiteral("分组列"), group_combo_);

    continuous_row_widget_ = new QWidget(p2_body);

    auto* continuous_layout = new QFormLayout(continuous_row_widget_);

    continuous_layout->addRow(QStringLiteral("协变量列"), continuous_covariate_combo_);

    multi_row_widget_ = new QWidget(p2_body);

    auto* multi_layout = new QFormLayout(multi_row_widget_);

    multi_layout->addRow(QStringLiteral("协变量列（≥2）"), multi_covariate_list_);

    p2_form->addRow(QStringLiteral("协变量模式"), covariate_mode_combo_);

    p2_form->addRow(group_row_widget_);

    p2_form->addRow(continuous_row_widget_);

    p2_form->addRow(multi_row_widget_);

    stack_->addWidget(make_page(QStringLiteral("目标原因与协变量"), p2_body, stack_));



    auto* p3_body = new QWidget(stack_);

    auto* p3_layout = new QVBoxLayout(p3_body);

    auto* ipcw_label = new QLabel(

        QStringLiteral(

            "IPCW 加权偏似然（Geskus 风格）：\n"

            "• 仅支持 exact 失效与 right 删失；left/interval 行自动排除。\n"

            "• 子分布风险 HR 描述关联证据，不是 cause-specific Cox。\n"

            "• formula_reference；未对齐 R survival::finegray。"),

        p3_body);

    ipcw_label->setWordWrap(true);

    ipcw_info_check_ = new QCheckBox(

        QStringLiteral("我已了解 IPCW Fine-Gray 窄化范围"), p3_body);

    p3_layout->addWidget(ipcw_label);

    p3_layout->addWidget(ipcw_info_check_);

    p3_layout->addStretch(1);

    stack_->addWidget(make_page(QStringLiteral("IPCW 与选项"), p3_body, stack_));



    preview_ = new QPlainTextEdit(stack_);

    preview_->setReadOnly(true);

    stack_->addWidget(make_page(QStringLiteral("预览配置"), preview_, stack_));



    root->addWidget(stack_, 1);

    auto* nav = new QHBoxLayout();

    back_button_ = new QPushButton(QStringLiteral("上一步"), this);

    next_button_ = new QPushButton(QStringLiteral("下一步"), this);

    run_button_ = new QPushButton(QStringLiteral("运行分析"), this);

    auto* cancel = new QPushButton(QStringLiteral("取消"), this);

    nav->addWidget(back_button_);

    nav->addStretch(1);

    nav->addWidget(next_button_);

    nav->addWidget(run_button_);

    nav->addWidget(cancel);

    root->addLayout(nav);



    connect(back_button_, &QPushButton::clicked, this, &FineGrayRegressionDialog::on_back);

    connect(next_button_, &QPushButton::clicked, this, &FineGrayRegressionDialog::on_next);

    connect(run_button_, &QPushButton::clicked, this, &FineGrayRegressionDialog::on_accept);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

    connect(covariate_mode_combo_, &QComboBox::currentIndexChanged, this,

            &FineGrayRegressionDialog::on_covariate_mode_changed);

    update_covariate_page_visibility();

    update_nav();

}



void FineGrayRegressionDialog::populate_column_combo(QComboBox* combo, int select)

{

    combo->clear();

    for (int i = 0; i < column_labels_.size(); ++i) {

        combo->addItem(column_labels_[i], i);

    }

    if (select >= 0 && select < column_labels_.size()) {

        combo->setCurrentIndex(select);

    }

}



void FineGrayRegressionDialog::on_covariate_mode_changed()

{

    update_covariate_page_visibility();

}



void FineGrayRegressionDialog::update_covariate_page_visibility()

{

    const QString mode = covariate_mode_combo_->currentData().toString();

    group_row_widget_->setVisible(mode == QStringLiteral("binary"));

    continuous_row_widget_->setVisible(mode == QStringLiteral("continuous"));

    multi_row_widget_->setVisible(mode == QStringLiteral("multi"));

}



datalab::domain::FineGrayRegressionConfiguration FineGrayRegressionDialog::configuration() const

{

    datalab::domain::FineGrayRegressionConfiguration config;

    config.time_column = static_cast<std::size_t>(time_combo_->currentData().toInt());

    config.event_column = static_cast<std::size_t>(event_combo_->currentData().toInt());

    config.failure_mode_column =

        static_cast<std::size_t>(failure_mode_combo_->currentData().toInt());

    config.target_failure_mode = target_mode_edit_->text().trimmed().toStdString();

    config.covariate_mode = covariate_mode_combo_->currentData().toString().toStdString();

    if (config.covariate_mode == "binary") {

        config.group_column = static_cast<std::size_t>(group_combo_->currentData().toInt());

    } else if (config.covariate_mode == "continuous") {

        config.covariate_column =

            static_cast<std::size_t>(continuous_covariate_combo_->currentData().toInt());

    } else {

        for (const auto* item : multi_covariate_list_->selectedItems()) {

            const int row = multi_covariate_list_->row(item);

            config.covariate_columns.push_back(static_cast<std::size_t>(row));

        }

    }

    return config;

}



void FineGrayRegressionDialog::on_back()

{

    if (stack_->currentIndex() > 0) {

        stack_->setCurrentIndex(stack_->currentIndex() - 1);

    }

    update_nav();

}



void FineGrayRegressionDialog::on_next()

{

    if (stack_->currentIndex() == 0) {

        if (time_combo_->currentIndex() < 0 || event_combo_->currentIndex() < 0

            || failure_mode_combo_->currentIndex() < 0) {

            QMessageBox::warning(this, QStringLiteral("参数不足"),

                                 QStringLiteral("请选择时间、事件与失效原因列。"));

            return;

        }

    }

    if (stack_->currentIndex() == 1) {

        QString error;

        if (!validate_options(&error)) {

            QMessageBox::warning(this, QStringLiteral("参数不足"), error);

            return;

        }

    }

    if (stack_->currentIndex() == 2) {

        if (!ipcw_info_check_->isChecked()) {

            QMessageBox::warning(this, QStringLiteral("请确认"),

                                 QStringLiteral("请勾选 IPCW 窄化范围确认。"));

            return;

        }

        rebuild_preview();

    }

    if (stack_->currentIndex() < stack_->count() - 1) {

        stack_->setCurrentIndex(stack_->currentIndex() + 1);

    }

    update_nav();

}



void FineGrayRegressionDialog::on_accept()

{

    QString error;

    if (!validate_options(&error)) {

        QMessageBox::warning(this, QStringLiteral("参数不足"), error);

        return;

    }

    if (!ipcw_info_check_->isChecked()) {

        QMessageBox::warning(this, QStringLiteral("请确认"),

                             QStringLiteral("请勾选 IPCW 窄化范围确认。"));

        return;

    }

    rebuild_preview();

    accepted_valid_ = true;

    accept();

}



void FineGrayRegressionDialog::update_nav()

{

    const int index = stack_->currentIndex();

    back_button_->setEnabled(index > 0);

    next_button_->setVisible(index < stack_->count() - 1);

    run_button_->setVisible(index == stack_->count() - 1);

}



void FineGrayRegressionDialog::rebuild_preview()

{

    const auto config = configuration();

    QString text;

    text += QStringLiteral("时间: %1\n")

                .arg(column_labels_[static_cast<int>(*config.time_column)]);

    text += QStringLiteral("事件: %1\n")

                .arg(column_labels_[static_cast<int>(*config.event_column)]);

    text += QStringLiteral("失效原因: %1\n")

                .arg(column_labels_[static_cast<int>(*config.failure_mode_column)]);

    text += QStringLiteral("目标原因: %1\n")

                .arg(config.target_failure_mode.empty()

                         ? QStringLiteral("（自动）")

                         : QString::fromStdString(config.target_failure_mode));

    text += QStringLiteral("协变量模式: %1\n")

                .arg(QString::fromStdString(config.covariate_mode));

    if (config.covariate_mode == "binary" && config.group_column.has_value()) {

        text += QStringLiteral("分组列: %1\n")

                    .arg(column_labels_[static_cast<int>(*config.group_column)]);

    } else if (config.covariate_mode == "continuous"

               && config.covariate_column.has_value()) {

        text += QStringLiteral("协变量: %1\n")

                    .arg(column_labels_[static_cast<int>(*config.covariate_column)]);

    } else {

        text += QStringLiteral("协变量数: %1\n").arg(config.covariate_columns.size());

    }

    text += QStringLiteral("算法: fine_gray_*_ipcw（formula_reference）");

    preview_->setPlainText(text);

}



bool FineGrayRegressionDialog::validate_options(QString* error) const

{

    if (time_combo_->currentIndex() < 0 || event_combo_->currentIndex() < 0

        || failure_mode_combo_->currentIndex() < 0) {

        if (error) {

            *error = QStringLiteral("请选择时间、事件与失效原因列。");

        }

        return false;

    }

    const QString mode = covariate_mode_combo_->currentData().toString();

    if (mode == QStringLiteral("binary")) {

        if (group_combo_->currentIndex() < 0) {

            if (error) {

                *error = QStringLiteral("二分类模式需要分组列。");

            }

            return false;

        }

    } else if (mode == QStringLiteral("continuous")) {

        if (continuous_covariate_combo_->currentIndex() < 0) {

            if (error) {

                *error = QStringLiteral("连续模式需要协变量列。");

            }

            return false;

        }

    } else if (multi_covariate_list_->selectedItems().size() < 2) {

        if (error) {

            *error = QStringLiteral("多协变量模式需要至少选择两列。");

        }

        return false;

    }

    return true;

}
