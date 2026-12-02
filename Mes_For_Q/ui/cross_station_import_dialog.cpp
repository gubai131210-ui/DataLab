#include "cross_station_import_dialog.h"

#include "cross_station_result_builder.h"

#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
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

CrossStationImportDialog::CrossStationImportDialog(PresetRepository* repository, QWidget* parent)
    : QDialog(parent)
    , repository_(repository) {
    setWindowTitle(QStringLiteral("跨站别添加测试项"));
    setSizeGripEnabled(true);
    setMinimumSize(900, 560);

    auto* root = new QVBoxLayout(this);

    breadcrumb_label_ = new QLabel(this);
    breadcrumb_label_->setStyleSheet(QStringLiteral("font-weight:600;padding:4px 0;"));
    root->addWidget(breadcrumb_label_);

    splitter_ = new QSplitter(Qt::Horizontal, this);
    auto* line_panel = build_list_column(
        QStringLiteral("LineName"), &line_filter_, &line_list_, splitter_);
    auto* group_panel = build_list_column(
        QStringLiteral("WipGroup"), &group_filter_, &group_list_, splitter_);

    auto* item_panel = new QWidget(splitter_);
    auto* item_layout = new QVBoxLayout(item_panel);
    item_layout->setContentsMargins(0, 0, 0, 0);
    auto* item_header = new QHBoxLayout();
    item_header->addWidget(new QLabel(QStringLiteral("TestItem"), item_panel));
    item_header->addStretch(1);
    auto* select_all = new QPushButton(QStringLiteral("全选"), item_panel);
    auto* select_none = new QPushButton(QStringLiteral("全不选"), item_panel);
    auto* invert = new QPushButton(QStringLiteral("反选"), item_panel);
    item_header->addWidget(select_all);
    item_header->addWidget(select_none);
    item_header->addWidget(invert);
    item_layout->addLayout(item_header);
    item_filter_ = new QLineEdit(item_panel);
    item_filter_->setPlaceholderText(QStringLiteral("搜索..."));
    item_layout->addWidget(item_filter_);
    item_table_ = new QTableWidget(0, 3, item_panel);
    item_table_->setHorizontalHeaderLabels(
        {QStringLiteral("选择"), QStringLiteral("TestItem"), QStringLiteral("TestSpec")});
    item_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    item_table_->horizontalHeader()->setStretchLastSection(true);
    item_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    item_table_->setSelectionMode(QAbstractItemView::NoSelection);
    item_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    item_layout->addWidget(item_table_, 1);
    auto* append_button = new QPushButton(QStringLiteral("添加到任务清单"), item_panel);
    item_layout->addWidget(append_button);

    splitter_->addWidget(line_panel);
    splitter_->addWidget(group_panel);
    splitter_->addWidget(item_panel);
    splitter_->setStretchFactor(0, 1);
    splitter_->setStretchFactor(1, 1);
    splitter_->setStretchFactor(2, 2);
    splitter_->setSizes({200, 240, 420});
    root->addWidget(splitter_, 2);

    auto* staged_label = new QLabel(QStringLiteral("已添加任务清单"), this);
    root->addWidget(staged_label);
    staged_table_ = new QTableWidget(0, 5, this);
    staged_table_->setHorizontalHeaderLabels(
        {QStringLiteral("LineName"), QStringLiteral("WipGroup"), QStringLiteral("TestItem"),
         QStringLiteral("TestSpec"), QStringLiteral("操作")});
    staged_table_->horizontalHeader()->setStretchLastSection(false);
    staged_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    staged_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    staged_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    root->addWidget(staged_table_, 1);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Cancel | QDialogButtonBox::Ok, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确定"));
    root->addWidget(buttons);

    line_list_->setSelectionMode(QAbstractItemView::SingleSelection);
    group_list_->setSelectionMode(QAbstractItemView::SingleSelection);

    connect(line_list_, &QListWidget::currentRowChanged, this,
            &CrossStationImportDialog::on_line_selection_changed);
    connect(group_list_, &QListWidget::currentRowChanged, this,
            &CrossStationImportDialog::on_group_selection_changed);
    connect(line_filter_, &QLineEdit::textChanged, this, &CrossStationImportDialog::filter_lines);
    connect(group_filter_, &QLineEdit::textChanged, this, &CrossStationImportDialog::filter_groups);
    connect(item_filter_, &QLineEdit::textChanged, this, &CrossStationImportDialog::filter_items);
    connect(select_all, &QPushButton::clicked, this, &CrossStationImportDialog::select_all_items);
    connect(select_none, &QPushButton::clicked, this, &CrossStationImportDialog::select_none_items);
    connect(invert, &QPushButton::clicked, this, &CrossStationImportDialog::invert_selection);
    connect(item_table_, &QTableWidget::cellClicked, this,
            &CrossStationImportDialog::on_item_cell_clicked);
    connect(item_table_, &QTableWidget::itemChanged, this,
            &CrossStationImportDialog::on_item_check_changed);
    connect(append_button, &QPushButton::clicked, this,
            &CrossStationImportDialog::append_checked_items);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        if (staged_tasks_.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("提示"),
                                 QStringLiteral("请至少添加一个测试项。"));
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    reload_lines();
}

void CrossStationImportDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!initial_geometry_applied_) {
        fit_to_available_screen();
        initial_geometry_applied_ = true;
    }
}

void CrossStationImportDialog::fit_to_available_screen() {
    QWidget* anchor = parentWidget() != nullptr ? parentWidget() : this;
    QScreen* screen = reference_screen(anchor);
    if (screen == nullptr) {
        resize(960, 640);
        return;
    }

    const QRect available = screen->availableGeometry();
    constexpr double kWidthRatio = 0.88;
    constexpr double kHeightRatio = 0.82;
    constexpr int kMaxWidth = 1280;
    constexpr int kMaxHeight = 860;

    int width = qBound(minimumWidth(),
                       static_cast<int>(available.width() * kWidthRatio),
                       qMin(kMaxWidth, available.width() - 48));
    int height = qBound(minimumHeight(),
                        static_cast<int>(available.height() * kHeightRatio),
                        qMin(kMaxHeight, available.height() - 64));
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
        splitter_->setSizes(
            {content_width / 5, content_width * 2 / 5, content_width * 2 / 5});
    }
}

QVector<CrossStationTask> CrossStationImportDialog::tasks() const {
    return staged_tasks_;
}

void CrossStationImportDialog::reload_lines() {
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
        line_list_->setCurrentRow(0);
        on_line_selection_changed();
    } else {
        current_line_name_.clear();
        current_group_name_.clear();
        group_list_->clear();
        item_table_->setRowCount(0);
        update_breadcrumb();
    }
}

void CrossStationImportDialog::on_line_selection_changed() {
    if (line_list_->currentItem() == nullptr || line_list_->currentItem()->isHidden()) {
        current_line_name_.clear();
        refresh_groups();
        return;
    }
    current_line_name_ = line_list_->currentItem()->text();
    refresh_groups();
}

void CrossStationImportDialog::refresh_groups() {
    group_list_->blockSignals(true);
    group_list_->clear();
    if (line_list_->currentItem() == nullptr) {
        group_list_->blockSignals(false);
        item_table_->setRowCount(0);
        update_breadcrumb();
        return;
    }

    const qint64 line_id = line_list_->currentItem()->data(Qt::UserRole).toLongLong();
    const QVector<PresetWipGroup> groups = repository_->list_groups(line_id);
    for (const PresetWipGroup& group : groups) {
        auto* item = new QListWidgetItem(group.name, group_list_);
        item->setData(Qt::UserRole, group.id);
    }
    group_list_->blockSignals(false);
    filter_groups();
    if (group_list_->count() > 0) {
        for (int row = 0; row < group_list_->count(); ++row) {
            if (!group_list_->item(row)->isHidden()) {
                group_list_->setCurrentRow(row);
                break;
            }
        }
        on_group_selection_changed();
    } else {
        current_group_name_.clear();
        item_table_->setRowCount(0);
        update_breadcrumb();
    }
}

void CrossStationImportDialog::on_group_selection_changed() {
    if (group_list_->currentItem() == nullptr || group_list_->currentItem()->isHidden()) {
        current_group_name_.clear();
        item_table_->setRowCount(0);
        update_breadcrumb();
        return;
    }
    current_group_name_ = group_list_->currentItem()->text();
    refresh_items();
}

void CrossStationImportDialog::refresh_items() {
    if (group_list_->currentItem() == nullptr) {
        item_table_->setRowCount(0);
        update_breadcrumb();
        return;
    }
    const qint64 group_id = group_list_->currentItem()->data(Qt::UserRole).toLongLong();
    current_items_ = repository_->list_items(group_id);
    item_table_->setRowCount(current_items_.size());
    for (int row = 0; row < current_items_.size(); ++row) {
        const PresetTestItem& item = current_items_.at(row);
        auto* check_item = new QTableWidgetItem();
        check_item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        check_item->setCheckState(Qt::Checked);
        item_table_->setItem(row, 0, check_item);
        item_table_->setItem(row, 1, new QTableWidgetItem(item.test_item));
        item_table_->setItem(row, 2, new QTableWidgetItem(item.test_spec));
        apply_row_highlight(row, true);
    }
    filter_items();
    update_breadcrumb();
}

void CrossStationImportDialog::filter_lines() {
    const QString keyword = line_filter_->text().trimmed();
    for (int row = 0; row < line_list_->count(); ++row) {
        QListWidgetItem* item = line_list_->item(row);
        item->setHidden(!keyword.isEmpty()
                        && !item->text().contains(keyword, Qt::CaseInsensitive));
    }
}

void CrossStationImportDialog::filter_groups() {
    const QString keyword = group_filter_->text().trimmed();
    for (int row = 0; row < group_list_->count(); ++row) {
        QListWidgetItem* item = group_list_->item(row);
        item->setHidden(!keyword.isEmpty()
                        && !item->text().contains(keyword, Qt::CaseInsensitive));
    }
}

void CrossStationImportDialog::filter_items() {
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
}

void CrossStationImportDialog::set_item_row_visible(int row, bool visible) {
    if (row >= 0 && row < item_table_->rowCount()) {
        item_table_->setRowHidden(row, !visible);
    }
}

QTableWidgetItem* CrossStationImportDialog::check_item_at(int row) const {
    return item_table_->item(row, 0);
}

bool CrossStationImportDialog::row_is_checked(int row) const {
    const QTableWidgetItem* check_item = check_item_at(row);
    return check_item != nullptr && check_item->checkState() == Qt::Checked;
}

void CrossStationImportDialog::set_row_checked(int row, bool checked) {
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

void CrossStationImportDialog::on_item_check_changed(QTableWidgetItem* item) {
    if (item == nullptr || item->column() != 0) {
        return;
    }
    const int row = item->row();
    apply_row_highlight(row, item->checkState() == Qt::Checked);
}

void CrossStationImportDialog::apply_row_highlight(int row, bool checked) {
    const QColor background(checked ? kSelectedRowColor : QStringLiteral("#FFFFFF"));
    for (int column = 1; column < item_table_->columnCount(); ++column) {
        if (QTableWidgetItem* item = item_table_->item(row, column)) {
            item->setBackground(background);
        }
    }
}

void CrossStationImportDialog::select_all_items() {
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        if (!item_table_->isRowHidden(row)) {
            set_row_checked(row, true);
        }
    }
}

void CrossStationImportDialog::select_none_items() {
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        set_row_checked(row, false);
    }
}

void CrossStationImportDialog::invert_selection() {
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        if (!item_table_->isRowHidden(row)) {
            set_row_checked(row, !row_is_checked(row));
        }
    }
}

void CrossStationImportDialog::on_item_cell_clicked(int row, int column) {
    if (column == 0 || item_table_->isRowHidden(row)) {
        return;
    }
    set_row_checked(row, !row_is_checked(row));
}

bool CrossStationImportDialog::contains_task(const CrossStationTask& task) const {
    for (const CrossStationTask& existing : staged_tasks_) {
        if (cross_station_task_key_equal(existing, task)) {
            return true;
        }
    }
    return false;
}

void CrossStationImportDialog::append_checked_items() {
    if (current_line_name_.isEmpty() || current_group_name_.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("请先选择 LineName 和 WipGroup。"));
        return;
    }

    int added = 0;
    int skipped = 0;
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        if (item_table_->isRowHidden(row)) {
            continue;
        }
        if (!row_is_checked(row)) {
            continue;
        }
        CrossStationTask task;
        task.line_name = current_line_name_;
        task.wip_group = current_group_name_;
        task.test_item = item_table_->item(row, 1)->text().trimmed();
        task.test_spec = item_table_->item(row, 2)->text().trimmed();
        // 允许 TestItem / TestSpec 只填其中一个，两个都为空的行才视为无效。
        if (task.test_item.isEmpty() && task.test_spec.isEmpty()) {
            continue;
        }
        if (contains_task(task)) {
            ++skipped;
            continue;
        }
        staged_tasks_.append(task);
        ++added;
    }

    refresh_staged_table();
    update_breadcrumb();
    if (added == 0 && skipped == 0) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请至少勾选一个 TestItem。"));
    }
}

void CrossStationImportDialog::refresh_staged_table() {
    staged_table_->setRowCount(staged_tasks_.size());
    for (int row = 0; row < staged_tasks_.size(); ++row) {
        const CrossStationTask& task = staged_tasks_.at(row);
        staged_table_->setItem(row, 0, new QTableWidgetItem(task.line_name));
        staged_table_->setItem(row, 1, new QTableWidgetItem(task.wip_group));
        staged_table_->setItem(row, 2, new QTableWidgetItem(task.test_item));
        staged_table_->setItem(row, 3, new QTableWidgetItem(task.test_spec));
        auto* remove_button = new QPushButton(QStringLiteral("删除"), staged_table_);
        staged_table_->setCellWidget(row, 4, remove_button);
        connect(remove_button, &QPushButton::clicked, this, [this]() {
            auto* button = qobject_cast<QPushButton*>(sender());
            if (button == nullptr) {
                return;
            }
            for (int index = 0; index < staged_table_->rowCount(); ++index) {
                if (staged_table_->cellWidget(index, 4) == button) {
                    remove_staged_row(index);
                    return;
                }
            }
        });
    }
    staged_table_->resizeColumnsToContents();
}

void CrossStationImportDialog::remove_staged_row(int row) {
    if (row < 0 || row >= staged_tasks_.size()) {
        return;
    }
    staged_tasks_.removeAt(row);
    refresh_staged_table();
    update_breadcrumb();
}

void CrossStationImportDialog::update_breadcrumb() {
    breadcrumb_label_->setText(
        QStringLiteral("当前：%1 › %2 › 已添加 %3 项")
            .arg(current_line_name_.isEmpty() ? QStringLiteral("-") : current_line_name_,
                 current_group_name_.isEmpty() ? QStringLiteral("-") : current_group_name_)
            .arg(staged_tasks_.size()));
}
