#include "application/regularized_prediction.h"

#include <cmath>
#include <limits>
#include <map>
#include <set>

#include "domain/column_extract.h"
#include "domain/statistics/centered_scale.h"

namespace datalab::application {

PredictionColumns match_prediction_columns(const domain::FittedRegularizedModel& model,
                                            const std::vector<std::string>& names)
{
    std::map<std::string, std::optional<std::size_t>> index;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto [entry, inserted] = index.emplace(names[i], i);
        if (!inserted) {
            entry->second.reset();
        }
    }
    std::map<std::string, std::size_t> counts;
    for (const auto& feature : model.features) {
        ++counts[feature.name];
    }
    PredictionColumns columns;
    columns.reserve(model.features.size());
    for (const auto& feature : model.features) {
        const auto& name = feature.name;
        const auto entry = index.find(name);
        const bool unique = name.find_first_not_of(" \t\r\n") != std::string::npos
            && counts[name] == 1 && entry != index.end();
        columns.push_back(unique ? entry->second : std::nullopt);
    }
    return columns;
}

std::string prediction_input_error(const domain::FittedRegularizedModel& model,
                                   const PredictionColumns& columns, std::size_t column_count)
{
    if (!model.valid() || columns.size() != model.features.size()) {
        return "模型或列映射不完整，请重新选择模型。";
    }
    std::set<std::size_t> used;
    for (std::size_t j = 0; j < columns.size(); ++j) {
        if (!columns[j] || *columns[j] >= column_count) {
            return "请为第 " + std::to_string(j + 1) + " 个变量选择工作表列。";
        }
        if (!used.insert(*columns[j]).second) {
            return "每个预测变量必须匹配不同的工作表列。";
        }
    }
    return {};
}

PredictionRow predict_regularized_row(const domain::FittedRegularizedModel& model,
                                      const PredictionColumns& columns,
                                      const domain::DataTable& table,
                                      std::size_t row, bool excluded)
{
    const domain::RowId label = row < table.row_ids.size() ? table.row_ids[row] : row + 1;
    if (excluded) {
        return {label, 0, PredictionStatus::excluded};
    }
    if (row >= table.rows.size() || columns.empty() || columns.size() != model.features.size()) {
        return {label, 0, PredictionStatus::invalid};
    }
    const auto& cells = table.rows[row];
    domain::statistics::detail::CompensatedSum total;
    total.add(model.response_center.mean);
    total.add(model.response_center.correction);
    for (std::size_t j = 0; j < columns.size(); ++j) {
        if (!columns[j] || *columns[j] >= cells.size()
            || domain::is_missing_cell(cells[*columns[j]])) {
            return {label, 0, PredictionStatus::missing};
        }
        double value;
        if (!domain::parse_finite_number(cells[*columns[j]], value)) {
            return {label, 0, PredictionStatus::invalid};
        }
        const auto& feature = model.features[j];
        const long double delta = (static_cast<long double>(value) - feature.center.mean)
            - feature.center.correction;
        total.add(delta * feature.slope);
    }
    const long double sum = total.value();
    if (!std::isfinite(sum) || std::abs(sum) > std::numeric_limits<double>::max()) {
        return {label, 0, PredictionStatus::overflow};
    }
    return {label, static_cast<double>(sum), PredictionStatus::predicted};
}

}  // namespace datalab::application
