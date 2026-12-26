#include "domain/column_extract.h"

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <charconv>
#include <string_view>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <sstream>
#include <regex>
#include <string>
#include <unordered_set>

namespace datalab::domain {
namespace {

std::string_view trimmed_view(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0)
        text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0)
        text.remove_suffix(1);
    return text;
}

// 把排除行列表展开成按行号索引的位图，逐行查询是 O(1)；
// 直接在列表里线性查找时，大表 + 大量排除行会退化成 O(行数 × 排除数)。
std::vector<bool> excluded_row_mask(
    const std::vector<std::size_t>& excluded_rows, std::size_t row_count)
{
    std::vector<bool> mask(row_count, false);
    for (const std::size_t row : excluded_rows) {
        if (row < row_count) {
            mask[row] = true;
        }
    }
    return mask;
}

// 一列中至少这么大比例的有效单元格能按某类型解析，才把整列判为该类型；
// 其余单元格在数值列中标为无效。低于该比例的混合列按类别列处理。
constexpr double kColumnTypeMajorityShare = 0.9;

// 时间戳文本必须以“四位年份 + 分隔符”开头；先做这个廉价检查，避免对每个单元格跑正则。
bool has_timestamp_prefix(std::string_view trimmed)
{
    constexpr std::size_t kShortestTimestamp = 8;  // 例如 2026-1-5
    if (trimmed.size() < kShortestTimestamp) {
        return false;
    }
    for (std::size_t index = 0; index < 4; ++index) {
        if (std::isdigit(static_cast<unsigned char>(trimmed[index])) == 0) {
            return false;
        }
    }
    return trimmed[4] == '-' || trimmed[4] == '/';
}

bool is_time_cell(const std::string& value)
{
    if (!has_timestamp_prefix(trimmed_view(value))) {
        return false;
    }
    double epoch_seconds = 0.0;
    std::string original_text;
    return parse_time_cell_to_epoch(value, epoch_seconds, original_text);
}

bool reaches_majority(std::size_t matching_count, std::size_t valid_count)
{
    return valid_count > 0
        && static_cast<double>(matching_count)
            >= kColumnTypeMajorityShare * static_cast<double>(valid_count);
}

ColumnType infer_column_type(DataTable& table, std::size_t column)
{
    std::size_t valid_count = 0;
    std::size_t numeric_count = 0;
    std::size_t time_count = 0;
    std::string_view last_time;
    bool last_valid = false;
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        auto& state = table.cell_states[i][column];
        const auto& text = table.rows[i][column];
        if (is_missing_cell(text)) {
            state = CellState::missing;
            continue;
        }
        ++valid_count;
        double number = 0.0;
        if (parse_finite_number(text, number)) {
            state = CellState::valid;
            ++numeric_count;
            continue;
        }
        // A nonnumeric cell is invalid only if the entire column is numeric.
        state = CellState::invalid;
        if (has_timestamp_prefix(trimmed_view(text))) {
            if (text != last_time) {
                last_time = text;
                last_valid = is_time_cell(text);
            }
            time_count += last_valid;
        }
    }
    if (!valid_count)
        return ColumnType::unknown;
    if (reaches_majority(numeric_count, valid_count))
        return ColumnType::numeric;
    for (auto& states : table.cell_states) {
        if (states[column] == CellState::invalid)
            states[column] = CellState::valid;
    }
    return reaches_majority(time_count, valid_count) ? ColumnType::time : ColumnType::categorical;
}

bool local_seconds(int year, int month, int day, int hour, int minute, int second, double& epoch)
{
    std::tm local{};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_sec = second;
    local.tm_isdst = -1;
    const auto seconds = std::mktime(&local);
    if (seconds == static_cast<std::time_t>(-1) || local.tm_year != year - 1900
        || local.tm_mon != month - 1 || local.tm_mday != day || local.tm_hour != hour
        || local.tm_min != minute || local.tm_sec != second) {
        return false;
    }
    epoch = static_cast<double>(seconds);
    return true;
}

// Fixed-width local MES timestamps dominate imported histories. Other formats,
// including timestamps with explicit offsets, still use the general parser.
bool fixed_local_time(std::string_view text, double& epoch)
{
    if (text.size() != 19 || (text[4] != '-' && text[4] != '/') || text[7] != text[4]
        || (text[10] != ' ' && text[10] != 'T' && text[10] != 't')
        || text[13] != ':' || text[16] != ':') {
        return false;
    }
    const auto pair = [text](std::size_t index) {
        const int a = text[index] - '0', b = text[index + 1] - '0';
        return a >= 0 && a <= 9 && b >= 0 && b <= 9 ? 10 * a + b : -1;
    };
    const int century = pair(0), year = pair(2), month = pair(5), day = pair(8);
    const int hour = pair(11), minute = pair(14), second = pair(17);
    if (century < 0 || year < 0 || century + year == 0 || month < 1 || month > 12
        || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59
        || second < 0 || second > 59) {
        return false;
    }
    return local_seconds(century * 100 + year, month, day, hour, minute, second, epoch);
}

}  // namespace

bool parse_finite_number(const std::string& cell, double& value)
{
    auto text = trimmed_view(cell);
    if (text.empty())
        return false;
    if (text.front() == '+') {
        text.remove_prefix(1);
        if (text.empty() || text.front() == '-' || text.front() == '+')
            return false;
    }
    const bool negative = text.front() == '-';
    const auto magnitude = text.substr(negative ? 1 : 0);
    const bool hex = magnitude.size() >= 2 && magnitude[0] == '0'
        && (magnitude[1] == 'x' || magnitude[1] == 'X');
    // from_chars(hex) takes the significand without the 0x prefix.
    if (hex) {
        text = magnitude.substr(2);
        if (text.empty() || text.front() == '-' || text.front() == '+')
            return false;
    }
    const auto* end = text.data() + text.size();
    const auto format = hex ? std::chars_format::hex : std::chars_format::general;
    const auto result = std::from_chars(text.data(), end, value, format);
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(value))
        return false;
    if (hex && negative)
        value = -value;
    return true;
}

bool parse_time_cell_to_epoch(
    const std::string& cell,
    double& epoch_seconds,
    std::string& original_text)
{
    const auto view = trimmed_view(cell);
    if (!has_timestamp_prefix(view)) {
        return false;
    }
    if (fixed_local_time(view, epoch_seconds)) {
        original_text = view;
        return true;
    }
    const std::string trimmed(view);
    static const std::regex timestamp_pattern(
        R"(^([0-9]{4})([-/])([0-9]{1,2})\2([0-9]{1,2})(?:[ Tt]([0-9]{1,2}):([0-9]{2})(?::([0-9]{2})(\.[0-9]{1,9})?)?(?:([Zz])|([+-])([0-9]{2}):?([0-9]{2}))?)?$)");
    std::smatch fields;
    if (!std::regex_match(trimmed, fields, timestamp_pattern)) {
        return false;
    }
    const int year = std::stoi(fields[1].str());
    const int month = std::stoi(fields[3].str());
    const int day = std::stoi(fields[4].str());
    const int hour = fields[5].matched ? std::stoi(fields[5].str()) : 0;
    const int minute = fields[6].matched ? std::stoi(fields[6].str()) : 0;
    const int second = fields[7].matched ? std::stoi(fields[7].str()) : 0;
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    static const int month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 1 || month < 1 || month > 12 || day < 1
        || day > month_days[month - 1] + (month == 2 && leap ? 1 : 0)
        || hour > 23 || minute > 59 || second > 59) {
        return false;
    }
    double fraction = 0.0;
    if (fields[8].matched && !parse_finite_number(fields[8].str(), fraction))
        return false;
    if (fields[9].matched || fields[10].matched) {
        const int offset_hour = fields[11].matched ? std::stoi(fields[11].str()) : 0;
        const int offset_minute = fields[12].matched ? std::stoi(fields[12].str()) : 0;
        if (offset_hour > 23 || offset_minute > 59) {
            return false;
        }
        const auto days_before_year = [](int y) {
            const int previous = y - 1;
            return 365LL * previous + previous / 4 - previous / 100 + previous / 400;
        };
        long long days = days_before_year(year) - days_before_year(1970) + day - 1;
        for (int m = 1; m < month; ++m) {
            days += month_days[m - 1] + (m == 2 && leap ? 1 : 0);
        }
        const int offset = (offset_hour * 60 + offset_minute) * 60
            * (fields[10].str() == "-" ? -1 : 1);
        epoch_seconds = static_cast<double>(days * 86400 + hour * 3600 + minute * 60 + second)
            - offset + fraction;
    } else {
        if (!local_seconds(year, month, day, hour, minute, second, epoch_seconds))
            return false;
        epoch_seconds += fraction;
    }
    original_text = trimmed;
    return std::isfinite(epoch_seconds);
}

bool is_missing_cell(const std::string& cell)
{
    const auto text = trimmed_view(cell);
    if (text.empty() || text == "*")
        return true;
    if (text.size() > 4 || (text.front() != 'n' && text.front() != 'N'))
        return false;
    const auto matches = [text](std::string_view expected) {
        return std::equal(text.begin(), text.end(), expected.begin(), expected.end(),
                          [](unsigned char c, char upper) { return std::toupper(c) == upper; });
    };
    return matches("NA") || matches("N/A") || matches("NAN") || matches("NULL");
}

bool cell_looks_like_time(const std::string& value)
{
    return is_time_cell(value);
}

void populate_data_table_contract(DataTable& table)
{
    table.import_metadata.original_row_count = table.rows.size();
    table.import_metadata.column_count = table.columns.size();
    for (auto& row : table.rows) {
        row.resize(table.columns.size());
    }
    table.row_ids.resize(table.rows.size());
    for (std::size_t row = 0; row < table.rows.size(); ++row) {
        table.row_ids[row] = static_cast<RowId>(row);
    }

    std::ostringstream identity;
    identity << table.source_path << '|' << table.rows.size() << '|';
    for (const std::string& column : table.columns) {
        identity << column << ',';
    }
    table.import_metadata.dataset_id = std::to_string(std::hash<std::string>{}(identity.str()));

    refresh_data_table_contract(table);
}

void refresh_data_table_contract(
    DataTable& table, const std::vector<std::size_t>& changed_columns)
{
    table.import_metadata.original_row_count = table.rows.size();
    table.import_metadata.column_count = table.columns.size();
    const std::size_t old_id_count = table.row_ids.size();
    RowId next_id = 0;
    for (const RowId id : table.row_ids) {
        next_id = std::max(next_id, id + 1);
    }
    table.row_ids.resize(table.rows.size());
    for (std::size_t row = old_id_count; row < table.row_ids.size(); ++row) {
        table.row_ids[row] = next_id++;
    }
    table.column_types.resize(table.columns.size(), ColumnType::unknown);
    table.cell_states.resize(table.rows.size());
    for (std::size_t row = 0; row < table.rows.size(); ++row) {
        table.rows[row].resize(table.columns.size());
        table.cell_states[row].resize(table.columns.size(), CellState::missing);
    }
    std::vector<std::size_t> columns = changed_columns;
    if (columns.empty()) {
        columns.resize(table.columns.size());
        for (std::size_t column = 0; column < columns.size(); ++column) {
            columns[column] = column;
        }
    }
    for (const std::size_t column : columns) {
        if (column >= table.columns.size()) {
            continue;
        }
        table.column_types[column] = infer_column_type(table, column);
    }
}

std::string validate_data_table_contract(const DataTable& table)
{
    if (table.column_types.size() != table.columns.size()) {
        return "导入结果的列类型数量与列名不一致。";
    }
    if (table.row_ids.size() != table.rows.size()) {
        return "导入结果的 RowId 数量与数据行不一致。";
    }
    if (table.cell_states.size() != table.rows.size()) {
        return "导入结果的单元格状态行数与数据行不一致。";
    }
    if (table.import_metadata.original_row_count != table.rows.size()) {
        return "导入元数据中的原始行数与数据行不一致。";
    }
    if (table.import_metadata.column_count != table.columns.size()) {
        return "导入元数据中的列数与列名不一致。";
    }
    std::unordered_set<RowId> seen;
    // Imported rows normally have IDs 0..n-1. Track only deviations and check
    // them against the implicit prefix as well as other non-sequential IDs.
    std::size_t sequential_prefix = 0;
    for (std::size_t row = 0; row < table.rows.size(); ++row) {
        if (table.rows[row].size() != table.columns.size()) {
            return "第 " + std::to_string(row + 1) + " 行的字段数与列数不一致。";
        }
        if (table.cell_states[row].size() != table.columns.size()) {
            return "第 " + std::to_string(row + 1) + " 行的单元格状态数与列数不一致。";
        }
        const RowId id = table.row_ids[row];
        if (sequential_prefix == row && id == row) {
            ++sequential_prefix;
        } else if (id < sequential_prefix || !seen.insert(id).second) {
            return "导入结果包含重复的 RowId。";
        }
    }
    return {};
}

ExtractedNumericColumn extract_numeric_column(
    const DataTable& table,
    std::size_t column_index,
    const std::vector<std::size_t>& excluded_rows)
{
    ExtractedNumericColumn extracted;
    extracted.total_count = table.rows.size();
    if (column_index >= table.columns.size()) {
        extracted.column_valid = false;
        extracted.name = "C" + std::to_string(column_index + 1);
        extracted.missing_count = table.rows.size();
        return extracted;
    }
    extracted.name = table.columns[column_index];
    const std::vector<bool> excluded = excluded_row_mask(excluded_rows, table.rows.size());
    for (std::size_t row_index = 0; row_index < table.rows.size(); ++row_index) {
        if (excluded[row_index]) {
            ++extracted.excluded_count;
            continue;
        }
        const auto& row = table.rows[row_index];
        if (column_index >= row.size() || is_missing_cell(row[column_index])) {
            ++extracted.missing_count;
            continue;
        }
        double value = 0.0;
        if (!parse_finite_number(row[column_index], value)) {
            ++extracted.invalid_count;
            continue;
        }
        extracted.values.push_back(value);
        extracted.source_rows.push_back(row_index);
    }
    return extracted;
}

std::vector<std::string> extract_text_column(
    const DataTable& table,
    std::size_t column_index)
{
    std::vector<std::string> values;
    values.reserve(table.rows.size());
    for (const auto& row : table.rows) {
        if (column_index < row.size()) {
            values.push_back(row[column_index]);
        } else {
            values.emplace_back();
        }
    }
    return values;
}

std::string column_label(const DataTable& table, std::size_t column_index)
{
    if (column_index >= table.columns.size()) {
        return "C" + std::to_string(column_index + 1);
    }
    return "C" + std::to_string(column_index + 1) + "  " + table.columns[column_index];
}

}  // namespace datalab::domain
