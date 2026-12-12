#pragma once

#include "domain/quality_types.h"

namespace datalab::application {

// Extract complete worksheet rows before encoding class and batch labels.
// Produce either the legacy LDA page or a held-out classification report.
domain::OutputPage make_classification_page(
    const domain::DataTable& table, const domain::AnalysisConfiguration& configuration);

}  // namespace datalab::application
