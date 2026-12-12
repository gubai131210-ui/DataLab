#pragma once

#include <QJsonObject>
#include <QString>

namespace datalab::acceptance {

// Loads a complete-case CSV and an independently supplied reference manifest.
// Rejects incomplete evidence. A valid comparison can still have passed == false.
QJsonObject compare_reference(const QString& csv_path, const QString& reference_path);

}  // namespace datalab::acceptance
