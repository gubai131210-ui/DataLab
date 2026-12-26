#pragma once

#include "domain/quality_types.h"

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace datalab::application {

struct MesTableImportRequest {
    std::vector<std::string> headers;
    std::vector<std::vector<std::string>> rows;
    std::string api_name;
    // When true, test-value imports (including BatchCrossStationQuery) retain
    // SN, task identifiers, route times and values, with an auto 序号 column.
    bool slim_test_value_import = true;
};

struct MesTableImportResult {
    std::optional<domain::DataTable> table;
    std::string error_message;
};

MesTableImportResult materialize_mes_batch_table(const MesTableImportRequest& request);

// Append only the requested columns to a final worksheet row. Return false
// for indices without a completed MES result, such as a stopped query.
using MesRowReader = std::function<bool(std::size_t, const std::vector<std::size_t>&,
                                        std::vector<std::string>&)>;

MesTableImportResult read_mes_batch_table(const std::vector<std::string>& headers,
                                          const std::string& api_name, std::size_t row_count,
                                          const MesRowReader& read_row, bool slim = true,
                                          const std::atomic_bool* cancelled = nullptr);

}  // namespace datalab::application
