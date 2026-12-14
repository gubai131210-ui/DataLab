#pragma once

#include <QJsonObject>
#include <QString>

#include <optional>

#include "domain/regularized_model.h"

namespace datalab::infrastructure {

QJsonObject regularized_model_json(const domain::FittedRegularizedModel& model);
std::optional<domain::FittedRegularizedModel> parse_regularized_model(const QJsonObject& object);
bool save_regularized_model(const QString& path, const domain::FittedRegularizedModel& model,
                            QString& error);
std::optional<domain::FittedRegularizedModel> load_regularized_model(const QString& path,
                                                                    QString& error);

bool save_prediction_csv(const QString& path, const std::vector<domain::PredictionRow>& rows,
                         QString& error);

}  // namespace datalab::infrastructure
