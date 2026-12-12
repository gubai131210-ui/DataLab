#include "domain/report_text_catalog_parts.h"

namespace datalab::domain {
namespace {

const ReportTextEntry kReportTextCatalogPart24[] = {
{"interp.analyze_definitive_screening_summary",
 "Analyze DSD：N = %1，因子 = %2，活跃主效应 = %3。",
 "Analyze DSD: N = %1, factors = %2, active main effects = %3."},
{"interp.analyze_definitive_screening_method",
 "YME/Y2nd 正交拆分；AICc forward stepwise；强 heredity 二阶表。",
 "YME/Y2nd orthogonal split; AICc forward stepwise; strong heredity 2nd-order table."},
{"interp.analyze_definitive_screening_scope",
 "4～12 因子窄化；专用 analyze_definitive_screening_dialog。",
 "4-12 factors narrow scope; dedicated analyze_definitive_screening_dialog."},
{"interp.mixture_extreme_vertices_design_summary",
 "Extreme Vertices：q = %1，顶点 = %2，Runs = %3。",
 "Extreme vertices: q = %1, vertices = %2, runs = %3."},
{"interp.mixture_extreme_vertices_design_method",
 "XVERT 窄化 + 线性约束；degree 增广；StdOrder/RunOrder。",
 "Narrowed XVERT + linear constraints; degree augmentation; StdOrder/RunOrder."},
{"interp.mixture_extreme_vertices_design_scope",
 "q=3～5；≠ mixture_design simplex lattice 对话框。",
 "q=3-5; not mixture_design simplex lattice dialog."},
{"interp.bubble_plot_summary",
 "气泡图：X/Y/Size；size_mode = %1；facet_max = %2。",
 "Bubble plot: X/Y/Size; size_mode = %1; facet_max = %2."},
{"interp.bubble_plot_method",
 "面积/半径缩放；分组+分面窄化。",
 "Area/radius scaling; grouping + facet narrow scope."},
{"interp.bubble_plot_scope",
 "专用 bubble_plot_dialog；≠ analysis_setup_dialog。",
 "Dedicated bubble_plot_dialog; not analysis_setup_dialog."},
{"interp.dotplot_summary",
 "点图：Y；layout = %1；jitter = %2。",
 "Dotplot: Y; layout = %1; jitter = %2."},
{"interp.dotplot_method",
 "simple/with_groups/stack_groups；可选 jitter。",
 "simple/with_groups/stack_groups; optional jitter."},
{"interp.dotplot_scope",
 "专用 dotplot_dialog；≠ boxplot/histogram 对话框。",
 "Dedicated dotplot_dialog; not boxplot/histogram dialog."},
};

}  // namespace

void append_report_text_catalog_part24(std::vector<ReportTextEntry>& out)
{
    out.insert(
        out.end(),
        std::begin(kReportTextCatalogPart24),
        std::end(kReportTextCatalogPart24));
}

}  // namespace datalab::domain
