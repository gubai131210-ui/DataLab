#include "domain/report_text_catalog_parts.h"

namespace datalab::domain {
namespace {

const ReportTextEntry kReportTextCatalogPart27[] = {
{"interp.bootstrap_mean_interval_summary",
 "Bootstrap 均值（%1）：N = %2，B = %3，均值 ≈ %4，CI ≈ [%5, %6]。",
 "Bootstrap mean (%1): N = %2, B = %3, mean ≈ %4, CI ≈ [%5, %6]."},
{"interp.bootstrap_mean_method",
 "百分位或 BCa（bias-correction + jackknife acceleration）重抽样 CI。",
 "Percentile or BCa (bias-correction + jackknife acceleration) bootstrap CI."},
{"interp.bootstrap_mean_scope",
 "专用 bootstrap_mean_dialog；区间只描述重抽样不确定性。",
 "Dedicated bootstrap_mean_dialog; CI describes resampling uncertainty only."},
{"interp.fine_gray_regression_summary",
 "Fine-Gray IPCW（%1）：N = %2，目标原因 = %3，收敛 = %4。",
 "Fine-Gray IPCW (%1): N = %2, target mode = %3, converged = %4."},
{"interp.fine_gray_regression_method",
 "包装 fine_gray.cpp IPCW；≠ cause-specific Cox。",
 "Wraps fine_gray.cpp IPCW; not cause-specific Cox."},
{"interp.fine_gray_regression_scope",
 "专用 fine_gray_regression_dialog；formula_reference 证据。",
 "Dedicated fine_gray_regression_dialog; formula_reference evidence."},
{"interp.chi_square_mosaic_link_summary",
 "卡方–马赛克联动：列数 = %1，表数 = %2，图数 = %3。",
 "Chi-square mosaic link: columns = %1, tables = %2, plots = %3."},
{"interp.chi_square_mosaic_link_method",
 "chi_square 调整残差 + mosaic 同列编排；GraphService 委托。",
 "Chi-square adjusted residuals + mosaic same-column orchestration via GraphService."},
{"interp.chi_square_mosaic_link_scope",
 "专用 chi_square_mosaic_link_dialog；单元颜色不是假设检验合格判据。",
 "Dedicated chi_square_mosaic_link_dialog; cell color is not a pass/fail test verdict."},
{"interp.anom_attribute_summary",
 "属性 ANOM（%1）：%2 = %3，组数 = %4，超出限 = %5。",
 "Attribute ANOM (%1): %2 = %3, groups = %4, outside limits = %5."},
{"interp.anom_attribute_method",
 "Minitab LDL/UDL 正态近似：中心 ± h·s·√((k−1)/k)，h = z_{1−α/(2k)}。",
 "Minitab LDL/UDL normal approx: center ± h·s·√((k−1)/k), h = z_{1−α/(2k)}."},
{"interp.anom_attribute_scope",
 "专用 anom_attribute_dialog；≠ 正态均值 anom 命令。",
 "Dedicated anom_attribute_dialog; not normal-mean anom command."},
};

}  // namespace

void append_report_text_catalog_part27(std::vector<ReportTextEntry>& out)
{
    out.insert(
        out.end(),
        std::begin(kReportTextCatalogPart27),
        std::end(kReportTextCatalogPart27));
}

}  // namespace datalab::domain
