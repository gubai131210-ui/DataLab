#include "ui/usage_permission_dialog.h"

#include "domain/license/license_types.h"
#include "ui/app_ui_tr.h"

#include <QApplication>
#include <QClipboard>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QMessageBox>
#include <QVBoxLayout>

namespace datalab::ui {

UsagePermissionDialog::UsagePermissionDialog(
    datalab::application::license::LicenseService* service,
    QWidget* parent)
    : QDialog(parent),
      service_(service)
{
    setWindowTitle(ui_tr("使用权限"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/Q_MES.ico")));
    resize(640, 520);
    setMinimumWidth(560);

    auto* root = new QVBoxLayout(this);

    status_label_ = new QLabel(this);
    status_label_->setWordWrap(true);
    status_label_->setStyleSheet(QStringLiteral(
        "font-size:14px; font-weight:600; padding:8px 10px;"
        " background:#eef8f7; border:1px solid #c7e5e1; border-radius:6px;"));
    root->addWidget(status_label_);

    auto* machine_group = new QGroupBox(ui_tr("机器信息"), this);
    auto* machine_form = new QFormLayout(machine_group);
    mac_label_ = new QLabel(machine_group);
    host_label_ = new QLabel(machine_group);
    mac_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    host_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    machine_form->addRow(ui_tr("MAC 地址"), mac_label_);
    machine_form->addRow(ui_tr("计算机名"), host_label_);
    root->addWidget(machine_group);

    auto* request_group = new QGroupBox(ui_tr("申请码"), this);
    auto* request_layout = new QVBoxLayout(request_group);
    request_code_edit_ = new QTextEdit(request_group);
    request_code_edit_->setReadOnly(true);
    request_code_edit_->setFixedHeight(72);
    auto* copy_button = new QPushButton(ui_tr("复制申请码"), request_group);
    request_layout->addWidget(request_code_edit_);
    request_layout->addWidget(copy_button, 0, Qt::AlignRight);
    root->addWidget(request_group);

    auto* import_group = new QGroupBox(ui_tr("导入授权"), this);
    auto* import_layout = new QVBoxLayout(import_group);
    license_input_ = new QLineEdit(import_group);
    license_input_->setPlaceholderText(ui_tr("粘贴管理员提供的授权码"));
    auto* import_button = new QPushButton(ui_tr("导入授权"), import_group);
    message_label_ = new QLabel(import_group);
    message_label_->setWordWrap(true);
    import_layout->addWidget(license_input_);
    import_layout->addWidget(import_button, 0, Qt::AlignRight);
    import_layout->addWidget(message_label_);
    root->addWidget(import_group);

    auto* buttons = new QHBoxLayout();
    auto* close_button = new QPushButton(ui_tr("关闭"), this);
    buttons->addStretch(1);
    buttons->addWidget(close_button);
    root->addLayout(buttons);

    connect(copy_button, &QPushButton::clicked, this, &UsagePermissionDialog::copy_request_code);
    connect(import_button, &QPushButton::clicked, this, &UsagePermissionDialog::import_license);
    connect(close_button, &QPushButton::clicked, this, &QDialog::accept);

    refresh_state();
}

void UsagePermissionDialog::refresh_state()
{
    if (service_ == nullptr) {
        return;
    }

    const auto identity = service_->identity();
    mac_label_->setText(QString::fromStdString(identity.mac_address));
    host_label_->setText(QString::fromStdString(identity.host_name));
    request_code_edit_->setPlainText(QString::fromStdString(service_->request_code()));
    message_label_->clear();

    const auto evaluation = service_->evaluate();
    switch (evaluation.status) {
    case datalab::domain::license::LicenseGateStatus::Licensed:
        status_label_->setText(ui_tr("当前状态：已授权（永久）"));
        break;
    case datalab::domain::license::LicenseGateStatus::Trial:
        status_label_->setText(
            ui_tr("当前状态：试用中（剩余 %1 天）").arg(evaluation.trial_days_left));
        break;
    case datalab::domain::license::LicenseGateStatus::Expired:
        status_label_->setText(ui_tr("当前状态：试用已过期，请导入授权码"));
        break;
    }
}

void UsagePermissionDialog::copy_request_code()
{
    if (service_ == nullptr) {
        return;
    }
    QApplication::clipboard()->setText(QString::fromStdString(service_->request_code()));
    message_label_->setText(ui_tr("申请码已复制到剪贴板。"));
}

void UsagePermissionDialog::import_license()
{
    if (service_ == nullptr) {
        return;
    }
    const std::string token = license_input_->text().trimmed().toStdString();
    if (token.empty()) {
        message_label_->setText(ui_tr("请先输入授权码。"));
        return;
    }

    const auto result = service_->import_license(token);
    if (!result.ok) {
        message_label_->setText(QString::fromStdString(result.error_message));
        return;
    }

    refresh_state();
    message_label_->setText(ui_tr("授权导入成功。"));
    emit license_imported();
    QMessageBox::information(this, ui_tr("使用权限"), ui_tr("授权导入成功，感谢使用 DataLab。"));
}

}  // namespace datalab::ui

#include "usage_permission_dialog.moc"
