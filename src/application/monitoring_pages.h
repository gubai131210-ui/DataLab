#pragma once

#include "application/monitoring_analysis.h"
#include "domain/statistics/mean_shift.h"

namespace datalab::application::monitoring {

domain::OutputPage failed(const domain::AnalysisConfiguration& settings, bool historical,
                          const std::string& code, std::size_t row = 0);
domain::OutputPage scored(const domain::AnalysisConfiguration& settings, const T2Reference& reference,
                          const domain::statistics::ObservationMatrix& current,
                          domain::statistics::HistoricalT2Result result,
                          std::vector<std::size_t> rows, std::size_t skipped);
domain::OutputPage segmented(const domain::AnalysisConfiguration& settings,
                             const domain::DataTable& table, const domain::statistics::MeanShiftResult& result,
                             std::vector<double> values, std::size_t first);

}  // namespace datalab::application::monitoring
