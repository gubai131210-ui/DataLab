#pragma once

#include <QSplitter>

#include "ui/output_workspace.h"
#include "ui/worksheet_model.h"
#include "ui/worksheet_sort_filter_proxy.h"
#include "ui/worksheet_view.h"

namespace datalab::acceptance {

// One persistent workspace. No production settings, credentials or project paths.
class DesktopSession final {
public:
    DesktopSession();
    void exercise(const domain::DataTable& table, const domain::OutputPage& page);

private:
    void present(const domain::DataTable& table, const domain::OutputPage& page);
    void release();

    WorksheetModel model_;
    ui::WorksheetSortFilterProxyModel proxy_;
    QSplitter window_;
    WorksheetView sheet_;
    OutputWorkspace output_;
};

}  // namespace datalab::acceptance
