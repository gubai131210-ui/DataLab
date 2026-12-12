#pragma once

#include "domain/column_extract.h"
#include "domain/quality_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::application {

struct SubgroupInput {
    std::vector<std::vector<double>> values;
    std::vector<std::vector<std::size_t>> source_rows;
    std::vector<std::string> labels;
    // 仅 build_unequal_subgroups 填写：固定子组大小时，观测数少于子组大小的子组个数。
    std::size_t incomplete_count = 0;
};

struct RowAlignedSubgroups {
    // 至少有一个有效观测的子组，按原始行顺序排列。
    std::vector<std::vector<double>> values;
    std::vector<std::vector<std::size_t>> source_rows;
    // 子组序号（从 1 起），由原始行位置决定；整组缺失或被排除的子组不出现，序号随之跳过。
    std::vector<std::string> labels;
    std::size_t nominal_size = 0;
    // 有效观测数少于 nominal_size 的子组个数。
    std::size_t incomplete_count = 0;
};

// 固定大小子组：按“原始行号 / 子组大小”划分，再在子组内去掉缺失、非数值和被排除的行。
// 这样中间的缺失值只会让所在子组变小，不会让后面的子组整体错位。
// 最后一个有效观测之后的空行视为列的结尾，不参与划分。
RowAlignedSubgroups build_row_aligned_subgroups(
    const domain::ExtractedNumericColumn& extracted,
    std::size_t subgroup_size);

// 严格子组构造：按子组标识列分组，或按固定大小依原始行位置切分。
// 任一子组不完整（大小不一致、含缺失/非法值/排除行）即返回 nullopt 并给出中文错误。
std::optional<SubgroupInput> build_strict_subgroups(
    const domain::DataTable& table,
    const domain::ExtractedNumericColumn& extracted,
    const domain::AnalysisConfiguration& configuration,
    std::string& error);

// 允许子组大小不等的子组构造（Xbar-R / Xbar-S 使用）：划分方式与 build_strict_subgroups 相同，
// 但缺失、非数值或被排除的单元格只让所在子组变小，不报错。每个返回的子组至少有 1 个观测。
std::optional<SubgroupInput> build_unequal_subgroups(
    const domain::DataTable& table,
    const domain::ExtractedNumericColumn& extracted,
    const domain::AnalysisConfiguration& configuration,
    std::string& error);

// 取分析使用的第一个变量列：优先 variable_columns，否则 measurement_column。
std::size_t first_variable(const domain::AnalysisConfiguration& configuration);

// 按源行对齐若干数值列（complete-case）：仅保留所有列在该源行都有值的行，
// 输出按第一列源行升序；aligned[i][j] = 第 i 个对齐观测的第 j 列值（行主序）。
// 语义与原 paired_t/regression 内联实现逐字一致。
std::vector<std::vector<double>> align_complete_rows(
    const std::vector<domain::ExtractedNumericColumn>& columns);

struct AlignedNumericRows {
    std::vector<std::vector<double>> values;
    std::vector<std::size_t> source_rows;
};

AlignedNumericRows align_complete_rows_with_source(
    const std::vector<domain::ExtractedNumericColumn>& columns);

}  // namespace datalab::application
