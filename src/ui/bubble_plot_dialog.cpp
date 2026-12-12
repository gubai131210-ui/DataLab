#include "ui/bubble_plot_dialog.h"

#include "ui/input_option_catalog.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QVBoxLayout>

namespace {

QWidget* make_titled_page(const QString& title, QWidget* body, QWidget* parent)
{
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    auto* heading = new QLabel(title, page);
    heading->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
    layout->addWidget(heading);
    layout->addWidget(body, 1);
    return page;
}

QComboBox* make_column_combo(const QStringList& labels, QWidget* parent)
{
    auto* combo = new QComboBox(parent);
    for (int i = 0; i < labels.size(); ++i) {
        combo->addItem(labels[i], i);
    }
    return combo;
}

QComboBox* make_optional_column_combo(const QStringList& labels, QWidget* parent)
{
    auto* combo = new QComboBox(parent);
    combo->addItem(QStringLiteral("（无）"), -1);
    for (int i = 0; i < labels.size(); ++i) {
        combo->addItem(labels[i], i);
    }
    return combo;
}

}  // namespace

BubblePlotDialog::BubblePlotDialog(const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("气泡图"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    x_combo_ = make_column_combo(column_labels, p1_body);
    y_combo_ = make_column_combo(column_labels, p1_body);
    size_combo_ = make_column_combo(column_labels, p1_body);
    p1_form->addRow(QStringLiteral("X"), x_combo_);
    p1_form->addRow(QStringLiteral("Y"), y_combo_);
    p1_form->addRow(QStringLiteral("Size"), size_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("X / Y / Size"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    group_combo_ = make_optional_column_combo(column_labels, p2_body);
    facet_combo_ = make_optional_column_combo(column_labels, p2_body);
    p2_form->addRow(QStringLiteral("分组列"), group_combo_);
    p2_form->addRow(QStringLiteral("分面列"), facet_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("分组与分面"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    size_mode_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("bubble_size_mode"),
        QStringLiteral("area"),
        p3_body);
    facet_max_spin_ = new QSpinBox(p3_body);
    facet_max_spin_->setRange(1, 12);
    facet_max_spin_->setValue(6);
    p3_form->addRow(QStringLiteral("Size 模式"), size_mode_combo_);
    p3_form->addRow(QStringLiteral("最大分面数"), facet_max_spin_);
    stack_->addWidget(make_titled_page(QStringLiteral("尺度与 Size 模式"), p3_body, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_titled_page(QStringLiteral("预览"), preview_, stack_));

    root->addWidget(stack_, 1);
    auto* nav = new QHBoxLayout();
    back_button_ = new QPushButton(QStringLiteral("上一步"), this);
    next_button_ = new QPushButton(QStringLiteral("下一步"), this);
    run_button_ = new QPushButton(QStringLiteral("运行"), this);
    auto* cancel = new QPushButton(QStringLiteral("取消"), this);
    nav->addWidget(back_button_);
    nav->addStretch(1);
    nav->addWidget(next_button_);
    nav->addWidget(run_button_);
    nav->addWidget(cancel);
    root->addLayout(nav);

    connect(back_button_, &QPushButton::clicked, this, &BubblePlotDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &BubblePlotDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &BubblePlotDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::GraphConfiguration BubblePlotDialog::configuration() const
{
    datalab::domain::GraphConfiguration cfg;
    cfg.graph_kind = "bubble";
    cfg.x_column = static_cast<std::size_t>(x_combo_->currentData().toInt());
    cfg.y_column = static_cast<std::size_t>(y_combo_->currentData().toInt());
    cfg.size_column = static_cast<std::size_t>(size_combo_->currentData().toInt());
    const int group = group_combo_->currentData().toInt();
    if (group >= 0) {
        cfg.by_column = static_cast<std::size_t>(group);
    }
    const int facet = facet_combo_->currentData().toInt();
    if (facet >= 0) {
        cfg.facet_column = static_cast<std::size_t>(facet);
    }
    cfg.bubble_size_mode = size_mode_combo_->currentData().toString().toStdString();
    cfg.facet_max_panels = facet_max_spin_->value();
    return cfg;
}

bool BubblePlotDialog::validate_columns(QString* error) const
{
    const int x = x_combo_->currentData().toInt();
    const int y = y_combo_->currentData().toInt();
    const int size = size_combo_->currentData().toInt();
    if (x < 0 || y < 0 || size < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择 X、Y 和 Size 列。");
        }
        return false;
    }
    if (x == y || x == size || y == size) {
        if (error != nullptr) {
            *error = QStringLiteral("X、Y、Size 列必须互不相同。");
        }
        return false;
    }
    return true;
}

void BubblePlotDialog::rebuild_preview()
{
    const auto cfg = configuration();
    preview_->setPlainText(
        QStringLiteral("X=%1 Y=%2 Size=%3 mode=%4 facet_max=%5")
            .arg(cfg.x_column.has_value() ? static_cast<int>(*cfg.x_column) : -1)
            .arg(cfg.y_column.has_value() ? static_cast<int>(*cfg.y_column) : -1)
            .arg(cfg.size_column.has_value() ? static_cast<int>(*cfg.size_column) : -1)
            .arg(QString::fromStdString(cfg.bubble_size_mode))
            .arg(cfg.facet_max_panels));
}

void BubblePlotDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void BubblePlotDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void BubblePlotDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_columns(&error)) {
            QMessageBox::warning(this, QStringLiteral("列无效"), error);
            return;
        }
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void BubblePlotDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "bubble_plot_dialog.moc"
