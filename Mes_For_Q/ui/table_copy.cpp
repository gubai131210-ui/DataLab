#include "table_copy.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QMessageBox>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace {

// A tab or line break inside a cell would shift every following cell when pasted.
QString single_line(QString text) {
    text.replace(QLatin1Char('\t'), QLatin1Char(' '));
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return text;
}

QVector<int> sorted_values(const QSet<int>& values) {
    QVector<int> sorted(values.cbegin(), values.cend());
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}

constexpr qint64 kMaxCells = 250000;
constexpr qsizetype kMaxTextUnits = 8 * 1024 * 1024;

struct Selection {
    QSet<int> rows;
    QSet<int> columns;
    QSet<qint64> cells;
    qint64 width;
    qint64 remaining = kMaxCells;

    bool include(int top, int left, int bottom, int right) {
        const qint64 height = qint64(bottom) - top + 1;
        const qint64 span = qint64(right) - left + 1;
        if (height <= 0 || span <= 0 || height > remaining / span)
            return false;
        remaining -= height * span;
        for (int row = top; row <= bottom; ++row)
            rows.insert(row);
        for (int column = left; column <= right; ++column)
            columns.insert(column);
        // Two narrow disjoint selections can still produce a huge rectangular TSV.
        if (qint64(rows.size()) * columns.size() > kMaxCells)
            return false;
        for (int row = top; row <= bottom; ++row) {
            for (int column = left; column <= right; ++column)
                cells.insert(row * width + column);
        }
        return true;
    }
};

QString too_large(QString* error) {
    if (error)
        *error = QStringLiteral("选区超过 25 万个单元格或文本超过 16 MiB，请缩小选区或导出 Excel。");
    return {};
}

QString render(const QAbstractItemModel& model, const Selection& selection,
               bool with_headers, QString* error) {
    const auto rows = sorted_values(selection.rows);
    const auto columns = sorted_values(selection.columns);
    QString result;
    const qsizetype count = rows.size() + int(with_headers);
    for (qsizetype i = 0; i < count; ++i) {
        const bool header = with_headers && i == 0;
        const int row = header ? -1 : rows.at(i - int(with_headers));
        for (qsizetype j = 0; j < columns.size(); ++j) {
            if (i || j)
                result += j ? QLatin1Char('\t') : QLatin1Char('\n');
            const int column = columns.at(j);
            QString value;
            if (header)
                value = model.headerData(column, Qt::Horizontal).toString();
            else if (selection.cells.contains(row * selection.width + column))
                value = model.index(row, column).data().toString();
            if (value.size() > kMaxTextUnits - result.size())
                return too_large(error);
            result += single_line(std::move(value));
        }
    }
    return result;
}

void copy_selection(QAbstractItemView* view, bool with_headers) {
    if (!view->model() || !view->selectionModel())
        return;
    const auto ranges = view->selectionModel()->selection();
    if (ranges.isEmpty())
        return;
    QString error;
    const auto text = table_ranges_to_text(*view->model(), ranges, with_headers, &error);
    if (error.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
        return;
    }
    auto* notice = new QMessageBox(QMessageBox::Information, QStringLiteral("复制"),
                                   error, QMessageBox::Ok, view);
    notice->setAttribute(Qt::WA_DeleteOnClose);
    notice->open();
}

}  // namespace

QString table_ranges_to_text(const QAbstractItemModel& model, const QItemSelection& ranges,
                             bool with_headers, QString* error) {
    if (error)
        error->clear();
    Selection grid{{}, {}, {}, model.columnCount()};
    for (const auto& range : ranges) {
        if (range.isValid() && range.model() == &model
            && !grid.include(range.top(), range.left(), range.bottom(), range.right()))
            return too_large(error);
    }
    return render(model, grid, with_headers, error);
}

QString table_selection_to_text(const QAbstractItemModel& model, const QModelIndexList& selection,
                                bool with_headers) {
    Selection grid{{}, {}, {}, model.columnCount()};
    for (const auto& index : selection) {
        if (index.isValid() && index.model() == &model
            && !grid.include(index.row(), index.column(), index.row(), index.column()))
            return {};
    }
    return render(model, grid, with_headers, nullptr);
}

void install_table_copy(QAbstractItemView* view) {
    view->setSelectionBehavior(QAbstractItemView::SelectItems);
    view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view->setContextMenuPolicy(Qt::ActionsContextMenu);

    QAction* copy_action = new QAction(QStringLiteral("复制"), view);
    copy_action->setShortcut(QKeySequence::Copy);
    copy_action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(copy_action, &QAction::triggered, view,
                     [view]() { copy_selection(view, false); });
    view->addAction(copy_action);

    QAction* copy_with_headers_action = new QAction(QStringLiteral("复制（含表头）"), view);
    QObject::connect(copy_with_headers_action, &QAction::triggered, view,
                     [view]() { copy_selection(view, true); });
    view->addAction(copy_with_headers_action);

    QAction* select_all_action = new QAction(QStringLiteral("全选"), view);
    select_all_action->setShortcut(QKeySequence::SelectAll);
    select_all_action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(select_all_action, &QAction::triggered, view,
                     &QAbstractItemView::selectAll);
    view->addAction(select_all_action);
}
