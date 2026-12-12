#pragma once

#include "domain/license/license_fingerprint.h"
#include "domain/license/license_types.h"
#include "license_admin_store.h"

#include <QMainWindow>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>

class LicenseAdminWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit LicenseAdminWindow(
        const std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize],
        LicenseAdminStore* store,
        QWidget* parent = nullptr);

private slots:
    void parse_request();
    void generate_license();
    void copy_license();
    void show_records();

private:
    void update_generate_button_state();

    std::uint8_t private_key_[datalab::domain::license::kEd25519PrivateKeySize]{};
    datalab::domain::license::FingerprintBytes fingerprint_{};
    bool fingerprint_ready_ = false;
    LicenseAdminStore* store_ = nullptr;

    QLineEdit* user_name_input_ = nullptr;
    QLineEdit* request_input_ = nullptr;
    QPlainTextEdit* fingerprint_view_ = nullptr;
    QPlainTextEdit* license_output_ = nullptr;
    QPushButton* generate_button_ = nullptr;
};
