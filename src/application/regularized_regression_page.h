#pragma once

#include "domain/quality_types.h"

namespace datalab::application {

domain::OutputPage make_regularized_regression_page(
    const domain::DataTable& table, const domain::AnalysisConfiguration& configuration);

}  // namespace datalab::application
