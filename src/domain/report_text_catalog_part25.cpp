#include "domain/report_text_catalog_parts.h"

namespace datalab::domain {
namespace {

const ReportTextEntry kReportTextCatalogPart25[] = {
{"interp.simplex_design_plot_summary",
 "混料三角图：q = %1，layout = %2。",
 "Simplex plot: q = %1, layout = %2."},
{"interp.simplex_design_plot_method",
 "重心坐标投影；proportions 行和≈1。",
 "Barycentric projection; proportions sum ≈ 1."},
{"interp.simplex_design_plot_scope",
 "专用 simplex_design_plot_dialog；≠ contour_plot。",
 "Dedicated simplex_design_plot_dialog; not contour_plot."},
{"interp.doe_ccd_summary",
 "CCD：因子 = %1，runs = %2，α = %3。",
 "CCD: factors = %1, runs = %2, alpha = %3."},
{"interp.doe_ccd_method",
 "ccf/cci 窄化；立方+星点+中心。",
 "ccf/cci narrow scope; cube + star + center."},
{"interp.doe_ccd_scope",
 "专用 ccd_design_dialog；≠ analysis_setup_dialog。",
 "Dedicated ccd_design_dialog; not analysis_setup_dialog."},
{"interp.doe_bbd_summary",
 "BBD：因子 = %1，runs = %2。",
 "BBD: factors = %1, runs = %2."},
{"interp.doe_bbd_method",
 "边中点设计；无全因子极端角点。",
 "Edge midpoint design; no full-factor corners."},
{"interp.doe_bbd_scope",
 "专用 bbd_design_dialog；≠ ccd_design_dialog。",
 "Dedicated bbd_design_dialog; not ccd_design_dialog."},
{"interp.mosaic_plot_summary",
 "马赛克图：列 = %1，组合 = %2，measure = %3。",
 "Mosaic: columns = %1, combos = %2, measure = %3."},
{"interp.mosaic_plot_method",
 "矩形面积∝计数/比例；组合上限门禁。",
 "Area ∝ count/proportion; combination cap gate."},
{"interp.mosaic_plot_scope",
 "专用 mosaic_plot_dialog；≠ bar_chart/heatmap。",
 "Dedicated mosaic_plot_dialog; not bar_chart/heatmap."},
};

}  // namespace

void append_report_text_catalog_part25(std::vector<ReportTextEntry>& out)
{
    out.insert(
        out.end(),
        std::begin(kReportTextCatalogPart25),
        std::end(kReportTextCatalogPart25));
}

}  // namespace datalab::domain
