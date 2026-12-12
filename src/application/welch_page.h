#pragma once

#include "domain/column_extract.h"

namespace datalab::application {

void append_welch_analysis(
    domain::OutputPage& page,
    const std::vector<std::vector<double>>& groups,
    const std::vector<std::string>& names,
    const domain::ExtractedNumericColumn& response,
    const std::vector<std::string>& row_labels,
    const std::string& factor_name);

}  // namespace datalab::application
