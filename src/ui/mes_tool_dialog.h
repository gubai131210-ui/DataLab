#pragma once

#include "domain/quality_types.h"

#include <QDialog>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <memory>
#include <optional>

class MesShellWidget;
class QLabel;
class QPushButton;
struct MesResultRows;

namespace datalab::ui {

// Nonmodal hosts retain the window. A modal host consumes the result on accept.
class MesToolDialog final : public QDialog {
    Q_OBJECT

public:
    explicit MesToolDialog(QWidget* parent = nullptr);
    ~MesToolDialog() override;
    std::optional<datalab::domain::DataTable> imported_table();
    void reject() override;

protected:
    void showEvent(QShowEvent* event) override;

signals:
    // Emitted when the user asks to send a result table to the DataLab workspace.
    void table_import_requested(const datalab::domain::DataTable& table);

private slots:
    void on_batch_running_changed(bool running);
    void import_to_workspace();
    void import_cross_station_to_workspace();

private:
    QPushButton* close_button_ = nullptr;
    void import_result_table(const QStringList& headers, MesResultRows source,
                             const QString& api_name);
    MesShellWidget* shell_ = nullptr;
    QLabel* import_status_ = nullptr;
    bool import_running_ = false;
    std::shared_ptr<std::atomic_bool> cancel_import_;
    std::optional<datalab::domain::DataTable> modal_result_;
};

}  // namespace datalab::ui
