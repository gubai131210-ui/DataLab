#include "file_association_win.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace {

constexpr auto kProgId = "MesForQ.CrossStationProfile";
constexpr auto kExtension = ".mesxq";

QString native_path(const QString& path) {
    return QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
}

QString exe_path() {
    return native_path(QCoreApplication::applicationFilePath());
}

QString icon_path() {
    return exe_path() + QStringLiteral(",0");
}

QString icon_path_fallback() {
    const QString ico = native_path(QCoreApplication::applicationDirPath()
                                    + QStringLiteral("/Q_MES.ico"));
    if (QFileInfo::exists(ico)) {
        return ico;
    }
    return icon_path();
}

bool association_enabled = false;

}  // namespace

void set_mesxq_file_association_enabled(bool enabled) {
    association_enabled = enabled;
}

bool register_mesxq_file_association(QString* error) {
#ifdef Q_OS_WIN
    if (!association_enabled) {
        Q_UNUSED(error);
        return true;
    }
    const QString open_command = QStringLiteral("\"%1\" --open-profile \"%%1\"")
                                     .arg(exe_path());

    QSettings ext_settings(
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\") + kExtension,
        QSettings::NativeFormat);
    ext_settings.setValue(QStringLiteral("."),
                        QStringLiteral("MesForQ Cross Station Profile"));
    ext_settings.setValue(QStringLiteral("Default"),
                          QString::fromLatin1(kProgId));

    QSettings prog_settings(
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\") + QString::fromLatin1(kProgId),
        QSettings::NativeFormat);
    prog_settings.setValue(QStringLiteral("."),
                           QStringLiteral("MesForQ Cross Station Profile"));
    prog_settings.setValue(QStringLiteral("DefaultIcon"), icon_path_fallback());
    prog_settings.setValue(QStringLiteral("shell/open/command/."), open_command);
    return true;
#else
    Q_UNUSED(error);
    return false;
#endif
}

QString parse_open_profile_argument(const QStringList& arguments) {
    for (int index = 0; index < arguments.size(); ++index) {
        if (arguments.at(index) == QStringLiteral("--open-profile")
            && index + 1 < arguments.size()) {
            return arguments.at(index + 1);
        }
    }
    return {};
}
