#pragma once

#include <QString>

// The association points .mesxq at the running executable with --open-profile, which only
// the standalone Mes_For_Q app understands. It stays off until the host opts in, so a host
// such as DataLab that embeds the MES pages does not take over the file type.
void set_mesxq_file_association_enabled(bool enabled);
bool register_mesxq_file_association(QString* error = nullptr);
QString parse_open_profile_argument(const QStringList& arguments);
