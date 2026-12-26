#include "application/mes/mes_table_adapter.h"

#include "domain/column_extract.h"

#include <cctype>
#include <unordered_map>

namespace datalab::application {
namespace {

constexpr char kSeqColumn[] = "序号";
constexpr char kInputSnColumn[] = "输入SN";
constexpr char kRouteTimeColumn[] = "过站时间";
constexpr char kTestItemSpecColumn[] = "TestItem/TestSpec";
constexpr char kTestValueColumn[] = "测试参数值";
constexpr char kUpperLimitColumn[] = "上限";
constexpr char kLowerLimitColumn[] = "下限";
constexpr char kQueryStatusColumn[] = "查询状态";
constexpr char kErrorInfoColumn[] = "错误信息";
constexpr char kWideUpperSuffix[] = "_上限";
constexpr char kWideLowerSuffix[] = "_下限";
constexpr char kWideStatusSuffix[] = "_状态";

bool is_test_value_api(const std::string& api_name)
{
    return api_name == "TestValueQuery" || api_name == "TimeRangeTestValueQuery"
        || api_name == "BatchCrossStationQuery";
}

bool ends_with(const std::string& text, const std::string& suffix)
{
    return text.size() >= suffix.size()
        && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool is_wide_table_header(const std::vector<std::string>& headers)
{
    for (const std::string& header : headers) {
        if (ends_with(header, kWideUpperSuffix)
            || ends_with(header, kWideLowerSuffix)
            || ends_with(header, kWideStatusSuffix)) {
            return true;
        }
    }
    return false;
}

bool should_keep_long_column(const std::string& header, const std::string& api_name)
{
    if (header == kInputSnColumn
        || header == kTestItemSpecColumn
        || header == kTestValueColumn) {
        return true;
    }
    if (api_name == "BatchCrossStationQuery"
        && (header == "LineName" || header == "WipGroup"
            || header == "TestItem" || header == "TestSpec")) {
        return true;
    }
    if (header == kRouteTimeColumn && is_test_value_api(api_name)) {
        return true;
    }
    return false;
}

using Indices = std::vector<std::size_t>;
using Cells = std::vector<std::string>;

// Select by position after verifying the complete group. A measurement can
// itself be named "温度_状态" and must not be mistaken for a status column.
bool select_wide_columns(const Cells& headers, bool cross, Indices& keep)
{
    const std::size_t stride = cross ? 5 : 4;
    const std::size_t start = !cross && headers.size() % stride == 2 ? 2 : 1;
    if (headers.front() != kInputSnColumn || (start == 2 && headers[1] != kRouteTimeColumn)
        || headers.size() < start + stride || (headers.size() - start) % stride != 0) {
        return false;
    }
    keep.push_back(0);
    if (start == 2) {
        keep.push_back(1);
    }
    for (std::size_t index = start; index < headers.size(); index += stride) {
        const auto value = index + (cross ? 1 : 0);
        const auto& name = headers[value];
        if (headers[value + 1] != name + kWideUpperSuffix
            || headers[value + 2] != name + kWideLowerSuffix
            || headers[value + 3] != name + kWideStatusSuffix
            || (cross && headers[index] != name + "_过站时间")) {
            return false;
        }
        if (cross) {
            keep.push_back(index);
        }
        keep.push_back(value);
    }
    return true;
}

Indices select_columns(const Cells& headers, const std::string& api_name, bool slim)
{
    Indices keep;
    if (slim && is_wide_table_header(headers)) {
        if (!select_wide_columns(headers, api_name == "BatchCrossStationQuery", keep)) {
            return {};
        }
        return keep;
    }
    for (std::size_t index = 0; index < headers.size(); ++index) {
        if (!slim || should_keep_long_column(headers[index], api_name)) {
            keep.push_back(index);
        }
    }
    return keep;
}

bool consume_text_budget(const Cells& cells, std::size_t& remaining)
{
    for (const auto& text : cells) {
        if (text.size() > remaining)
            return false;
        remaining -= text.size();
    }
    return true;
}

std::string column_key(std::string name)
{
    const auto first = name.find_first_not_of(" \t\n\r\f\v");
    if (first == std::string::npos)
        return {};
    name.erase(name.find_last_not_of(" \t\n\r\f\v") + 1);
    name.erase(0, first);
    for (char& ch : name)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return name;
}

void disambiguate_columns(Cells& columns)
{
    // Reserve original names first. A collision with 序号 must not steal a later 序号_2.
    std::unordered_map<std::string, std::size_t> next;
    for (const auto& name : columns)
        next.emplace(column_key(name), 1);
    for (auto& name : columns) {
        const auto key = column_key(name);
        auto& suffix = next.at(key);
        if (suffix == 1 && !key.empty()) {
            ++suffix;
            continue;
        }
        std::string candidate;
        do {
            candidate = (key.empty() ? "列" : name) + "_" + std::to_string(suffix++);
        } while (next.count(column_key(candidate)));
        next.emplace(column_key(candidate), 2);
        name = std::move(candidate);
    }
}

std::string append_selected_rows(domain::DataTable& table, const Indices& keep, bool slim,
                                 std::size_t row_count, const MesRowReader& read_row,
                                 const std::atomic_bool* cancelled)
{
    // Repeated QString labels become independent UTF-8 strings in a worksheet and its snapshots.
    std::size_t remaining = 128 * 1024 * 1024;
    constexpr auto too_large = "所选 MES 列展开后的文本超过 128 MiB，请减少测试项或分批导入。";
    if (!consume_text_budget(table.columns, remaining))
        return too_large;
    table.rows.reserve(row_count);
    for (std::size_t index = 0; index < row_count; ++index) {
        if (cancelled && cancelled->load())
            return "已取消导入。";
        Cells row;
        row.reserve(table.columns.size());
        if (slim) {
            row.push_back(std::to_string(table.rows.size() + 1));
        }
        if (!read_row(index, keep, row)) {
            continue;
        }
        if (row.size() != table.columns.size()) {
            return "MES 数据行与选定的列数不一致。";
        }
        if (!consume_text_budget(row, remaining))
            return too_large;
        table.rows.push_back(std::move(row));
    }
    return {};
}

void describe_source(domain::DataTable& table, const std::string& api_name, bool slim)
{
    table.name = api_name.empty() ? std::string("MES_Batch") : "MES_" + api_name;
    table.source_path = "mes_batch";
    table.import_metadata.provider_id = "mes_batch";
    table.import_metadata.source_object = api_name;
    table.import_metadata.object_kind = "batch_query";
    table.import_metadata.imported_at = "mes_batch_import";
    table.import_metadata.filter_summary = slim ? api_name + "; slim_test_value_v1" : api_name;
}

}  // namespace

MesTableImportResult read_mes_batch_table(const Cells& headers, const std::string& api_name,
                                          std::size_t row_count, const MesRowReader& read_row, bool slim,
                                          const std::atomic_bool* cancelled)
{
    if (headers.empty()) {
        return {std::nullopt, "MES 批量结果没有列标题。"};
    }
    if (!row_count || !read_row) {
        return {std::nullopt, "MES 批量结果没有数据行。"};
    }
    slim = slim && is_test_value_api(api_name);
    const auto keep = select_columns(headers, api_name, slim);
    if (keep.empty()) {
        return {std::nullopt, "MES 表头与测试值列的顺序不符，已停止导入以免选错列。"};
    }
    // A single large link result may widen every row. Guard the rectangular
    // destination, not just the number of compact input rows.
    constexpr std::size_t max_cells = 17000000;
    if (keep.size() + (slim ? 1 : 0) > 4000) {
        return {std::nullopt, "工作表最多支持 4000 列，请减少测试项或改用长表导入。"};
    }
    if (row_count > 1000000 || row_count > max_cells / (keep.size() + (slim ? 1 : 0))) {
        return {std::nullopt, "MES 工作表超过 100 万行或 1700 万个单元格，请分批导入。"};
    }

    domain::DataTable table;
    describe_source(table, api_name, slim);
    if (slim) {
        table.columns.push_back(kSeqColumn);
    }
    for (const auto index : keep) {
        table.columns.push_back(headers[index]);
    }
    disambiguate_columns(table.columns);
    if (cancelled && cancelled->load())
        return {std::nullopt, "已取消导入。"};
    const auto row_error = append_selected_rows(table, keep, slim, row_count, read_row, cancelled);
    if (cancelled && cancelled->load())
        return {std::nullopt, "已取消导入。"};
    if (!row_error.empty())
        return {std::nullopt, row_error};
    if (table.rows.empty()) {
        return {std::nullopt, "没有已完成的 MES 数据行。"};
    }
    populate_data_table_contract(table);
    if (cancelled && cancelled->load())
        return {std::nullopt, "已取消导入。"};
    if (const auto error = validate_data_table_contract(table); !error.empty()) {
        return {std::nullopt, error};
    }
    return {std::move(table), {}};
}

MesTableImportResult materialize_mes_batch_table(const MesTableImportRequest& request)
{
    return read_mes_batch_table(
        request.headers, request.api_name, request.rows.size(),
        [&request](std::size_t index, const Indices& keep, Cells& result) {
            const auto& row = request.rows[index];
            for (const auto column : keep) {
                if (column < row.size()) {
                    result.push_back(row[column]);
                } else {
                    result.emplace_back();
                }
            }
            return true;
        },
        request.slim_test_value_import);
}

}  // namespace datalab::application
