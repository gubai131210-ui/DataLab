#include "application/column_assembly.h"

#include <map>
#include <utility>

namespace datalab::application {

RowAlignedSubgroups build_row_aligned_subgroups(
    const domain::ExtractedNumericColumn& extracted,
    std::size_t subgroup_size)
{
    RowAlignedSubgroups result;
    result.nominal_size = subgroup_size;
    if (subgroup_size == 0) {
        return result;
    }
    std::size_t current_position = 0;
    for (std::size_t index = 0; index < extracted.values.size(); ++index) {
        const std::size_t row = extracted.source_rows[index];
        const std::size_t position = row / subgroup_size;
        if (result.values.empty() || position != current_position) {
            current_position = position;
            result.values.emplace_back();
            result.source_rows.emplace_back();
            result.labels.push_back(std::to_string(position + 1));
        }
        result.values.back().push_back(extracted.values[index]);
        result.source_rows.back().push_back(row);
    }
    for (const auto& subgroup : result.values) {
        if (subgroup.size() < subgroup_size) {
            ++result.incomplete_count;
        }
    }
    return result;
}

namespace {

std::string incomplete_subgroup_error(
    const RowAlignedSubgroups& subgroups, std::size_t index)
{
    const std::size_t size = subgroups.nominal_size;
    const std::size_t first_row = (subgroups.source_rows[index].front() / size) * size;
    return "子组 " + subgroups.labels[index] + "（原始行 " + std::to_string(first_row + 1)
        + "–" + std::to_string(first_row + size) + "）只有 "
        + std::to_string(subgroups.values[index].size()) + " 个有效观测，少于子组大小 "
        + std::to_string(size)
        + "：该子组内有缺失、非数值或被排除的单元格。子组按原始行位置划分，"
          "不会用后面的行补位；请补齐数据，或把该子组的行全部排除。";
}

std::optional<SubgroupInput> build_subgroups_impl(
    const domain::DataTable& table,
    const domain::ExtractedNumericColumn& extracted,
    const domain::AnalysisConfiguration& configuration,
    bool require_equal_sizes,
    std::string& error)
{
    SubgroupInput result;
    if (configuration.selection.subgroup_column.has_value()) {
        const std::vector<std::string> labels = domain::extract_text_column(
            table, *configuration.selection.subgroup_column);
        std::map<std::string, std::size_t> indices;
        for (std::size_t index = 0; index < extracted.values.size(); ++index) {
            const std::size_t row = extracted.source_rows[index];
            const std::string label = row < labels.size() ? labels[row] : std::string();
            if (domain::is_missing_cell(label)) {
                error = "子组标识列包含缺失标签，无法严格构造子组（原始行 "
                    + std::to_string(row + 1) + "）。";
                return std::nullopt;
            }
            auto [iterator, inserted] = indices.emplace(label, result.values.size());
            if (inserted) {
                result.values.emplace_back();
                result.source_rows.emplace_back();
                result.labels.push_back(label);
            }
            result.values[iterator->second].push_back(extracted.values[index]);
            result.source_rows[iterator->second].push_back(row);
        }
    } else {
        const int configured_size = configuration.control.subgroup_size.value_or(5);
        if (configured_size < 2) {
            error = "子组大小必须至少为 2。";
            return std::nullopt;
        }
        RowAlignedSubgroups aligned = build_row_aligned_subgroups(
            extracted, static_cast<std::size_t>(configured_size));
        for (std::size_t index = 0; require_equal_sizes && index < aligned.values.size(); ++index) {
            if (aligned.values[index].size() != aligned.nominal_size) {
                error = incomplete_subgroup_error(aligned, index);
                return std::nullopt;
            }
        }
        result.incomplete_count = aligned.incomplete_count;
        result.values = std::move(aligned.values);
        result.source_rows = std::move(aligned.source_rows);
        result.labels = std::move(aligned.labels);
    }
    if (result.values.empty()) {
        error = "无法构造有效子组。";
        return std::nullopt;
    }
    if (!require_equal_sizes) {
        return result;
    }
    const std::size_t expected_size = result.values.front().size();
    for (const auto& subgroup : result.values) {
        if (subgroup.size() != expected_size || subgroup.size() < 2) {
            error = "各子组必须具有相同且至少为 2 的观测数。";
            return std::nullopt;
        }
    }
    return result;
}

}  // namespace

std::optional<SubgroupInput> build_strict_subgroups(
    const domain::DataTable& table,
    const domain::ExtractedNumericColumn& extracted,
    const domain::AnalysisConfiguration& configuration,
    std::string& error)
{
    return build_subgroups_impl(table, extracted, configuration, true, error);
}

std::optional<SubgroupInput> build_unequal_subgroups(
    const domain::DataTable& table,
    const domain::ExtractedNumericColumn& extracted,
    const domain::AnalysisConfiguration& configuration,
    std::string& error)
{
    return build_subgroups_impl(table, extracted, configuration, false, error);
}

std::size_t first_variable(const domain::AnalysisConfiguration& configuration)
{
    if (!configuration.variable_columns.empty()) {
        return configuration.variable_columns.front();
    }
    return configuration.selection.measurement_column;
}

std::vector<std::vector<double>> align_complete_rows(
    const std::vector<domain::ExtractedNumericColumn>& columns)
{
    return align_complete_rows_with_source(columns).values;
}

AlignedNumericRows align_complete_rows_with_source(
    const std::vector<domain::ExtractedNumericColumn>& columns)
{
    AlignedNumericRows aligned;
    if (columns.empty()) {
        return aligned;
    }
    std::map<std::size_t, double> driver;
    for (std::size_t index = 0; index < columns[0].values.size(); ++index) {
        driver[columns[0].source_rows[index]] = columns[0].values[index];
    }
    std::vector<std::map<std::size_t, double>> others;
    others.reserve(columns.size() - 1);
    for (std::size_t column = 1; column < columns.size(); ++column) {
        std::map<std::size_t, double> by_row;
        for (std::size_t index = 0; index < columns[column].values.size(); ++index) {
            by_row[columns[column].source_rows[index]] = columns[column].values[index];
        }
        others.push_back(std::move(by_row));
    }
    for (const auto& [row, driver_value] : driver) {
        std::vector<double> row_values;
        row_values.reserve(columns.size());
        row_values.push_back(driver_value);
        bool complete = true;
        for (const auto& column : others) {
            const auto match = column.find(row);
            if (match == column.end()) {
                complete = false;
                break;
            }
            row_values.push_back(match->second);
        }
        if (complete) {
            aligned.source_rows.push_back(row);
            aligned.values.push_back(std::move(row_values));
        }
    }
    return aligned;
}

}  // namespace datalab::application
