#include "license_admin_window.h"

#include "license_record_dialog.h"

#include "domain/license/license_fingerprint.h"
#include "domain/license/license_token.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QWidget>

LicenseAdminWindow::LicenseAdminWindow(
    const std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize],
    LicenseAdminStore* store,
    QWidget* parent)
    : QMainWindow(parent)
    , store_(store)
{
    std::copy(
        private_key,
        private_key + datalab::domain::license::kEd25519PrivateKeySize,
        private_key_);

    setWindowTitle(QStringLiteral("DataLab 授权管理"));
    resize(760, 560);

    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);

    auto* intro = new QLabel(
        QStringLiteral("填写使用者名称，粘贴客户端「使用权限」页复制的申请码，生成永久授权码。"), central);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* user_group = new QGroupBox(QStringLiteral("使用者"), central);
    auto* user_layout = new QFormLayout(user_group);
    user_name_input_ = new QLineEdit(user_group);
    user_name_input_->setPlaceholderText(QStringLiteral("请输入使用者名称（必填）"));
    user_layout->addRow(QStringLiteral("使用者名称"), user_name_input_);
    root->addWidget(user_group);

    auto* request_group = new QGroupBox(QStringLiteral("申请码"), central);
    auto* request_layout = new QVBoxLayout(request_group);
    request_input_ = new QLineEdit(request_group);
    request_input_->setPlaceholderText(QStringLiteral("DLAB-REQ-...."));
    auto* parse_button = new QPushButton(QStringLiteral("解析申请码"), request_group);
    request_layout->addWidget(request_input_);
    request_layout->addWidget(parse_button, 0, Qt::AlignRight);
    root->addWidget(request_group);

    auto* fp_group = new QGroupBox(QStringLiteral("机器指纹"), central);
    auto* fp_layout = new QFormLayout(fp_group);
    fingerprint_view_ = new QPlainTextEdit(fp_group);
    fingerprint_view_->setReadOnly(true);
    fingerprint_view_->setFixedHeight(48);
    fp_layout->addRow(QStringLiteral("BLAKE2b"), fingerprint_view_);
    root->addWidget(fp_group);

    auto* out_group = new QGroupBox(QStringLiteral("授权码"), central);
    auto* out_layout = new QVBoxLayout(out_group);
    license_output_ = new QPlainTextEdit(out_group);
    license_output_->setReadOnly(true);
    license_output_->setFixedHeight(96);
    generate_button_ = new QPushButton(QStringLiteral("生成永久授权码"), out_group);
    auto* copy_button = new QPushButton(QStringLiteral("复制授权码"), out_group);
    generate_button_->setEnabled(false);
    copy_button->setEnabled(false);
    auto* button_row = new QHBoxLayout();
    button_row->addStretch(1);
    button_row->addWidget(generate_button_);
    button_row->addWidget(copy_button);
    out_layout->addWidget(license_output_);
    out_layout->addLayout(button_row);
    root->addWidget(out_group);

    auto* footer_row = new QHBoxLayout();
    auto* view_records_button = new QPushButton(QStringLiteral("查看记录"), central);
    footer_row->addStretch(1);
    footer_row->addWidget(view_records_button);
    root->addLayout(footer_row);

    setCentralWidget(central);

    connect(parse_button, &QPushButton::clicked, this, &LicenseAdminWindow::parse_request);
    connect(generate_button_, &QPushButton::clicked, this, &LicenseAdminWindow::generate_license);
    connect(copy_button, &QPushButton::clicked, this, &LicenseAdminWindow::copy_license);
    connect(view_records_button, &QPushButton::clicked, this, &LicenseAdminWindow::show_records);
    connect(user_name_input_, &QLineEdit::textChanged, this,
            &LicenseAdminWindow::update_generate_button_state);
    connect(license_output_, &QPlainTextEdit::textChanged, this, [copy_button, this]() {
        copy_button->setEnabled(!license_output_->toPlainText().trimmed().isEmpty());
    });
}

void LicenseAdminWindow::update_generate_button_state() {
    const bool can_generate =
        fingerprint_ready_ && !user_name_input_->text().trimmed().isEmpty();
    generate_button_->setEnabled(can_generate);
}

void LicenseAdminWindow::parse_request()
{
    const auto result = datalab::domain::license::parse_request_code(
        request_input_->text().trimmed().toStdString(), fingerprint_);
    if (!result.ok) {
        fingerprint_ready_ = false;
        update_generate_button_state();
        fingerprint_view_->setPlainText(QString::fromStdString(result.error_message));
        license_output_->clear();
        return;
    }
    fingerprint_ready_ = true;
    update_generate_button_state();
    fingerprint_view_->setPlainText(
        QString::fromStdString(datalab::domain::license::fingerprint_to_hex(fingerprint_)));
}

void LicenseAdminWindow::generate_license()
{
    if (!fingerprint_ready_) {
        return;
    }
    const QString user_name = user_name_input_->text().trimmed();
    if (user_name.isEmpty()) {
        QMessageBox::warning(
            this,
            QStringLiteral("DataLab 授权管理"),
            QStringLiteral("请先填写使用者名称。"));
        return;
    }

    const std::string issued_at =
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toStdString();
    std::string token;
    const auto result = datalab::domain::license::build_license_token_from_fingerprint(
        fingerprint_, private_key_, issued_at, token);
    if (!result.ok) {
        license_output_->setPlainText(QString::fromStdString(result.error_message));
        return;
    }

    const QString license_code = QString::fromStdString(token);
    license_output_->setPlainText(license_code);

    if (store_ == nullptr || !store_->is_open()) {
        QMessageBox::warning(
            this,
            QStringLiteral("DataLab 授权管理"),
            QStringLiteral("授权码已生成，但数据库未打开，无法保存记录。"));
        return;
    }

    QString save_error;
    const bool saved = store_->insert_record(
        user_name,
        request_input_->text().trimmed(),
        license_code,
        fingerprint_view_->toPlainText().trimmed(),
        QString::fromStdString(issued_at),
        &save_error);
    if (!saved) {
        QMessageBox::warning(
            this,
            QStringLiteral("DataLab 授权管理"),
            QStringLiteral("授权码已生成，但记录保存失败：%1").arg(save_error));
    }
}

void LicenseAdminWindow::copy_license()
{
    QApplication::clipboard()->setText(license_output_->toPlainText().trimmed());
}

void LicenseAdminWindow::show_records()
{
  if (store_ == nullptr || !store_->is_open()) {
        QMessageBox::warning(
            this,
            QStringLiteral("授权记录"),
            QStringLiteral("数据库未打开，无法查看记录。"));
        return;
    }
    LicenseRecordDialog dialog(store_, this);
    dialog.exec();
}
