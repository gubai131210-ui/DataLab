#include "domain/data_ops/expression.h"
#include "domain/column_extract.h"

#include <QtTest/QtTest>

#include <cmath>
#include <string>
#include <vector>

namespace {

using datalab::domain::DataTable;
using namespace datalab::domain::data_ops;
using Cells = std::vector<std::string>;

DataTable column(const Cells& cells)
{
    DataTable table;
    table.columns = {"x"};
    for (const auto& cell : cells) {
        table.rows.push_back({cell});
    }
    return table;
}

Cells calculate(const DataTable& table, const std::string& expression,
                const std::vector<std::size_t>& excluded = {})
{
    const auto result = evaluate_expression(table, expression, excluded);
    if (!result.ok) {
        QTest::qFail(result.error.c_str(), __FILE__, __LINE__);
    }
    return result.cells;
}

}  // namespace

class ExpressionNumericTest final : public QObject {
    Q_OBJECT

private slots:
    void decimal_and_time_import_keeps_boundaries();
    void decimal_rounding_modulo_and_limits();
    void long_operator_chains_are_bounded();
    void stable_aggregates();
    void extreme_values();
    void rolling_median_preserves_gaps_and_order();
    void spike_filter_is_non_recursive();
    void excluded_rows_do_not_enter_reference_sample();
    void invalid_parameters_and_empty_inputs();
};

void ExpressionNumericTest::stable_aggregates()
{
    const auto mixed = column({"1e16", "1", "-1e16", "bad", ""});
    QCOMPARE(calculate(mixed, "sum(x)").at(0), std::string("1"));
    QCOMPARE(calculate(mixed, "mean(x)").at(0), std::string("0.333333333333"));
    QCOMPARE(calculate(mixed, "median(x)").at(0), std::string("1"));
    QCOMPARE(calculate(mixed, "sum(x)", {0, 2}).at(0), std::string("1"));

    const auto pair = column({"1e16", "10000000000000002"});
    QCOMPARE(calculate(pair, "var(x)").at(0), std::string("2"));
    QCOMPARE(calculate(pair, "stdev(x)").at(0), std::string("1.41421356237"));
    QCOMPARE(calculate(pair, "lag(x, 1e50)"), Cells(2, ""));
    QCOMPARE(calculate(pair, "var(x)", {1}), Cells(2, ""));
    const auto high = column({"1e16", "10000000000000002", "10000000000000004"});
    QCOMPARE(std::stod(calculate(high, "mean(x)").at(0)), 10000000000000002.0);
    QCOMPARE(std::stod(calculate(high, "median(x)").at(0)), 10000000000000002.0);
    QCOMPARE(std::stod(calculate(high, "max(x)").at(0)), 10000000000000004.0);
    const auto filtered = calculate(high, "hampelfilter(x)");
    QCOMPARE(std::stod(filtered.at(1)), 10000000000000002.0);
    QCOMPARE(std::stod(filtered.at(2)), 10000000000000004.0);
    QCOMPARE(calculate(high, "hampelfilter(x) + 0"), filtered);
    QCOMPARE(calculate(high, "if(1, hampelfilter(x), x)"), filtered);
}

void ExpressionNumericTest::extreme_values()
{
    const auto largest = column({"1e308", "1e308"});
    for (const auto* expr : {"median(x)", "mean(x)", "movmedian(x)"}) {
        QCOMPARE(calculate(largest, expr), Cells(2, "1e+308"));
    }
    QCOMPARE(calculate(largest, "sum(x)"), Cells(2, ""));
    QCOMPARE(calculate(largest, "var(x)"), Cells(2, "0"));
    for (const auto* magnitude : {"1e200", "1e-200"}) {
        const auto pair = column({std::string("-") + magnitude, magnitude});
        QCOMPARE(calculate(pair, "var(x)"), Cells(2, ""));
        const double ratio = std::stod(calculate(pair, "stdev(x)").at(0)) / std::stod(magnitude);
        QVERIFY(std::abs(ratio - std::sqrt(2.0)) < 1e-11);
    }
    const auto symmetric = column({"-1e308", "0", "1e308", "0", "-1e308"});
    QCOMPARE(calculate(symmetric, "hampel(x, 4)"), Cells(5, "0"));
}

void ExpressionNumericTest::rolling_median_preserves_gaps_and_order()
{
    const auto mixed = column({"4", "2", "", "bad", "8", "3", "5"});
    QCOMPARE(calculate(mixed, "movmedian(x, 1)"), (Cells{"3", "3", "", "", "5.5", "5", "4"}));
    QCOMPARE(calculate(mixed, "hampel(x, 1)"), (Cells{"", "", "", "", "", "0", ""}));
    QCOMPARE(calculate(mixed, "movmedian(x, 1024)"), (Cells{"4", "4", "", "", "4", "4", "4"}));
    QCOMPARE(calculate(mixed, "movmedian(2*x, 1)"), (Cells{"6", "6", "", "", "11", "10", "8"}));
}

void ExpressionNumericTest::spike_filter_is_non_recursive()
{
    const auto input = column({"4", "4", "4", "99", "4", "4", "4"});
    QCOMPARE(calculate(input, "hampel(x)"), (Cells{"0", "0", "0", "1", "0", "0", "0"}));
    QCOMPARE(calculate(input, "hampelfilter(x)"), Cells(7, "4"));
    QCOMPARE(input.rows[3][0], std::string("99"));
    const auto selected = evaluate_condition(input, "hampel(x, 2, 1.5) = 1");
    QVERIFY(selected.ok);
    QCOMPARE(selected.matching_rows, (std::vector<std::size_t>{3}));

    const auto pair = column({"1", "2", "100", "101", "1", "2", "3"});
    QCOMPARE(calculate(pair, "hampelfilter(x, 2, 2)"), (Cells{"1", "2", "2", "2", "1", "2", "3"}));
}

void ExpressionNumericTest::excluded_rows_do_not_enter_reference_sample()
{
    const auto input = column({"1", "2", "100", "4", "7"});
    QCOMPARE(calculate(input, "movmedian(x)", {2}), (Cells{"2", "3", "3", "3", "4"}));
    QCOMPARE(calculate(input, "hampel(x)", {2}).at(2), std::string("1"));
    QCOMPARE(calculate(input, "hampelfilter(x)", {2}).at(2), std::string("3"));
    QCOMPARE(calculate(input, "hampel(x)", {1, 2, 3}), Cells(5, ""));
    QCOMPARE(calculate(input, "movmedian(x)", {0, 1, 2, 3, 4}), Cells(5, ""));
}

void ExpressionNumericTest::invalid_parameters_and_empty_inputs()
{
    for (const auto* expr : {"hampel()", "movmedian(x, 0)", "movmedian(x, 1025)",
                             "movmedian(x, 2, 1)", "hampel(x, 1.5)", "hampel(x, x)",
                             "hampel(x, 3, 0)", "hampelfilter(x, 1, -1)", "hampel(x, 1, x)"}) {
        const auto result = evaluate_expression(column({"2"}), expr);
        QVERIFY2(!result.ok && !result.error.empty(), expr);
    }
    for (const auto* expr : {"movmedian(x)", "hampel(x)", "hampelfilter(x)"}) {
        QVERIFY(calculate(column({}), expr).empty());
        QCOMPARE(calculate(column({""}), expr), Cells(1, ""));
    }
}

void ExpressionNumericTest::decimal_rounding_modulo_and_limits()
{
    const auto values = column({"1.005", "-1.005", "2.675", "1e308", "9.999", "", "bad"});
    QCOMPARE(calculate(values, "round(x,2)"), (Cells{"1.01", "-1.01", "2.68", "1e+308", "10", "", ""}));
    const auto ties = column({"249", "250", "-250", "-251"});
    QCOMPARE(calculate(ties, "round(x,-2)"), (Cells{"200", "300", "-300", "-300"}));
    const auto large = column({"1e20", "-1e20", "1e16", "-1e16", "0"});
    QCOMPARE(calculate(large, "mod(x,3)"), (Cells{"1", "2", "1", "2", "0"}));
    QCOMPARE(calculate(large, "mod(x,-3)"), (Cells{"-2", "-1", "-2", "-1", "0"}));
    QCOMPARE(calculate(large, "mod(x,0)"), Cells(5, ""));
    QCOMPARE(calculate(column({"1e308"}), "mod(x,0.125)"), Cells(1, "0"));
    // 十进制余数 -2e-324 超出 double 非零范围，不能当作刚好整除。
    QCOMPARE(calculate(column({"1.915773652680235e166"}), "mod(x,-5.4e-323)"), Cells(1, ""));
    const auto fractions = column({"0.3", "-0.3", "0.31", "-0.31", "1"});
    QCOMPARE(calculate(fractions, "mod(x,0.1)"), (Cells{"0", "0", "0.01", "0.09", "0"}));
    QCOMPARE(calculate(fractions, "mod(x,-0.1)"), (Cells{"0", "0", "-0.09", "-0.01", "0"}));
    for (const auto* expr : {"x+1e-500", "1e309", "round(x,1e-800)"})
        QVERIFY2(!evaluate_expression(large, expr).ok, expr);
    QCOMPARE(calculate(column({"abc"}), "left(x,1e50)"), Cells(1, "abc"));
    QCOMPARE(calculate(column({"数据"}), "right(x,1e50)"), Cells(1, "数据"));
    const auto fine = column({"1.23456789012345"});
    for (const auto* expr : {"round(x,14)", "round(x,14)+0", "if(1,round(x,14),0)",
                             "text(round(x,14))", "value(text(mod(x,2)))", "mod(x,2)+0"})
        QCOMPARE(calculate(fine, expr), Cells(1, "1.23456789012345"));
    QCOMPARE(calculate(fine, "-round(x,14)"), Cells(1, "-1.23456789012345"));
}

void ExpressionNumericTest::long_operator_chains_are_bounded()
{
    const auto sample = column({"1", "2"});
    std::string chain = "x";
    for (int i = 0; i < 100; ++i)
        chain += "+x";
    QCOMPARE(calculate(sample, chain.c_str()), (Cells{"101", "202"}));
    for (int i = 0; i < 20000; ++i)
        chain += "+x";
    const auto result = evaluate_expression(sample, chain);
    QVERIFY(!result.ok);
    QVERIFY(result.error.find("拆分") != std::string::npos);
}

void ExpressionNumericTest::decimal_and_time_import_keeps_boundaries()
{
    using namespace datalab::domain;
    double value = 0.0;
    QVERIFY(parse_finite_number("  +.5e2\r\n", value));
    QCOMPARE(value, 50.0);
    QVERIFY(parse_finite_number("-0X1.8p2", value));
    QCOMPARE(value, -6.0);
    QVERIFY(parse_finite_number("4.9406564584124654e-324", value));
    QVERIFY(value > 0.0);
    for (auto text : {"++4", "+-1", "0x-2", "1,234", "1.0m", "nan", "-inf", "1e309", "1e-500"})
        QVERIFY2(!parse_finite_number(text, value), text);
    QVERIFY(!parse_finite_number(std::string("1\0x", 3), value));

    std::string text;
    QVERIFY(parse_time_cell_to_epoch(" 2024/02/29 23:59:59 ", value, text));
    QCOMPARE(text, std::string("2024/02/29 23:59:59"));
    const double previous = value;
    QVERIFY(parse_time_cell_to_epoch("2024-03-01T00:00:00", value, text));
    QCOMPARE(value, previous + 1.0);
    QVERIFY(!parse_time_cell_to_epoch("2023-02-29 01:02:03", value, text));
    QVERIFY(!parse_time_cell_to_epoch("2024-02-29 23:59:60", value, text));
    QVERIFY(parse_time_cell_to_epoch("1970-01-01T08:00:00.5+0800", value, text));
    QCOMPARE(value, 0.5);

    DataTable table;
    table.columns = {"reading", "time"};
    for (int i = 0; i < 10; ++i)
        table.rows.push_back({i == 0 ? "bad" : "1.25", i == 9 ? "bad" : "2024/02/29 23:59:59"});
    populate_data_table_contract(table);
    QCOMPARE(table.column_types.at(0), ColumnType::numeric);
    QCOMPARE(table.column_types.at(1), ColumnType::time);
    QCOMPARE(table.cell_states[0][0], CellState::invalid);
    QCOMPARE(table.cell_states[9][1], CellState::valid);
}

QTEST_APPLESS_MAIN(ExpressionNumericTest)
#include "expression_numeric_test.moc"
