#include "domain/data_ops/expression.h"

#include <chrono>
#include <iostream>
#include <string>
#include <vector>

using datalab::domain::DataTable;
using datalab::domain::data_ops::evaluate_expression;

namespace {

int decimal_pairs()
{
    DataTable table;
    table.columns = {"x", "y", "digits"};
    std::string value, divisor, places;
    while (std::cin >> value >> divisor >> places)
        table.rows.push_back({value, divisor, places});
    if (table.rows.empty() || !std::cin.eof())
        return 1;
    const auto rounded = evaluate_expression(table, "round(x,digits)");
    const auto remainder = evaluate_expression(table, "mod(x,y)");
    if (!rounded.ok || !remainder.ok || rounded.cells.size() != table.rows.size()
        || remainder.cells.size() != table.rows.size())
        return 2;
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        const auto& r = rounded.cells[i];
        const auto& m = remainder.cells[i];
        std::cout << (r.empty() ? "NA" : r) << ' ' << (m.empty() ? "NA" : m) << '\n';
    }
    return 0;
}

int large_series(std::size_t rows)
{
    DataTable table;
    table.columns = {"x"};
    table.rows.reserve(rows);
    for (std::size_t i = 0; i < rows; ++i) {
        table.rows.push_back({i % 97 == 5 ? "95" : "12.5"});
    }
    const auto start = std::chrono::steady_clock::now();
    const auto result = evaluate_expression(table, "hampel(x)");
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (!result.ok || result.cells.size() != rows) {
        return 2;
    }
    for (std::size_t i = 0; i < rows; ++i) {
        if (result.cells[i] != (i % 97 == 5 ? "1" : "0")) {
            return 3;
        }
    }
    std::cout << rows << " synthetic rows verified in "
              << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() << " ms\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--decimal-pairs")
        return decimal_pairs();
    if (argc == 3 && std::string(argv[1]) == "--rows") {
        const auto rows = std::stoull(argv[2]);
        return rows >= 10 && rows <= 1000000 ? large_series(rows) : 1;
    }

    std::size_t rows;
    int expressions;
    while (std::cin >> rows >> expressions) {
        DataTable table;
        table.columns = {"x"};
        std::vector<std::size_t> excluded;
        for (std::size_t i = 0; i < rows; ++i) {
            std::string cell;
            bool skip;
            if (!(std::cin >> cell >> skip)) {
                return 1;
            }
            table.rows.push_back({cell == "NA" ? "" : cell});
            if (skip) {
                excluded.push_back(i);
            }
        }
        for (int i = 0; i < expressions; ++i) {
            std::string formula;
            if (!(std::cin >> formula)) {
                return 1;
            }
            const auto result = evaluate_expression(table, formula, excluded);
            if (!result.ok || result.cells.size() != rows) {
                std::cerr << formula << ": " << result.error << '\n';
                return 2;
            }
            for (const auto& cell : result.cells) {
                std::cout << (cell.empty() ? "NA" : cell) << ' ';
            }
            std::cout << '\n';
        }
    }
    return std::cin.eof() ? 0 : 1;
}
