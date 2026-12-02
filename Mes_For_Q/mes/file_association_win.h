#pragma once

#include <QString>

bool register_mesxq_file_association(QString* error = nullptr);
QString parse_open_profile_argument(const QStringList& arguments);
