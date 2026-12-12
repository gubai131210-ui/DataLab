#pragma once

#include <functional>

#include <QJsonObject>

namespace datalab::acceptance {

// A complete isolated CSV -> analysis -> project -> reload -> PDF round trip.
using RecordEvent = std::function<void(QJsonObject)>;
void exercise_project(int rows, const RecordEvent& record);

}  // namespace datalab::acceptance
