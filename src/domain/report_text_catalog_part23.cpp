#include "domain/report_text_catalog_parts.h"

namespace datalab::domain {
namespace {

const ReportTextEntry kReportTextCatalogPart23[] = {
{"interp.pls_regression_summary",
 "PLS：N = %1，预测变量 = %2，成分 = %3。",
 "PLS: N = %1, predictors = %2, components = %3."},
{"interp.pls_regression_method",
 "NIPALS 迭代；留一 CV 选成分；Model Selection + Coefficients。",
 "NIPALS iteration; LOO CV component selection; model selection + coefficients."},
{"interp.pls_regression_scope",
 "1 响应 + 多 X 窄化；非 linear/stepwise 对话框。",
 "Single response PLS narrow scope; not linear/stepwise dialog."},
{"interp.definitive_screening_design_summary",
 "DSD：因子 = %1，Runs = %2，中心复制 = %3。",
 "DSD: factors = %1, runs = %2, center replicates = %3."},
{"interp.definitive_screening_design_method",
 "会议矩阵 D=[C;-C;0]；3 水平 -1/0/+1。",
 "Conference matrix D=[C;-C;0]; 3-level -1/0/+1 coding."},
{"interp.definitive_screening_design_scope",
 "设计生成窄化；非 doe_factorial/split_plot 对话框。",
 "Design generation narrow scope; not factorial/split_plot dialog."},
{"interp.parallel_plot_summary",
 "平行坐标：变量 = %1，y_scale = %2，layout = %3。",
 "Parallel plot: variables = %1, y_scale = %2, layout = %3."},
{"interp.parallel_plot_method",
 "三 y-scale + 可选变异排序；Individual/by-group。",
 "Three y-scales + optional variation sort; individual/by-group."},
{"interp.parallel_plot_scope",
 "2～8 数值列；专用 parallel_plot_dialog。",
 "2-8 numeric columns; dedicated parallel_plot_dialog."},
{"interp.best_subsets_regression_summary",
 "Best Subsets：N = %1，候选 = %2，模型数 = %3。",
 "Best subsets: N = %1, candidates = %2, models = %3."},
{"interp.best_subsets_regression_method",
 "穷举子集；R²/adj R²/Cp/s 表；p≤15 门禁。",
 "Exhaustive subsets; R²/adj R²/Cp/s table; p≤15 gate."},
{"interp.best_subsets_regression_scope",
 "专用 best_subsets 对话框；非 stepwise 对话框。",
 "Dedicated best_subsets dialog; not stepwise dialog."},
};

}  // namespace

void append_report_text_catalog_part23(std::vector<ReportTextEntry>& out)
{
    out.insert(
        out.end(),
        std::begin(kReportTextCatalogPart23),
        std::end(kReportTextCatalogPart23));
}

}  // namespace datalab::domain
