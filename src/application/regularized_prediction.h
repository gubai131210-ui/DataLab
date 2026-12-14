#pragma once

#include "domain/quality_types.h"

namespace datalab::application {

using PredictionColumns = std::vector<std::optional<std::size_t>>;

PredictionColumns match_prediction_columns(const domain::FittedRegularizedModel& model,
                                            const std::vector<std::string>& names);
std::string prediction_input_error(const domain::FittedRegularizedModel& model,
                                   const PredictionColumns& columns, std::size_t column_count);

using domain::PredictionRow;
using domain::PredictionStatus;

// Call prediction_input_error once before processing a batch. Input position
// stays separate from the stable worksheet label even for a skipped row.
PredictionRow predict_regularized_row(const domain::FittedRegularizedModel& model,
                                      const PredictionColumns& columns,
                                      const domain::DataTable& table,
                                      std::size_t row, bool excluded);

}  // namespace datalab::application
