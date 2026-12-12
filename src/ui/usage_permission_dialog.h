#pragma once

#include "application/license/license_service.h"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTextEdit>

namespace datalab::ui {

class UsagePermissionDialog final : public QDialog {
    Q_OBJECT

public:
    explicit UsagePermissionDialog(
        datalab::application::license::LicenseService* service,
        QWidget* parent = nullptr);

signals:
    void license_imported();

private slots:
    void copy_request_code();
    void import_license();

private:
    void refresh_state();

    datalab::application::license::LicenseService* service_ = nullptr;
    QLabel* status_label_ = nullptr;
    QLabel* mac_label_ = nullptr;
    QLabel* host_label_ = nullptr;
    QTextEdit* request_code_edit_ = nullptr;
    QLineEdit* license_input_ = nullptr;
    QLabel* message_label_ = nullptr;
};

}  // namespace datalab::ui
