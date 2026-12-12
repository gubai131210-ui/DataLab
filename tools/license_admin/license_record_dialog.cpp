#include "license_record_dialog.h"

#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

namespace {

constexpr int kColumnCreatedAt = 0;
constexpr int kColumnUserName = 1;
constexpr int kColumnRequestCode = 2;
constexpr int kColumnLicenseCode = 3;

class LicenseRecordTableModel final : public QAbstractTableModel {
public:
    explicit LicenseRecordTableModel(QObject* parent = nullptr)
        : QAbstractTableModel(parent) {}

    void set_rows(const QVector<LicenseRecordRow>& rows) {
        beginResetModel();
        rows_ = rows;
        endResetModel();
    }

    const LicenseRecordRow* row_at(int index) const {
        if (index < 0 || index >= rows_.size()) {
            return nullptr;
        }
        return &rows_.at(index);
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : rows_.size();
    }

    int columnCount(const QModelIndex& parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : 4;
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()) {
            return {};
        }
        if (role != Qt::DisplayRole) {
            return {};
        }
        const LicenseRecordRow& row = rows_.at(index.row());
        switch (index.column()) {
        case kColumnCreatedAt:
            return row.created_at;
        case kColumnUserName:
            return row.user_name;
        case kColumnRequestCode:
            return row.request_code;
        case kColumnLicenseCode:
            return row.license_code;
        default:
            return {};
        }
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override {
        if (role != Qt::DisplayRole || orientation != Qt::Horizontal) {
            return {};
        }
        switch (section) {
        case kColumnCreatedAt:
            return QStringLiteral("生成时间");
        case kColumnUserName:
            return QStringLiteral("使用者名称");
        case kColumnRequestCode:
            return QStringLiteral("申请码");
        case kColumnLicenseCode:
            return QStringLiteral("授权码");
        default:
            return {};
        }
    }

private:
    QVector<LicenseRecordRow> rows_;
};

}  // namespace

LicenseRecordDialog::LicenseRecordDialog(LicenseAdminStore* store, QWidget* parent)
    : QDialog(parent)
    , store_(store) {
    setWindowTitle(QStringLiteral("授权记录"));
    resize(900, 480);
    setup_ui();
    refresh_records();
}

void LicenseRecordDialog::setup_ui() {
    auto* root = new QVBoxLayout(this);

    model_ = new LicenseRecordTableModel(this);
    table_ = new QTableView(this);
    table_->setModel(model_);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    root->addWidget(table_, 1);

    copy_request_button_ = new QPushButton(QStringLiteral("复制申请码"), this);
    copy_license_button_ = new QPushButton(QStringLiteral("复制授权码"), this);
    auto* refresh_button = new QPushButton(QStringLiteral("刷新"), this);
    auto* close_button = new QPushButton(QStringLiteral("关闭"), this);
    copy_request_button_->setEnabled(false);
    copy_license_button_->setEnabled(false);

    auto* button_row = new QHBoxLayout();
    button_row->addWidget(copy_request_button_);
    button_row->addWidget(copy_license_button_);
    button_row->addStretch(1);
    button_row->addWidget(refresh_button);
    button_row->addWidget(close_button);
    root->addLayout(button_row);

    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this]() { update_copy_buttons(); });
    connect(copy_request_button_, &QPushButton::clicked, this,
            &LicenseRecordDialog::copy_request_code);
    connect(copy_license_button_, &QPushButton::clicked, this,
            &LicenseRecordDialog::copy_license_code);
    connect(refresh_button, &QPushButton::clicked, this, &LicenseRecordDialog::refresh_records);
    connect(close_button, &QPushButton::clicked, this, &QDialog::accept);
}

void LicenseRecordDialog::refresh_records() {
    QString error;
    const QVector<LicenseRecordRow> rows = store_->list_records(&error);
    if (!error.isEmpty() && rows.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("授权记录"), error);
    }
    static_cast<LicenseRecordTableModel*>(model_)->set_rows(rows);
    table_->resizeColumnsToContents();
    update_copy_buttons();
}

void LicenseRecordDialog::update_copy_buttons() {
    const QModelIndexList selected = table_->selectionModel()->selectedRows();
    const bool has_row = !selected.isEmpty();
    copy_request_button_->setEnabled(has_row);
    copy_license_button_->setEnabled(has_row);
}

void LicenseRecordDialog::copy_request_code() {
    const QModelIndexList selected = table_->selectionModel()->selectedRows();
    if (selected.isEmpty()) {
        return;
    }
    const LicenseRecordRow* row =
        static_cast<LicenseRecordTableModel*>(model_)->row_at(selected.first().row());
    if (row == nullptr) {
        return;
    }
    QApplication::clipboard()->setText(row->request_code);
}

void LicenseRecordDialog::copy_license_code() {
    const QModelIndexList selected = table_->selectionModel()->selectedRows();
    if (selected.isEmpty()) {
        return;
    }
    const LicenseRecordRow* row =
        static_cast<LicenseRecordTableModel*>(model_)->row_at(selected.first().row());
    if (row == nullptr) {
        return;
    }
    QApplication::clipboard()->setText(row->license_code);
}
