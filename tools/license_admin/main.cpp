#include "license_admin_window.h"
#include "license_admin_store.h"

#include <algorithm>
#include <cstdint>
#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QMessageBox>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("DataLabLicenseAdmin"));

    LicenseAdminStore store;
    QString db_error;
    if (!store.open(&db_error)) {
        QMessageBox::warning(
            nullptr,
            QStringLiteral("DataLab 授权管理"),
            QStringLiteral("无法打开授权记录数据库：%1\n记录功能将不可用。").arg(db_error));
    }

    const QString key_path =
        QCoreApplication::applicationDirPath() + QStringLiteral("/license_private.key");
    QFile file(key_path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(
            nullptr,
            QStringLiteral("DataLab 授权管理"),
            QStringLiteral("未找到私钥 license_private.key。\n"
                             "请先运行 tools/generate_license_keys.ps1 生成密钥。"));
        return 1;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.size() != static_cast<int>(datalab::domain::license::kEd25519PrivateKeySize)) {
        QMessageBox::critical(
            nullptr,
            QStringLiteral("DataLab 授权管理"),
            QStringLiteral("私钥文件长度无效。"));
        return 1;
    }

    std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize];
    std::copy(bytes.begin(), bytes.end(), private_key);

    LicenseAdminWindow window(private_key, &store);
    window.show();
    return QApplication::exec();
}
