#include "preset_import_dialog.h"

#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QShowEvent>
#include <QSplitter>
#include <QVBoxLayout>

namespace {

constexpr auto kSelectedRowColor = "#E3F2FD";

QScreen* reference_screen(QWidget* widget) {
    if (widget != nullptr && widget->screen() != nullptr) {
        return widget->screen();
    }
    return QGuiApplication::primaryScreen();
}

QRect clamp_to_available(const QRect& geometry, const QRect& available) {
    QRect result = geometry;
    if (result.width() > available.width()) {
        result.setWidth(available.width() - 16);
    }
    if (result.height() > available.height()) {
        result.setHeight(available.height() - 16);
    }
    if (result.left() < available.left()) {
        result.moveLeft(available.left() + 8);
    }
    if (result.top() < available.top()) {
        result.moveTop(available.top() + 8);
    }
    if (result.right() > available.right()) {
        result.moveRight(available.right() - 8);
    }
    if (result.bottom() > available.bottom()) {
        result.moveBottom(available.bottom() - 8);
    }
    return result;
}

QWidget* build_list_column(const QString& title, QLineEdit** filter_out,
                           QListWidget** list_out, QWidget* parent) {
    auto* panel = new QWidget(parent);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new QLabel(title, panel));
    *filter_out = new QLineEdit(panel);
    (*filter_out)->setPlaceholderText(QStringLiteral("搜索..."));
    *list_out = new QListWidget(panel);
    layout->addWidget(*filter_out);
    layout->addWidget(*list_out, 1);
    return panel;
}

}  // namespace

PresetImportDialog::PresetImportDialog(PresetRepository* repository, PresetImportMode mode,
                                       QWidget* parent)
    : QDialog(parent)
    , repository_(repository)
    , mode_(mode) {
    setWindowTitle(QStringLiteral("从测试项库导入"));
    setSizeGripEnabled(true);
    const bool two_column = mode == PresetImportMode::BatchFlexibleLink;
    setMinimumSize(two_column ? 640 : 780, 480);

    auto* root = new QVBoxLayout(this);

    breadcrumb_label_ = new QLabel(this);
    breadcrumb_label_->setStyleSheet(QStringLiteral("font-weight:600;padding:4px 0;"));
    root->addWidget(breadcrumb_label_);

    splitter_ = new QSplitter(Qt::Horizontal, this);
    auto* line_panel = build_list_column(
        QStringLiteral("LineName"), &line_filter_, &line_list_, splitter_);
    auto* group_panel = build_list_column(
        QStringLiteral("WipGroup"), &group_filter_, &group_list_, splitter_);

    item_panel_ = new QWidget(splitter_);
    auto* item_layout = new QVBoxLayout(item_panel_);
    item_layout->setContentsMargins(0, 0, 0, 0);
    auto* item_header = new QHBoxLayout();
    item_header->addWidget(new QLabel(QStringLiteral("TestItem"), item_panel_));
    item_header->addStretch(1);
    auto* select_all = new QPushButton(QStringLiteral("全选"), item_panel_);
    auto* select_none = new QPushButton(QStringLiteral("全不选"), item_panel_);
    auto* invert = new QPushButton(QStringLiteral("反选"), item_panel_);
    item_header->addWidget(select_all);
    item_header->addWidget(select_none);
    item_header->addWidget(invert);
    item_layout->addLayout(item_header);
    item_filter_ = new QLineEdit(item_panel_);
    item_filter_->setPlaceholderText(QStringLiteral("搜索..."));
    item_layout->addWidget(item_filter_);
    item_table_ = new QTableWidget(0, 3, item_panel_);
    item_table_->setHorizontalHeaderLabels(
        {QStringLiteral("选择"), QStringLiteral("TestItem"), QStringLiteral("TestSpec")});
    item_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    item_table_->horizontalHeader()->setStretchLastSection(true);
    item_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    item_table_->setSelectionMode(QAbstractItemView::NoSelection);
    item_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    item_layout->addWidget(item_table_, 1);

    splitter_->addWidget(line_panel);
    splitter_->addWidget(group_panel);
    splitter_->addWidget(item_panel_);
    splitter_->setStretchFactor(0, 1);
    splitter_->setStretchFactor(1, 1);
    splitter_->setStretchFactor(2, 2);
    splitter_->setSizes({200, 240, 420});
    root->addWidget(splitter_, 1);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Cancel | QDialogButtonBox::Ok, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确定导入"));
    root->addWidget(buttons);

    const bool show_items = mode != PresetImportMode::BatchFlexibleLink;
    item_panel_->setVisible(show_items);

    line_list_->setSelectionMode(QAbstractItemView::SingleSelection);
    group_list_->setSelectionMode(QAbstractItemView::SingleSelection);

    connect(line_list_, &QListWidget::currentRowChanged, this,
            &PresetImportDialog::on_line_selection_changed);
    connect(group_list_, &QListWidget::currentRowChanged, this,
            &PresetImportDialog::on_group_selection_changed);
    connect(line_filter_, &QLineEdit::textChanged, this, &PresetImportDialog::filter_lines);
    connect(group_filter_, &QLineEdit::textChanged, this, &PresetImportDialog::filter_groups);
    connect(item_filter_, &QLineEdit::textChanged, this, &PresetImportDialog::filter_items);
    connect(select_all, &QPushButton::clicked, this, &PresetImportDialog::select_all_items);
    connect(select_none, &QPushButton::clicked, this, &PresetImportDialog::select_none_items);
    connect(invert, &QPushButton::clicked, this, &PresetImportDialog::invert_selection);
    connect(item_table_, &QTableWidget::cellClicked, this,
            &PresetImportDialog::on_item_cell_clicked);
    connect(item_table_, &QTableWidget::itemChanged, this,
            &PresetImportDialog::on_item_check_changed);
    connect(buttons, &QDialogButtonBox::accepted, this, &PresetImportDialog::accept_import);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    reload_lines();
}

void PresetImportDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!initial_geometry_applied_) {
        fit_to_available_screen();
        initial_geometry_applied_ = true;
    }
}

void PresetImportDialog::fit_to_available_screen() {
    QWidget* anchor = parentWidget() != nullptr ? parentWidget() : this;
    QScreen* screen = reference_screen(anchor);
    if (screen == nullptr) {
        resize(960, 640);
        return;
    }

    const QRect available = screen->availableGeometry();
    const bool two_column = mode_ == PresetImportMode::BatchFlexibleLink;
    constexpr double kWidthRatio = 0.88;
    constexpr double kHeightRatio = 0.82;
    constexpr int kMaxWidth = 1280;
    constexpr int kMaxHeight = 860;
    constexpr int kMarginW = 48;
    constexpr int kMarginH = 64;
    const int default_min_width = two_column ? 640 : 780;
    const int default_min_height = 480;

    if (available.width() < default_min_width + kMarginW) {
        setMinimumWidth(qMax(480, available.width() - 16));
    }
    if (available.height() < default_min_height + kMarginH) {
        setMinimumHeight(qMax(360, available.height() - 16));
    }

    const int min_width = minimumWidth();
    const int min_height = minimumHeight();

    int width = qBound(min_width,
                       static_cast<int>(available.width() * kWidthRatio),
                       qMin(kMaxWidth, available.width() - kMarginW));
    int height = qBound(min_height,
                        static_cast<int>(available.height() * kHeightRatio),
                        qMin(kMaxHeight, available.height() - kMarginH));

    if (available.width() <= min_width + kMarginW) {
        width = qMax(min_width, available.width() - 16);
    }
    if (available.height() <= min_height + kMarginH) {
        height = qMax(min_height, available.height() - 16);
    }

    resize(width, height);

    QPoint top_left;
    if (QWidget* parent = parentWidget()) {
        const QPoint center = parent->frameGeometry().center();
        top_left = QPoint(center.x() - width / 2, center.y() - height / 2);
    } else {
        top_left = available.center() - QPoint(width / 2, height / 2);
    }
    QRect target(top_left, QSize(width, height));
    target = clamp_to_available(target, available);
    if (target.size() != size()) {
        resize(target.size());
    }
    move(target.topLeft());

    if (splitter_ != nullptr) {
        const int content_width = splitter_->width();
        if (two_column) {
            splitter_->setSizes({content_width / 3, content_width * 2 / 3});
        } else {
            splitter_->setSizes(
                {content_width / 5, content_width * 2 / 5, content_width * 2 / 5});
        }
    }
}

bool PresetImportDialog::has_selection() const {
    return !selection_.group.name.isEmpty();
}

PresetImportSelection PresetImportDialog::selection() const {
    return selection_;
}

void PresetImportDialog::reload_lines() {
    QSettings settings;
    const qint64 last_line_id = settings.value(QStringLiteral("preset/last_line_id")).toLongLong();

    line_list_->blockSignals(true);
    line_list_->clear();
    const QVector<PresetLine> lines = repository_->list_lines();
    for (const PresetLine& line : lines) {
        auto* item = new QListWidgetItem(line.name, line_list_);
        item->setData(Qt::UserRole, line.id);
    }
    line_list_->blockSignals(false);
    filter_lines();
    if (line_list_->count() > 0) {
        bool restored = false;
        for (int row = 0; row < line_list_->count(); ++row) {
            if (line_list_->item(row)->data(Qt::UserRole).toLongLong() == last_line_id) {
                line_list_->setCurrentRow(row);
                restored = true;
                break;
            }
        }
        if (!restored) {
            line_list_->setCurrentRow(0);
        }
        on_line_selection_changed();
    } else {
        group_list_->clear();
        item_table_->setRowCount(0);
        update_breadcrumb();
    }
}

void PresetImportDialog::on_line_selection_changed() {
    if (line_list_->currentItem() == nullptr || line_list_->currentItem()->isHidden()) {
        selection_.line = {};
        refresh_groups();
        return;
    }
    selection_.line.id = line_list_->currentItem()->data(Qt::UserRole).toLongLong();
    selection_.line.name = line_list_->currentItem()->text();
    QSettings settings;
    settings.setValue(QStringLiteral("preset/last_line_id"), selection_.line.id);
    refresh_groups();
}

void PresetImportDialog::refresh_groups() {
    group_list_->blockSignals(true);
    group_list_->clear();
    if (selection_.line.id <= 0) {
        group_list_->blockSignals(false);
        item_table_->setRowCount(0);
        update_breadcrumb();
        return;
    }

    QSettings settings;
    const qint64 last_group_id = settings.value(QStringLiteral("preset/last_group_id")).toLongLong();
    const QVector<PresetWipGroup> groups = repository_->list_groups(selection_.line.id);
    for (const PresetWipGroup& group : groups) {
        auto* item = new QListWidgetItem(group.name, group_list_);
        item->setData(Qt::UserRole, group.id);
    }
    group_list_->blockSignals(false);
    filter_groups();
    if (group_list_->count() > 0) {
        bool restored = false;
        for (int row = 0; row < group_list_->count(); ++row) {
            QListWidgetItem* item = group_list_->item(row);
            if (!item->isHidden() && item->data(Qt::UserRole).toLongLong() == last_group_id) {
                group_list_->setCurrentRow(row);
                restored = true;
                break;
            }
        }
        if (!restored) {
            for (int row = 0; row < group_list_->count(); ++row) {
                if (!group_list_->item(row)->isHidden()) {
                    group_list_->setCurrentRow(row);
                    break;
                }
            }
        }
        on_group_selection_changed();
    } else {
        selection_.group = {};
        item_table_->setRowCount(0);
        update_breadcrumb();
    }
}

void PresetImportDialog::on_group_selection_changed() {
    if (group_list_->currentItem() == nullptr || group_list_->currentItem()->isHidden()) {
        selection_.group = {};
        item_table_->setRowCount(0);
        update_breadcrumb();
        return;
    }
    selection_.group.id = group_list_->currentItem()->data(Qt::UserRole).toLongLong();
    selection_.group.name = group_list_->currentItem()->text();
    selection_.group.line_id = selection_.line.id;
    QSettings settings;
    settings.setValue(QStringLiteral("preset/last_group_id"), selection_.group.id);
    refresh_items();
}

void PresetImportDialog::refresh_items() {
    current_items_ = repository_->list_items(selection_.group.id);
    item_table_->setRowCount(current_items_.size());
    for (int row = 0; row < current_items_.size(); ++row) {
        const PresetTestItem& item = current_items_.at(row);
        auto* check_item = new QTableWidgetItem();
        check_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        check_item->setCheckState(
            mode_ != PresetImportMode::SingleTestValue ? Qt::Checked : Qt::Unchecked);
        item_table_->setItem(row, 0, check_item);
        item_table_->setItem(row, 1, new QTableWidgetItem(item.test_item));
        item_table_->setItem(row, 2, new QTableWidgetItem(item.test_spec));
        apply_row_highlight(row, check_item->checkState() == Qt::Checked);
    }
    filter_items();
    update_breadcrumb();
}

void PresetImportDialog::filter_lines() {
    const QString keyword = line_filter_->text().trimmed();
    for (int row = 0; row < line_list_->count(); ++row) {
        QListWidgetItem* item = line_list_->item(row);
        item->setHidden(!keyword.isEmpty()
                        && !item->text().contains(keyword, Qt::CaseInsensitive));
    }
}

void PresetImportDialog::filter_groups() {
    const QString keyword = group_filter_->text().trimmed();
    for (int row = 0; row < group_list_->count(); ++row) {
        QListWidgetItem* item = group_list_->item(row);
        item->setHidden(!keyword.isEmpty()
                        && !item->text().contains(keyword, Qt::CaseInsensitive));
    }
}

void PresetImportDialog::filter_items() {
    const QString keyword = item_filter_->text().trimmed();
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        const QString test_item = item_table_->item(row, 1) == nullptr
            ? QString{} : item_table_->item(row, 1)->text();
        const QString test_spec = item_table_->item(row, 2) == nullptr
            ? QString{} : item_table_->item(row, 2)->text();
        const bool match = keyword.isEmpty()
            || test_item.contains(keyword, Qt::CaseInsensitive)
            || test_spec.contains(keyword, Qt::CaseInsensitive);
        set_item_row_visible(row, match);
    }
    update_breadcrumb();
}

void PresetImportDialog::set_item_row_visible(int row, bool visible) {
    if (row >= 0 && row < item_table_->rowCount()) {
        item_table_->setRowHidden(row, !visible);
    }
}

QTableWidgetItem* PresetImportDialog::check_item_at(int row) const {
    return item_table_->item(row, 0);
}

bool PresetImportDialog::row_is_checked(int row) const {
    const QTableWidgetItem* check_item = check_item_at(row);
    return check_item != nullptr && check_item->checkState() == Qt::Checked;
}

void PresetImportDialog::set_row_checked(int row, bool checked) {
    if (row < 0 || row >= item_table_->rowCount()) {
        return;
    }
    QTableWidgetItem* check_item = check_item_at(row);
    if (check_item == nullptr) {
        return;
    }
    const Qt::CheckState state = checked ? Qt::Checked : Qt::Unchecked;
    if (check_item->checkState() != state) {
        item_table_->blockSignals(true);
        check_item->setCheckState(state);
        item_table_->blockSignals(false);
    }
    apply_row_highlight(row, checked);
}

void PresetImportDialog::on_item_check_changed(QTableWidgetItem* item) {
    if (item == nullptr || item->column() != 0) {
        return;
    }
    const int row = item->row();
    apply_row_highlight(row, item->checkState() == Qt::Checked);
    update_breadcrumb();
}

int PresetImportDialog::visible_item_count() const {
    int count = 0;
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        if (!item_table_->isRowHidden(row)) {
            ++count;
        }
    }
    return count;
}

void PresetImportDialog::apply_row_highlight(int row, bool checked) {
    const QColor background(checked ? kSelectedRowColor : QStringLiteral("#FFFFFF"));
    for (int column = 1; column < item_table_->columnCount(); ++column) {
        if (QTableWidgetItem* item = item_table_->item(row, column)) {
            item->setBackground(background);
        }
    }
}

void PresetImportDialog::select_all_items() {
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        if (!item_table_->isRowHidden(row)) {
            set_row_checked(row, true);
        }
    }
    update_breadcrumb();
}

void PresetImportDialog::select_none_items() {
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        set_row_checked(row, false);
    }
    update_breadcrumb();
}

void PresetImportDialog::invert_selection() {
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        if (!item_table_->isRowHidden(row)) {
            set_row_checked(row, !row_is_checked(row));
        }
    }
    update_breadcrumb();
}

void PresetImportDialog::on_item_cell_clicked(int row, int column) {
    if (column == 0 || item_table_->isRowHidden(row)) {
        return;
    }
    set_row_checked(row, !row_is_checked(row));
    update_breadcrumb();
}

void PresetImportDialog::update_breadcrumb() {
    if (selection_.line.name.isEmpty()) {
        breadcrumb_label_->setText(
            QStringLiteral("当前：请先在测试项库管理页录入 LineName / WipGroup"));
        return;
    }
    if (selection_.group.name.isEmpty()) {
        breadcrumb_label_->setText(
            QStringLiteral("当前：%1 › 请选择 WipGroup").arg(selection_.line.name));
        return;
    }
    if (mode_ == PresetImportMode::BatchFlexibleLink) {
        breadcrumb_label_->setText(
            QStringLiteral("当前：%1 › %2")
                .arg(selection_.line.name, selection_.group.name));
        return;
    }

    int selected = 0;
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        if (item_table_->isRowHidden(row)) {
            continue;
        }
        if (row_is_checked(row)) {
            ++selected;
        }
    }
    breadcrumb_label_->setText(
        QStringLiteral("当前：%1 › %2 › 已选 %3 / 共 %4 项")
            .arg(selection_.line.name, selection_.group.name)
            .arg(selected)
            .arg(visible_item_count()));
}

void PresetImportDialog::accept_import() {
    if (selection_.group.name.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("导入失败"),
                             QStringLiteral("请选择 WipGroup。"));
        return;
    }

    selection_.items.clear();
    if (mode_ != PresetImportMode::BatchFlexibleLink) {
        for (int row = 0; row < item_table_->rowCount(); ++row) {
            if (item_table_->isRowHidden(row)) {
                continue;
            }
            if (row_is_checked(row)) {
                selection_.items.append(current_items_.at(row));
            }
        }
        if (selection_.items.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("导入失败"),
                                 QStringLiteral("请至少选择一个 TestItem。"));
            return;
        }
        if (mode_ == PresetImportMode::SingleTestValue && selection_.items.size() > 1) {
            const PresetTestItem& first = selection_.items.first();
            const auto answer = QMessageBox::question(
                this, QStringLiteral("单查导入"),
                QStringLiteral("单查仅使用第一项 [%1 / %2]，是否继续？")
                    .arg(first.test_item, first.test_spec));
            if (answer != QMessageBox::Yes) {
                return;
            }
            selection_.items = {first};
        }
    }

    accept();
}
