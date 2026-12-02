#pragma once

#include "cross_station_types.h"

#include <QString>
#include <QVector>

struct CrossStationProfile {
    QVector<CrossStationTask> tasks;
};

QString cross_station_profile_extension();
QString cross_station_profile_filter();
QString cross_station_default_profiles_dir();
QString ensure_cross_station_profiles_dir(QString* error = nullptr);

bool load_cross_station_profile(const QString& path, CrossStationProfile* out, QString* error);
bool save_cross_station_profile(const QString& path, const CrossStationProfile& profile,
                                QString* error);
