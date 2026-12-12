#include "domain/report_text_catalog_parts.h"

namespace datalab::domain {
namespace {

const ReportTextEntry kReportTextCatalogPart26[] = {
{"interp.cox_counting_process_summary",
 "Cox 计数过程：区间 = %1，受试者 = %2，事件 = %3。",
 "Cox counting process: intervals = %1, subjects = %2, events = %3."},
{"interp.cox_counting_process_method",
 "区间 (Start,End] 偏似然；Efron ties；Lin–Wei 稳健 VC 窄化。",
 "Interval (Start,End] partial likelihood; Efron ties; Lin–Wei robust VC narrow scope."},
{"interp.cox_counting_process_scope",
 "专用 cox_counting_process_dialog；≠ cox_regression 固定 PH。",
 "Dedicated cox_counting_process_dialog; not fixed-PH cox_regression."},
{"interp.bootstrap_two_sample_summary",
 "Bootstrap 双样本：方法 = %1，N1 = %2，N2 = %3，B = %4。",
 "Bootstrap two-sample: method = %1, N1 = %2, N2 = %3, B = %4."},
{"interp.bootstrap_two_sample_method",
 "percentile 或 BCa（z₀ + jackknife a）；独立两组重抽样。",
 "Percentile or BCa (z₀ + jackknife a); independent two-sample resampling."},
{"interp.bootstrap_two_sample_scope",
 "专用 bootstrap_two_sample_dialog；≠ analysis_setup_dialog。",
 "Dedicated bootstrap_two_sample_dialog; not analysis_setup_dialog."},
{"interp.response_optimization_summary",
 "响应优化：因子 = %1，响应 = %2，目标 = %3。",
 "Response optimization: factors = %1, responses = %2, objective = %3."},
{"interp.response_optimization_method",
 "调用 optimize_response_desirability；Derringer–Suich desirability 几何均值。",
 "Calls optimize_response_desirability; Derringer–Suich geometric mean desirability."},
{"interp.response_optimization_scope",
 "专用 response_optimization_dialog；勿重写 desirability domain。",
 "Dedicated response_optimization_dialog; do not rewrite desirability domain."},
{"interp.graph_gallery_summary",
 "探索性图形：画廊图型 = %1，委托 = %2，图数 = %3。",
 "Graph gallery: kind = %1, delegated = %2, plots = %3."},
{"interp.graph_gallery_method",
 "列角色复用后在画廊内切换图型；GraphService 编排。",
 "Reuse column roles and switch gallery kinds via GraphService orchestration."},
{"interp.graph_gallery_scope",
 "专用 graph_gallery_dialog；无拖拽画布。",
 "Dedicated graph_gallery_dialog; no drag-and-drop canvas."},
};

}  // namespace

void append_report_text_catalog_part26(std::vector<ReportTextEntry>& out)
{
    out.insert(
        out.end(),
        std::begin(kReportTextCatalogPart26),
        std::end(kReportTextCatalogPart26));
}

}  // namespace datalab::domain
