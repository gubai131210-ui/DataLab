#include "application/monitoring_analysis.h"

#include "application/monitoring_pages.h"
#include "domain/column_extract.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace datalab::application {
namespace {

using namespace domain;
using namespace domain::statistics;

std::vector<bool> selection(const AnalysisConfiguration& c, std::size_t count)
{
    std::vector<bool> included(count, c.included_rows.empty());
    for (auto row : c.included_rows) if (row < count) included[row] = true;
    for (auto row : c.excluded_rows) if (row < count) included[row] = false;
    return included;
}

std::optional<double> number(const DataTable& table, std::size_t row, std::size_t col)
{
    if (col >= table.rows[row].size()) return {};
    if (row < table.cell_states.size() && col < table.cell_states[row].size()
        && table.cell_states[row][col] != CellState::valid) return {};
    double result = 0;
    if (!parse_finite_number(table.rows[row][col], result)) return {};
    return result;
}

std::string variable_names(const DataTable& table, const AnalysisConfiguration& c,
                           std::vector<std::string>& names)
{
    if (c.variable_columns.size() < 2 || c.variable_columns.size() > max_baseline_variables)
        return "baseline_dimensions";
    std::set<std::size_t> seen;
    for (auto col : c.variable_columns) {
        if (col >= table.columns.size() || !seen.insert(col).second) return "reference_columns";
        const auto& name = table.columns[col];
        if (name.empty() || std::count(table.columns.begin(), table.columns.end(), name) != 1)
            return "reference_columns";
        names.push_back(name);
    }
    return {};
}

struct Batch {
    ObservationMatrix data;
    std::vector<std::size_t> rows;
};

Batch complete_rows(const DataTable& table, const AnalysisConfiguration& c,
                    std::size_t begin, std::size_t end)
{
    const auto include = selection(c, end);
    Batch result;
    result.data.reserve(end - begin);
    result.rows.reserve(end - begin);
    std::vector<double> values;
    values.reserve(c.variable_columns.size());
    for (auto i = begin; i < end; ++i) {
        if (!include[i]) continue;
        values.clear();
        for (auto col : c.variable_columns) {
            const auto x = number(table, i, col);
            if (!x) break;
            values.push_back(*x);
        }
        if (values.size() != c.variable_columns.size()) continue;
        result.data.push_back(values);
        result.rows.push_back(i);
    }
    return result;
}

T2Reference rejected(const std::string& code)
{
    T2Reference r;
    r.error = code;
    return r;
}

T2Reference resolve_reference(const DataTable& table, const AnalysisConfiguration& c)
{
    const auto& config = c.historical_t2;
    if (config.model_json.empty()) return build_t2_reference(table, c);
    if (config.history_end != 0) return rejected("reference_conflict");
    auto reference = decode_t2_reference(config.model_json);
    if (!reference.error.empty()) return reference;
    std::vector<std::string> names;
    const auto error = variable_names(table, c, names);
    if (!error.empty()) return rejected(error);
    if (reference.columns != names) return rejected("reference_order");
    return reference;
}

}  // namespace

T2Reference build_t2_reference(const DataTable& table, const AnalysisConfiguration& c)
{
    T2Reference reference;
    const auto error = variable_names(table, c, reference.columns);
    if (!error.empty()) return rejected(error);
    const auto end = c.historical_t2.history_end;
    if (!c.historical_t2.model_json.empty()) return rejected("reference_conflict");
    if (end == 0 || end > table.rows.size()) return rejected("reference_range");
    if (end > max_baseline_rows || end > 4'000'000 / reference.columns.size())
        return rejected("reference_size");

    const auto history = complete_rows(table, c, 0, end);
    auto fit = fit_t2_baseline(history.data);
    if (!fit.error.empty()) return rejected(fit.error);
    reference.model = std::move(fit.model);
    reference.label = c.historical_t2.label;
    reference.skipped = end - history.data.size();
    const auto invalid = reference_validation_error(reference);
    if (!invalid.empty()) return rejected(invalid);
    // Both workflows use exactly the same saved representation and identifier.
    return decode_t2_reference(encode_t2_reference(reference));
}

OutputPage historical_t2_page(const DataTable& table, const AnalysisConfiguration& c)
{
    const auto begin = c.historical_t2.history_end;
    if (begin >= table.rows.size()) return monitoring::failed(c, true, "reference_split");
    if (table.rows.size() - begin > 100'000) return monitoring::failed(c, true, "monitor_size");
    const auto reference = resolve_reference(table, c);
    if (!reference.error.empty()) return monitoring::failed(c, true, reference.error);

    auto batch = complete_rows(table, c, begin, table.rows.size());
    auto result = monitor_t2(reference.model, batch.data, c.historical_t2.alpha);
    if (!result.error.empty()) return monitoring::failed(c, true, result.error);
    const auto skipped = table.rows.size() - begin - batch.data.size();
    return monitoring::scored(c, reference, batch.data, std::move(result), std::move(batch.rows), skipped);
}

OutputPage mean_shift_page(const DataTable& table, const AnalysisConfiguration& c)
{
    const auto value = c.selection.measurement_column;
    const auto label = c.selection.time_column;
    if (value >= table.columns.size() || (label && (*label >= table.columns.size() || *label == value)))
        return monitoring::failed(c, false, "shift_column");
    if (std::any_of(c.included_rows.begin(), c.included_rows.end(),
                    [&](std::size_t row) { return row >= table.rows.size(); }))
        return monitoring::failed(c, false, "shift_interval");
    const auto included = selection(c, table.rows.size());
    const auto first = std::find(included.begin(), included.end(), true);
    if (first == included.end()) return monitoring::failed(c, false, "shift_length");
    const auto last = std::find(included.rbegin(), included.rend(), true).base();
    const auto count = static_cast<std::size_t>(last - first);
    if (count > max_shift_observations) return monitoring::failed(c, false, "shift_size");
    const auto start = static_cast<std::size_t>(first - included.begin());
    std::vector<double> values;
    values.reserve(count);
    for (auto row = start; row < start + count; ++row) {
        if (!included[row]) return monitoring::failed(c, false, "shift_gap", row + 1);
        const auto x = number(table, row, value);
        if (!x) return monitoring::failed(c, false, "shift_missing", row + 1);
        values.push_back(*x);
    }
    const auto result = detect_mean_shifts(values, {c.mean_shift.minimum_length, c.mean_shift.penalty});
    if (!result.error.empty()) return monitoring::failed(c, false, result.error);
    return monitoring::segmented(c, table, result, std::move(values), start);
}

}  // namespace datalab::application
