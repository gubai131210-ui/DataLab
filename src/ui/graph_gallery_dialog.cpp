#include "ui/graph_gallery_dialog.h"

#include "ui/input_option_catalog.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidgetItem>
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
    combo->addItem(QStringLiteral("（无）"), -1);
    for (int i = 0; i < labels.size(); ++i) {
        combo->addItem(labels[i], i);
    }
    return combo;
}

QListWidget* make_column_list(const QStringList& labels, QWidget* parent)
{
    auto* list = new QListWidget(parent);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    for (int i = 0; i < labels.size(); ++i) {
        auto* item = new QListWidgetItem(labels[i], list);
        item->setData(Qt::UserRole, i);
    }
    return list;
}

QList<int> selected_column_indexes(QListWidget* list)
{
    QList<int> columns;
    if (list == nullptr) {
        return columns;
    }
    for (QListWidgetItem* item : list->selectedItems()) {
        const int column = item->data(Qt::UserRole).toInt();
        if (column >= 0) {
            columns.push_back(column);
        }
    }
    return columns;
}

}  // namespace

GraphGalleryDialog::GraphGalleryDialog(const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("探索性图形"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    x_combo_ = make_column_combo(column_labels, p1_body);
    y_list_ = make_column_list(column_labels, p1_body);
    y_list_->setMinimumHeight(120);
    category_combo_ = make_column_combo(column_labels, p1_body);
    by_combo_ = make_column_combo(column_labels, p1_body);
    p1_form->addRow(QStringLiteral("X 数值列"), x_combo_);
    p1_form->addRow(QStringLiteral("Y 数值列（可多选）"), y_list_);
    p1_form->addRow(QStringLiteral("类别列（条形图）"), category_combo_);
    p1_form->addRow(QStringLiteral("分组列（可选）"), by_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("列角色"), p1_body, stack_));

    gallery_kind_list_ = new QListWidget(stack_);
    gallery_kind_list_->addItem(QStringLiteral("散点图"));
    gallery_kind_list_->item(0)->setData(Qt::UserRole, QStringLiteral("scatter"));
    gallery_kind_list_->addItem(QStringLiteral("条形图"));
    gallery_kind_list_->item(1)->setData(Qt::UserRole, QStringLiteral("bar"));
    gallery_kind_list_->addItem(QStringLiteral("箱线图"));
    gallery_kind_list_->item(2)->setData(Qt::UserRole, QStringLiteral("box"));
    gallery_kind_list_->addItem(QStringLiteral("直方图"));
    gallery_kind_list_->item(3)->setData(Qt::UserRole, QStringLiteral("histogram"));
    gallery_kind_list_->addItem(QStringLiteral("点图"));
    gallery_kind_list_->item(4)->setData(Qt::UserRole, QStringLiteral("dotplot"));
    gallery_kind_list_->setCurrentRow(0);
    stack_->addWidget(make_titled_page(QStringLiteral("画廊图型"), gallery_kind_list_, stack_));

    options_stack_ = new QStackedWidget(stack_);
    auto* scatter_opts = new QLabel(
        QStringLiteral("散点图：X 单选；Y 可多选（同图多系列）。分组列可选用于着色。"),
        options_stack_);
    scatter_opts->setWordWrap(true);
    options_stack_->addWidget(scatter_opts);

    auto* bar_body = new QWidget(options_stack_);
    auto* bar_form = new QFormLayout(bar_body);
    weight_combo_ = make_column_combo(column_labels, bar_body);
    bar_form->addRow(QStringLiteral("权重/计数列"), weight_combo_);
    options_stack_->addWidget(bar_body);

    auto* box_opts = new QLabel(
        QStringLiteral("箱线图：Y 可多选（无分组时同图多箱；有分组时分面）。"),
        options_stack_);
    box_opts->setWordWrap(true);
    options_stack_->addWidget(box_opts);

    auto* hist_body = new QWidget(options_stack_);
    auto* hist_form = new QFormLayout(hist_body);
    bin_count_spin_ = new QSpinBox(hist_body);
    bin_count_spin_->setRange(0, 200);
    bin_count_spin_->setSpecialValueText(QStringLiteral("自动"));
    hist_form->addRow(QStringLiteral("组数"), bin_count_spin_);
    options_stack_->addWidget(hist_body);

    auto* dot_body = new QWidget(options_stack_);
    auto* dot_form = new QFormLayout(dot_body);
    dotplot_layout_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("dotplot_layout"),
        QStringLiteral("simple"),
        dot_body);
    dotplot_jitter_check_ = new QCheckBox(QStringLiteral("启用 jitter"), dot_body);
    dotplot_jitter_check_->setChecked(true);
    dot_form->addRow(QStringLiteral("布局"), dotplot_layout_combo_);
    dot_form->addRow(dotplot_jitter_check_);
    options_stack_->addWidget(dot_body);

    stack_->addWidget(make_titled_page(QStringLiteral("图专用选项"), options_stack_, stack_));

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

    connect(gallery_kind_list_, &QListWidget::currentRowChanged, this,
            &GraphGalleryDialog::on_gallery_kind_changed);
    connect(back_button_, &QPushButton::clicked, this, &GraphGalleryDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &GraphGalleryDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &GraphGalleryDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_options_page();
    update_nav();
}

QString GraphGalleryDialog::current_gallery_kind() const
{
    const auto* item = gallery_kind_list_->currentItem();
    return item != nullptr ? item->data(Qt::UserRole).toString() : QStringLiteral("scatter");
}

datalab::domain::GraphGalleryConfiguration GraphGalleryDialog::configuration() const
{
    datalab::domain::GraphGalleryConfiguration cfg;
    cfg.gallery_kind = current_gallery_kind().toStdString();
    const int x = x_combo_->currentData().toInt();
    const QList<int> y_columns = selected_column_indexes(y_list_);
    const int category = category_combo_->currentData().toInt();
    const int by = by_combo_->currentData().toInt();
    const int weight = weight_combo_->currentData().toInt();
    if (x >= 0) {
        cfg.x_column = static_cast<std::size_t>(x);
    }
    for (int column : y_columns) {
        cfg.y_columns.push_back(static_cast<std::size_t>(column));
    }
    if (!cfg.y_columns.empty()) {
        cfg.y_column = cfg.y_columns.front();
    }
    if (category >= 0) {
        cfg.category_column = static_cast<std::size_t>(category);
    }
    if (by >= 0) {
        cfg.by_column = static_cast<std::size_t>(by);
    }
    if (weight >= 0) {
        cfg.weight_column = static_cast<std::size_t>(weight);
    }
    cfg.bin_count = bin_count_spin_->value();
    cfg.dotplot_layout_mode = dotplot_layout_combo_->currentData().toString().toStdString();
    cfg.dotplot_jitter = dotplot_jitter_check_->isChecked();
    return cfg;
}

bool GraphGalleryDialog::validate_columns(QString* error) const
{
    const QString kind = current_gallery_kind();
    const QList<int> y_columns = selected_column_indexes(y_list_);
    const int x = x_combo_->currentData().toInt();
    const int category = category_combo_->currentData().toInt();
    const int by = by_combo_->currentData().toInt();

    if (kind == QStringLiteral("scatter")) {
        if (x < 0 || y_columns.isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("散点图需要选择 X 与至少一个 Y 数值列。");
            }
            return false;
        }
    } else if (kind == QStringLiteral("bar")) {
        if (category < 0) {
            if (error != nullptr) {
                *error = QStringLiteral("条形图需要选择类别列。");
            }
            return false;
        }
    } else if (kind == QStringLiteral("box") || kind == QStringLiteral("histogram")
               || kind == QStringLiteral("dotplot")) {
        if (y_columns.isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("所选图型需要至少一个 Y 数值列。");
            }
            return false;
        }
    }

    const QString layout = dotplot_layout_combo_->currentData().toString();
    if (kind == QStringLiteral("dotplot")
        && (layout == QStringLiteral("with_groups") || layout == QStringLiteral("stack_groups"))
        && by < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("点图分组布局需要选择分组列。");
        }
        return false;
    }
    return true;
}

void GraphGalleryDialog::update_options_page()
{
    const QString kind = current_gallery_kind();
    if (kind == QStringLiteral("scatter")) {
        options_stack_->setCurrentIndex(0);
    } else if (kind == QStringLiteral("bar")) {
        options_stack_->setCurrentIndex(1);
    } else if (kind == QStringLiteral("box")) {
        options_stack_->setCurrentIndex(2);
    } else if (kind == QStringLiteral("histogram")) {
        options_stack_->setCurrentIndex(3);
    } else {
        options_stack_->setCurrentIndex(4);
    }
}

void GraphGalleryDialog::rebuild_preview()
{
    const auto cfg = configuration();
    QStringList y_text;
    for (std::size_t column : cfg.y_columns) {
        y_text.append(QString::number(static_cast<int>(column)));
    }
    preview_->setPlainText(
        QStringLiteral("kind=%1 x=%2 y=%3 category=%4 by=%5 bins=%6 layout=%7")
            .arg(QString::fromStdString(cfg.gallery_kind))
            .arg(cfg.x_column.has_value() ? static_cast<int>(*cfg.x_column) : -1)
            .arg(y_text.join(QLatin1Char(',')))
            .arg(cfg.category_column.has_value() ? static_cast<int>(*cfg.category_column) : -1)
            .arg(cfg.by_column.has_value() ? static_cast<int>(*cfg.by_column) : -1)
            .arg(cfg.bin_count)
            .arg(QString::fromStdString(cfg.dotplot_layout_mode)));
}

void GraphGalleryDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void GraphGalleryDialog::on_gallery_kind_changed()
{
    update_options_page();
    if (stack_->currentIndex() == 2) {
        update_options_page();
    }
}

void GraphGalleryDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void GraphGalleryDialog::on_next()
{
    if (stack_->currentIndex() == 0 || stack_->currentIndex() == 1) {
        QString error;
        if (!validate_columns(&error)) {
            QMessageBox::warning(this, QStringLiteral("列无效"), error);
            return;
        }
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        if (stack_->currentIndex() == 2) {
            update_options_page();
        }
        update_nav();
    }
}

void GraphGalleryDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "graph_gallery_dialog.moc"
