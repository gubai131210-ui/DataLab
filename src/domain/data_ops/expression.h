#pragma once

// 工作表表达式：计算器、按条件排除行、子集工作表共用。
// 语法见 docs/research/datalab-feature-expansion-plan-2026-12-01.md 第 4.3 节。

#include "domain/quality_types.h"

#include <cstddef>
#include <string>
#include <vector>

namespace datalab::domain::data_ops {

struct ExpressionResult {
    bool ok = false;
    std::string error;
    // 每行一个结果；缺失值为空串。
    std::vector<std::string> cells;
    // 结果里没有文本（全是数值或缺失）。
    bool numeric = true;
    std::size_t missing_count = 0;
    // 文本参与了算术或逻辑运算、因此得到缺失值的次数。
    std::size_t text_operand_count = 0;
};

// excluded_rows 中的行不参与整列统计及滑动窗口的参考样本，但仍按其原始位置求值。
// movmedian / hampel / hampelfilter 以当前行居中，忽略非数值参考项，缺测中心输出缺失。
ExpressionResult evaluate_expression(
    const DataTable& table,
    const std::string& expression,
    const std::vector<std::size_t>& excluded_rows = {});

struct ConditionResult {
    bool ok = false;
    std::string error;
    // 条件为真的行号（升序，含被排除的行，由调用方决定是否过滤）。
    std::vector<std::size_t> matching_rows;
    // 条件算不出真假（操作数缺失）的行数；这些行按“不满足”处理。
    std::size_t undetermined_count = 0;
};

ConditionResult evaluate_condition(
    const DataTable& table,
    const std::string& expression,
    const std::vector<std::size_t>& excluded_rows = {});

struct ExpressionFunctionInfo {
    std::string name;
    std::string category;
    // 带参数名的写法，例如 round(x, 位数)。
    std::string signature;
    std::string description;
    int minimum_arguments = 0;
    int maximum_arguments = 0;  // -1 表示不限
};

// 表达式里能用的全部函数，供界面的函数面板和自动补全使用。
const std::vector<ExpressionFunctionInfo>& expression_functions();

// 写进单元格的数值文本：整数原样写出，其余取 12 位有效数字；-0 写成 0。
std::string format_number(double value);

}  // namespace datalab::domain::data_ops
