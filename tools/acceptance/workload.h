#pragma once

#include <functional>

#include <QJsonObject>

namespace datalab::domain {
struct DataTable;
struct OutputPage;
}  // namespace datalab::domain

namespace datalab::acceptance {

// A complete isolated CSV -> analysis -> project -> reload -> PDF round trip.
using RecordEvent = std::function<void(QJsonObject)>;
using InspectProject = std::function<void(const domain::DataTable&, const domain::OutputPage&)>;
void exercise_project(int rows, const RecordEvent& record, const InspectProject& inspect = {});

}  // namespace datalab::acceptance
