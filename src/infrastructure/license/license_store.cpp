#include "infrastructure/license/license_store.h"

#include "infrastructure/license/machine_identity.h"

#include <QDateTime>
#include <QSettings>

namespace datalab::infrastructure::license {
namespace {

constexpr char kFirstLaunchKey[] = "license/first_launch_utc";
constexpr char kLicenseBlobKey[] = "license/license_blob";

}  // namespace

QSettings QtLicenseStore::settings()
{
    return QSettings(QStringLiteral("DataLab"), QStringLiteral("DataLab"));
}

std::optional<std::chrono::system_clock::time_point> QtLicenseStore::parse_iso8601(
    const QString& value)
{
    if (value.isEmpty()) {
        return std::nullopt;
    }
    const QDateTime parsed = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!parsed.isValid()) {
        return std::nullopt;
    }
    return std::chrono::system_clock::time_point{
        std::chrono::milliseconds(parsed.toMSecsSinceEpoch())};
}

QString QtLicenseStore::format_iso8601(const std::chrono::system_clock::time_point& value)
{
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(value.time_since_epoch());
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(ms.count(), Qt::UTC);
    return dt.toString(Qt::ISODateWithMs);
}

datalab::domain::license::LicenseStoreSnapshot QtLicenseStore::read()
{
    QSettings settings = QtLicenseStore::settings();
    datalab::domain::license::LicenseStoreSnapshot snapshot;
    snapshot.first_launch_utc = parse_iso8601(settings.value(kFirstLaunchKey).toString());
    snapshot.license_blob = settings.value(kLicenseBlobKey).toString().toStdString();
    return snapshot;
}

bool QtLicenseStore::write(const datalab::domain::license::LicenseStoreSnapshot& snapshot)
{
    QSettings settings = QtLicenseStore::settings();
    if (snapshot.first_launch_utc.has_value()) {
        settings.setValue(kFirstLaunchKey, format_iso8601(*snapshot.first_launch_utc));
    }
    settings.setValue(kLicenseBlobKey, QString::fromStdString(snapshot.license_blob));
    settings.sync();
    return settings.status() == QSettings::NoError;
}

std::chrono::system_clock::time_point current_utc_time()
{
    return std::chrono::system_clock::time_point{
        std::chrono::milliseconds(QDateTime::currentDateTimeUtc().toMSecsSinceEpoch())};
}

}  // namespace datalab::infrastructure::license
