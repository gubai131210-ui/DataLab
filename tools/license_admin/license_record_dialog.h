#pragma once

#include "license_admin_store.h"

#include <QAbstractTableModel>
#include <QDialog>
#include <QPushButton>
#include <QTableView>

class LicenseRecordDialog final : public QDialog {
    Q_OBJECT

public:
    explicit LicenseRecordDialog(LicenseAdminStore* store, QWidget* parent = nullptr);

private slots:
    void refresh_records();
    void copy_request_code();
    void copy_license_code();

private:
    void setup_ui();
    void update_copy_buttons();

    LicenseAdminStore* store_ = nullptr;
    QAbstractTableModel* model_ = nullptr;
    QTableView* table_ = nullptr;
    QPushButton* copy_request_button_ = nullptr;
    QPushButton* copy_license_button_ = nullptr;
};
