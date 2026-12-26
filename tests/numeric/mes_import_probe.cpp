// Standalone, Qt-free worksheet import measurement. Never connects to a server.
#include "application/mes/mes_table_adapter.h"
#include "domain/column_extract.h"

#include <chrono>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace {

using namespace datalab;
using Cells = std::vector<std::string>;
using Clock = std::chrono::steady_clock;

std::size_t peak_kib()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS info{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info)))
        return info.PeakWorkingSetSize / 1024;
#endif
    return 0;
}

Cells headers()
{
    Cells names{"输入SN", "过站时间"};
    for (const auto& label : Cells{"A", "B", "C", "D", "E"})
        names.insert(names.end(), {label, label + "_上限", label + "_下限", label + "_状态"});
    return names;
}

std::string stamp(std::size_t row, bool changing)
{
    return "2024/02/29 08:15:" + std::to_string(changing ? 10 + row % 50 : 20);
}

std::string measurement(std::size_t row, std::size_t item)
{
    return std::to_string(100000 + (row + 13 * item) % 999) + ".125";
}

Cells make_row(std::size_t row, bool changing)
{
    Cells cells{"SN000" + std::to_string(row), stamp(row, changing)};
    cells.reserve(22);
    for (std::size_t i = 0; i < 5; ++i)
        cells.insert(cells.end(), {measurement(row, i), "105000", "90000", "成功"});
    return cells;
}

bool check(const domain::DataTable& table, std::size_t count, bool changing)
{
    if (table.columns != Cells{"序号", "输入SN", "过站时间", "A", "B", "C", "D", "E"}
        || table.rows.size() != count || !domain::validate_data_table_contract(table).empty()
        || table.column_types[1] != domain::ColumnType::categorical
        || table.column_types[2] != domain::ColumnType::time)
        return false;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& row = table.rows[i];
        if (table.row_ids[i] != i || row[0] != std::to_string(i + 1)
            || row[1] != "SN000" + std::to_string(i) || row[2] != stamp(i, changing))
            return false;
        for (std::size_t j = 0; j < 5; ++j) {
            if (row[j + 3] != measurement(i, j)
                || table.column_types[j + 3] != domain::ColumnType::numeric
                || table.cell_states[i][j + 3] != domain::CellState::valid)
                return false;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc != 4)
        return 2;
    const auto count = std::stoull(argv[1]);
    const bool changing = std::string(argv[2]) == "vary";
    const bool stream = std::string(argv[3]) == "project";
    if (!count || count > 1000000 || (!stream && count > 250000))
        return 2;
    application::MesTableImportRequest input;
    input.api_name = "TimeRangeTestValueQuery";
    input.headers = headers();
    if (!stream) {
        input.rows.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            input.rows.push_back(make_row(i, changing));
    }
    const auto before = peak_kib();
    const auto start = Clock::now();
    application::MesTableImportResult output;
    if (!stream) {
        output = application::materialize_mes_batch_table(input);
    } else {
#ifdef DATALAB_PROBE_ROW_READER
        output = application::read_mes_batch_table(input.headers, input.api_name, count,
            [changing](std::size_t i, const auto& selected, Cells& dest) {
                const auto values = make_row(i, changing);
                for (auto index : selected)
                    dest.push_back(values.at(index));
                return true;
            });
#else
        return 2;
#endif
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start);
    const auto peak = peak_kib();
    if (!output.table || !check(*output.table, count, changing)) {
        std::cerr << "Incorrect projected table: " << output.error_message << '\n';
        return 1;
    }
    std::cout << count << ',' << count * 8 << ',' << elapsed.count() << ','
              << before << ',' << peak << '\n';
    return 0;
}
