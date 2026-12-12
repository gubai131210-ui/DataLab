#pragma once

#include "domain/license/license_types.h"

#include <QSettings>
#include <QString>

#include <chrono>
#include <optional>

namespace datalab::infrastructure::license {

class QtLicenseStore {
public:
    static datalab::domain::license::LicenseStoreSnapshot read();
    static bool write(const datalab::domain::license::LicenseStoreSnapshot& snapshot);

private:
    static QSettings settings();
    static std::optional<std::chrono::system_clock::time_point> parse_iso8601(const QString& value);
    static QString format_iso8601(const std::chrono::system_clock::time_point& value);
};

std::chrono::system_clock::time_point current_utc_time();

}  // namespace datalab::infrastructure::license
