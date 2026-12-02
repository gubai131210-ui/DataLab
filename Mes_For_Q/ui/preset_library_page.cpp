#include "preset_library_page.h"

#include "mes/preset_text_parser.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QPushButton* make_button(const QString& text, QWidget* parent) {
    auto* button = new QPushButton(text, parent);
    button->setMinimumHeight(28);
    return button;
}

}  // namespace

PresetLibraryPage::PresetLibraryPage(PresetRepository* repository, QWidget* parent)
    : QWidget(parent)
    , repository_(repository) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    auto* title = new QLabel(QStringLiteral("<b>测试项库管理</b>"), this);
    title->setStyleSheet(QStringLiteral("font-size:15px;"));
    root->addWidget(title);

    auto* hint = new QLabel(
        QStringLiteral("LineName 仅用于本地分类，不会发送给 MES。WipGroup 对应 TestValueQuery 与 "
                       "QueryFlexibleLink 的 Group。"),
        this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#555;"));
    root->addWidget(hint);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    auto* line_panel = new QWidget(splitter);
    auto* line_layout = new QVBoxLayout(line_panel);
    line_layout->setContentsMargins(0, 0, 0, 0);
    line_layout->addWidget(new QLabel(QStringLiteral("LineName"), line_panel));
    line_list_ = new QListWidget(line_panel);
    auto* line_add = make_button(QStringLiteral("新增"), line_panel);
    auto* line_rename = make_button(QStringLiteral("改名"), line_panel);
    auto* line_delete = make_button(QStringLiteral("删除"), line_panel);
    auto* line_up = make_button(QStringLiteral("上移"), line_panel);
    auto* line_buttons = new QHBoxLayout();
    line_buttons->addWidget(line_add);
    line_buttons->addWidget(line_rename);
    line_buttons->addWidget(line_delete);
    line_buttons->addWidget(line_up);
    line_layout->addWidget(line_list_, 1);
    line_layout->addLayout(line_buttons);
    connect(line_add, &QPushButton::clicked, this, &PresetLibraryPage::add_line);
    connect(line_rename, &QPushButton::clicked, this, &PresetLibraryPage::rename_line);
    connect(line_delete, &QPushButton::clicked, this, &PresetLibraryPage::delete_line);
    connect(line_up, &QPushButton::clicked, this, &PresetLibraryPage::move_line_up);

    auto* group_panel = new QWidget(splitter);
    auto* group_layout = new QVBoxLayout(group_panel);
    group_layout->setContentsMargins(0, 0, 0, 0);
    group_layout->addWidget(new QLabel(QStringLiteral("WipGroup"), group_panel));
    group_list_ = new QListWidget(group_panel);
    auto* group_add = make_button(QStringLiteral("新增"), group_panel);
    auto* group_rename = make_button(QStringLiteral("改名"), group_panel);
    auto* group_delete = make_button(QStringLiteral("删除"), group_panel);
    auto* group_up = make_button(QStringLiteral("上移"), group_panel);
    auto* group_buttons = new QHBoxLayout();
    group_buttons->addWidget(group_add);
    group_buttons->addWidget(group_rename);
    group_buttons->addWidget(group_delete);
    group_buttons->addWidget(group_up);
    group_layout->addWidget(group_list_, 1);
    group_layout->addLayout(group_buttons);
    group_paste_edit_ = new QTextEdit(group_panel);
    group_paste_edit_->setPlaceholderText(
        QStringLiteral("从 Excel 复制 WipGroup 名称，每行一个，粘贴到这里。"));
    group_paste_edit_->setMaximumHeight(70);
    auto* group_parse_button = make_button(QStringLiteral("解析并追加 Group"), group_panel);
    group_layout->addWidget(group_paste_edit_);
    group_layout->addWidget(group_parse_button);
    connect(group_add, &QPushButton::clicked, this, &PresetLibraryPage::add_group);
    connect(group_rename, &QPushButton::clicked, this, &PresetLibraryPage::rename_group);
    connect(group_delete, &QPushButton::clicked, this, &PresetLibraryPage::delete_group);
    connect(group_up, &QPushButton::clicked, this, &PresetLibraryPage::move_group_up);
    connect(group_parse_button, &QPushButton::clicked, this,
            &PresetLibraryPage::parse_and_append_groups);

    auto* item_panel = new QWidget(splitter);
    auto* item_layout = new QVBoxLayout(item_panel);
    item_layout->setContentsMargins(0, 0, 0, 0);
    item_layout->addWidget(new QLabel(QStringLiteral("TestItem / TestSpec"), item_panel));
    item_table_ = new QTableWidget(0, 2, item_panel);
    item_table_->setHorizontalHeaderLabels(
        {QStringLiteral("TestItem"), QStringLiteral("TestSpec")});
    item_table_->horizontalHeader()->setStretchLastSection(true);
    item_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    item_table_->setAlternatingRowColors(true);
    auto* item_add = make_button(QStringLiteral("新增行"), item_panel);
    auto* item_delete = make_button(QStringLiteral("删选中"), item_panel);
    auto* item_up = make_button(QStringLiteral("上移"), item_panel);
    auto* item_down = make_button(QStringLiteral("下移"), item_panel);
    auto* item_save = make_button(QStringLiteral("保存当前组"), item_panel);
    auto* item_buttons = new QHBoxLayout();
    item_buttons->addWidget(item_add);
    item_buttons->addWidget(item_delete);
    item_buttons->addWidget(item_up);
    item_buttons->addWidget(item_down);
    item_buttons->addWidget(item_save);
    item_layout->addWidget(item_table_, 1);
    item_layout->addLayout(item_buttons);
    connect(item_add, &QPushButton::clicked, this, &PresetLibraryPage::add_item_row);
    connect(item_delete, &QPushButton::clicked, this, &PresetLibraryPage::delete_selected_items);
    connect(item_up, &QPushButton::clicked, this, &PresetLibraryPage::move_item_up);
    connect(item_down, &QPushButton::clicked, this, &PresetLibraryPage::move_item_down);
    connect(item_save, &QPushButton::clicked, this, &PresetLibraryPage::save_items);

    auto* paste_panel = new QWidget(item_panel);
    auto* paste_layout = new QHBoxLayout(paste_panel);
    paste_layout->setContentsMargins(0, 0, 0, 0);

    auto* item_paste_column = new QVBoxLayout();
    item_paste_column->addWidget(
        new QLabel(QStringLiteral("TestItem（每行一项，与右侧同行对应）"), paste_panel));
    test_item_paste_edit_ = new QTextEdit(paste_panel);
    test_item_paste_edit_->setPlaceholderText(
        QStringLiteral("从 Excel 复制 TestItem 列，粘贴到这里。"));
    test_item_paste_edit_->setMaximumHeight(90);
    item_paste_column->addWidget(test_item_paste_edit_);

    auto* spec_paste_column = new QVBoxLayout();
    spec_paste_column->addWidget(
        new QLabel(QStringLiteral("TestSpec（每行一项，与左侧同行对应）"), paste_panel));
    test_spec_paste_edit_ = new QTextEdit(paste_panel);
    test_spec_paste_edit_->setPlaceholderText(
        QStringLiteral("从 Excel 复制 TestSpec 列，粘贴到这里。"));
    test_spec_paste_edit_->setMaximumHeight(90);
    spec_paste_column->addWidget(test_spec_paste_edit_);

    paste_layout->addLayout(item_paste_column, 1);
    paste_layout->addLayout(spec_paste_column, 1);

    auto* parse_button = make_button(QStringLiteral("解析并追加"), item_panel);
    item_layout->addWidget(paste_panel);
    item_layout->addWidget(parse_button);
    connect(parse_button, &QPushButton::clicked, this, &PresetLibraryPage::parse_and_append);

    splitter->addWidget(line_panel);
    splitter->addWidget(group_panel);
    splitter->addWidget(item_panel);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 2);
    splitter->setSizes({180, 220, 420});
    root->addWidget(splitter, 1);

    status_label_ = new QLabel(this);
    status_label_->setStyleSheet(QStringLiteral("color:#666;"));
    root->addWidget(status_label_);

    connect(line_list_, &QListWidget::currentRowChanged, this,
            &PresetLibraryPage::on_line_selection_changed);
    connect(group_list_, &QListWidget::currentRowChanged, this,
            &PresetLibraryPage::on_group_selection_changed);
    connect(repository_, &PresetRepository::data_changed, this, &PresetLibraryPage::reload_lines);

    reload_lines();
}

void PresetLibraryPage::reload_lines() {
    const qint64 previous_line = selected_line_id();
    const qint64 previous_group = selected_group_id();
    line_list_->clear();
    const QVector<PresetLine> lines = repository_->list_lines();
    int restore_index = 0;
    for (int i = 0; i < lines.size(); ++i) {
        const PresetLine& line = lines.at(i);
        auto* item = new QListWidgetItem(line.name, line_list_);
        item->setData(Qt::UserRole, line.id);
        if (line.id == previous_line) {
            restore_index = i;
        }
    }
    if (lines.isEmpty()) {
        group_list_->clear();
        item_table_->setRowCount(0);
        status_label_->setText(QStringLiteral("请先新增 LineName。"));
        return;
    }
    line_list_->setCurrentRow(restore_index);
    refresh_groups();
    for (int i = 0; i < group_list_->count(); ++i) {
        if (group_list_->item(i)->data(Qt::UserRole).toLongLong() == previous_group) {
            group_list_->setCurrentRow(i);
            break;
        }
    }
}

void PresetLibraryPage::on_line_selection_changed() {
    refresh_groups();
}

void PresetLibraryPage::on_group_selection_changed() {
    refresh_items();
}

void PresetLibraryPage::refresh_groups() {
    group_list_->clear();
    item_table_->setRowCount(0);
    const qint64 line_id = selected_line_id();
    if (line_id <= 0) {
        return;
    }
    for (const PresetWipGroup& group : repository_->list_groups(line_id)) {
        auto* item = new QListWidgetItem(group.name, group_list_);
        item->setData(Qt::UserRole, group.id);
    }
    if (group_list_->count() > 0) {
        group_list_->setCurrentRow(0);
    } else {
        status_label_->setText(QStringLiteral("请为当前 Line 新增 WipGroup。"));
    }
}

void PresetLibraryPage::refresh_items() {
    item_table_->setRowCount(0);
    const qint64 group_id = selected_group_id();
    if (group_id <= 0) {
        return;
    }
    const QVector<PresetTestItem> items = repository_->list_items(group_id);
    item_table_->setRowCount(items.size());
    for (int row = 0; row < items.size(); ++row) {
        const PresetTestItem& item = items.at(row);
        auto* item_cell = new QTableWidgetItem(item.test_item);
        item_cell->setData(Qt::UserRole, item.id);
        item_table_->setItem(row, 0, item_cell);
        item_table_->setItem(row, 1, new QTableWidgetItem(item.test_spec));
    }
    status_label_->setText(QStringLiteral("当前组共 %1 项。").arg(items.size()));
}

qint64 PresetLibraryPage::selected_line_id() const {
    if (line_list_->currentItem() == nullptr) {
        return 0;
    }
    return line_list_->currentItem()->data(Qt::UserRole).toLongLong();
}

qint64 PresetLibraryPage::selected_group_id() const {
    if (group_list_->currentItem() == nullptr) {
        return 0;
    }
    return group_list_->currentItem()->data(Qt::UserRole).toLongLong();
}

void PresetLibraryPage::add_line() {
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("新增 LineName"), QStringLiteral("名称："),
        QLineEdit::Normal, {}, &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }
    QString error;
    if (!repository_->insert_line(name, nullptr, &error)) {
        show_error(error);
        return;
    }
    reload_lines();
    line_list_->setCurrentRow(line_list_->count() - 1);
}

void PresetLibraryPage::rename_line() {
    if (line_list_->currentItem() == nullptr) {
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("修改 LineName"), QStringLiteral("名称："),
        QLineEdit::Normal, line_list_->currentItem()->text(), &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }
    QString error;
    if (!repository_->rename_line(selected_line_id(), name, &error)) {
        show_error(error);
        return;
    }
    reload_lines();
}

void PresetLibraryPage::delete_line() {
    if (line_list_->currentItem() == nullptr) {
        return;
    }
    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除 LineName"),
        QStringLiteral("删除 Line「%1」将同时删除其下全部 WipGroup 与 TestItem，是否继续？")
            .arg(line_list_->currentItem()->text()));
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString error;
    if (!repository_->delete_line(selected_line_id(), &error)) {
        show_error(error);
        return;
    }
    reload_lines();
}

void PresetLibraryPage::move_line_up() {
    QString error;
    if (!repository_->move_line(selected_line_id(), true, &error)) {
        show_error(error);
        return;
    }
    reload_lines();
}

void PresetLibraryPage::add_group() {
    if (selected_line_id() <= 0) {
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("新增 WipGroup"), QStringLiteral("名称："),
        QLineEdit::Normal, {}, &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }
    QString error;
    if (!repository_->insert_group(selected_line_id(), name, nullptr, &error)) {
        show_error(error);
        return;
    }
    refresh_groups();
    group_list_->setCurrentRow(group_list_->count() - 1);
}

void PresetLibraryPage::rename_group() {
    if (group_list_->currentItem() == nullptr) {
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("修改 WipGroup"), QStringLiteral("名称："),
        QLineEdit::Normal, group_list_->currentItem()->text(), &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }
    QString error;
    if (!repository_->rename_group(selected_group_id(), name, &error)) {
        show_error(error);
        return;
    }
    refresh_groups();
}

void PresetLibraryPage::delete_group() {
    if (group_list_->currentItem() == nullptr) {
        return;
    }
    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除 WipGroup"),
        QStringLiteral("删除 Group「%1」将同时删除其下全部 TestItem，是否继续？")
            .arg(group_list_->currentItem()->text()));
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString error;
    if (!repository_->delete_group(selected_group_id(), &error)) {
        show_error(error);
        return;
    }
    refresh_groups();
}

void PresetLibraryPage::move_group_up() {
    QString error;
    if (!repository_->move_group(selected_group_id(), true, &error)) {
        show_error(error);
        return;
    }
    refresh_groups();
}

void PresetLibraryPage::add_item_row() {
    const int row = item_table_->rowCount();
    item_table_->insertRow(row);
    item_table_->setItem(row, 0, new QTableWidgetItem());
    item_table_->setItem(row, 1, new QTableWidgetItem());
}

void PresetLibraryPage::delete_selected_items() {
    const qint64 group_id = selected_group_id();
    if (group_id <= 0) {
        return;
    }
    const QList<QTableWidgetItem*> selected = item_table_->selectedItems();
    if (selected.isEmpty()) {
        return;
    }
    QSet<int> rows;
    for (QTableWidgetItem* item : selected) {
        rows.insert(item->row());
    }
    QVector<qint64> ids;
    QList<int> sorted_rows = rows.values();
    std::sort(sorted_rows.begin(), sorted_rows.end(), std::greater<int>());
    for (int row : sorted_rows) {
        QTableWidgetItem* item_cell = item_table_->item(row, 0);
        if (item_cell != nullptr && item_cell->data(Qt::UserRole).toLongLong() > 0) {
            ids.append(item_cell->data(Qt::UserRole).toLongLong());
        }
        item_table_->removeRow(row);
    }
    if (!ids.isEmpty()) {
        QString error;
        repository_->delete_items(group_id, ids, &error);
        if (!error.isEmpty()) {
            show_error(error);
        }
    }
}

void PresetLibraryPage::move_item_up() {
    const int row = item_table_->currentRow();
    if (row <= 0) {
        return;
    }
    QTableWidgetItem* item_cell = item_table_->item(row, 0);
    if (item_cell == nullptr) {
        return;
    }
    const qint64 item_id = item_cell->data(Qt::UserRole).toLongLong();
    if (item_id > 0) {
        QString error;
        repository_->move_item(item_id, true, &error);
        if (!error.isEmpty()) {
            show_error(error);
        }
    }
    refresh_items();
    item_table_->setCurrentCell(qMax(0, row - 1), 0);
}

void PresetLibraryPage::move_item_down() {
    const int row = item_table_->currentRow();
    if (row < 0 || row >= item_table_->rowCount() - 1) {
        return;
    }
    QTableWidgetItem* item_cell = item_table_->item(row, 0);
    if (item_cell == nullptr) {
        return;
    }
    const qint64 item_id = item_cell->data(Qt::UserRole).toLongLong();
    if (item_id > 0) {
        QString error;
        repository_->move_item(item_id, false, &error);
        if (!error.isEmpty()) {
            show_error(error);
        }
    }
    refresh_items();
    item_table_->setCurrentCell(qMin(item_table_->rowCount() - 1, row + 1), 0);
}

QVector<PresetTestItem> PresetLibraryPage::items_from_table() const {
    QVector<PresetTestItem> items;
    // 未编辑过的单元格 text() 返回 null QString（不是空串）。null 写入 SQLite 会变成 NULL，
    // 触发 test_items 的 NOT NULL 约束错误，因此这里统一规范化为空串。
    const auto cell_text = [this](int row, int column) {
        const QTableWidgetItem* cell = item_table_->item(row, column);
        if (cell == nullptr) {
            return QStringLiteral("");
        }
        const QString text = cell->text().trimmed();
        return text.isNull() ? QStringLiteral("") : text;
    };
    for (int row = 0; row < item_table_->rowCount(); ++row) {
        const QString test_item = cell_text(row, 0);
        const QString test_spec = cell_text(row, 1);
        // TestItem / TestSpec 允许只填其中一个，两个都空才忽略。
        if (test_item.isEmpty() && test_spec.isEmpty()) {
            continue;
        }
        PresetTestItem item;
        if (item_table_->item(row, 0) != nullptr) {
            item.id = item_table_->item(row, 0)->data(Qt::UserRole).toLongLong();
        }
        item.test_item = test_item;
        item.test_spec = test_spec;
        items.append(item);
    }
    return items;
}

void PresetLibraryPage::parse_and_append_groups() {
    const qint64 line_id = selected_line_id();
    if (line_id <= 0) {
        show_error(QStringLiteral("请先选择 LineName。"));
        return;
    }
    QString error;
    const NameListParseResult parsed = parse_name_list_text(
        group_paste_edit_->toPlainText(), &error);
    if (parsed.names.isEmpty()) {
        show_error(error.isEmpty() ? QStringLiteral("没有可追加的 WipGroup。") : error);
        return;
    }
    int skipped = 0;
    if (!repository_->append_groups(line_id, parsed.names, &skipped, &error)) {
        show_error(error);
        return;
    }
    group_paste_edit_->clear();
    refresh_groups();
    const int added = parsed.names.size() - skipped;
    status_label_->setText(
        QStringLiteral("已追加 %1 个 WipGroup，跳过重复 %2 个。")
            .arg(added)
            .arg(skipped + parsed.skipped_duplicates));
}

void PresetLibraryPage::parse_and_append() {
    const qint64 group_id = selected_group_id();
    if (group_id <= 0) {
        show_error(QStringLiteral("请先选择 WipGroup。"));
        return;
    }
    QString error;
    const PresetTextParseResult parsed = parse_test_value_paired_lines(
        test_item_paste_edit_->toPlainText(),
        test_spec_paste_edit_->toPlainText(),
        &error);
    if (parsed.items.isEmpty()) {
        show_error(error.isEmpty() ? QStringLiteral("没有可追加的数据。") : error);
        return;
    }
    QVector<PresetTestItem> to_append;
    for (const TestValueInput& input : parsed.items) {
        PresetTestItem item;
        item.test_item = input.test_item;
        item.test_spec = input.test_spec;
        to_append.append(item);
    }
    int skipped = 0;
    if (!repository_->append_items(group_id, to_append, &skipped, &error)) {
        show_error(error);
        return;
    }
    test_item_paste_edit_->clear();
    test_spec_paste_edit_->clear();
    refresh_items();
    status_label_->setText(
        QStringLiteral("已追加 %1 项，跳过重复 %2 项。")
            .arg(to_append.size() - skipped)
            .arg(skipped + parsed.skipped_duplicates));
}

void PresetLibraryPage::save_items() {
    const qint64 group_id = selected_group_id();
    if (group_id <= 0) {
        show_error(QStringLiteral("请先选择 WipGroup。"));
        return;
    }
    QString error;
    if (!repository_->replace_items(group_id, items_from_table(), &error)) {
        show_error(error);
        return;
    }
    refresh_items();
    status_label_->setText(QStringLiteral("已保存当前组。"));
}

void PresetLibraryPage::show_error(const QString& message) {
    QMessageBox::warning(this, QStringLiteral("测试项库"), message);
}
