#pragma once

#include <QModelIndexList>
#include <QItemSelection>
#include <QString>

class QAbstractItemModel;
class QAbstractItemView;

// Tab-separated text of the selected cells, ready to paste into Excel. Cells are laid out
// on the grid spanned by the selected rows and columns; unselected cells inside that grid
// are left empty. `with_headers` prepends the column titles.
QString table_selection_to_text(const QAbstractItemModel& model, const QModelIndexList& selection,
                                bool with_headers);
QString table_ranges_to_text(const QAbstractItemModel& model, const QItemSelection& ranges,
                             bool with_headers, QString* error);

// Lets the user select a block of cells in a result table and copy it with Ctrl+C or the
// right-click menu. Whole rows are still selectable from the row header.
void install_table_copy(QAbstractItemView* view);
