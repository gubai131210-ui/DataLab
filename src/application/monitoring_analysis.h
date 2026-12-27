#pragma once

#include "application/t2_reference.h"
#include "domain/quality_types.h"

namespace datalab::application {

// Building a file can use all rows. Monitoring a prefix must leave new observations.
T2Reference build_t2_reference(const domain::DataTable& table,
                               const domain::AnalysisConfiguration& configuration);
domain::OutputPage historical_t2_page(const domain::DataTable& table,
                                      const domain::AnalysisConfiguration& configuration);
domain::OutputPage mean_shift_page(const domain::DataTable& table,
                                   const domain::AnalysisConfiguration& configuration);

}  // namespace datalab::application
