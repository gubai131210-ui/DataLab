#include "domain/report_text_catalog_parts.h"

namespace datalab::domain {
namespace {

const ReportTextEntry kReportTextCatalogPart28[] = {
{"interp.mixed_effects_reml_dual_summary",
 "混合 REML 双随机：N = %1，随机水平 = %2，σ² = %3，σ₁² = %4，σ₂² = %5。",
 "Mixed REML dual random: N = %1, random levels = %2, sigma2 = %3, sigma1^2 = %4, sigma2^2 = %5."},
{"interp.mixed_effects_reml_dual_method",
 "y = Xβ + Z₁u₁ + Z₂u₂ + ε；V = σ²I + σ₁²Z₁Z₁' + σ₂²Z₂Z₂'；REML 三 VC。",
 "y = Xb + Z1u1 + Z2u2 + eps; V = sigma2 I + sigma1^2 Z1Z1' + sigma2^2 Z2Z2'; REML 3 VC."},
{"interp.mixed_effects_reml_dual_scope",
 "双随机项 REML 窄化；非全混合模型壳。",
 "Dual random-term REML narrow scope; not full mixed-model shell."},
{"interp.pls_regression_multi_summary",
 "PLS（%1）：N = %2，预测变量 = %3，响应 = %4，成分 = %5。",
 "PLS (%1): N = %2, predictors = %3, responses = %4, components = %5."},
{"interp.pls_regression_multi_method",
 "NIPALS + LOO CV；R-Sq(pred) = %1。",
 "NIPALS + LOO CV; R-Sq(pred) = %1."},
{"interp.pls_regression_method_pls2",
 "PLS2 NIPALS + LOO CV；R-Sq(pred) = %1。",
 "PLS2 NIPALS + LOO CV; R-Sq(pred) = %1."},
{"interp.pls_regression_multi_scope",
 "专用 pls_regression_dialog；非 linear/stepwise 对话框。",
 "Dedicated pls_regression_dialog; not linear/stepwise dialog."},
{"interp.life_data_regression_distribution",
 "寿命回归分布 = %1；Weibull / Lognormal / Exponential 右删失 MLE。",
 "Life regression distribution = %1; right-censored MLE for Weibull / Lognormal / Exponential."},
{"interp.life_data_regression_coef_lognormal",
 "Lognormal MLE 回归表；log T ~ N(β₀ + Σβ_k x_k, σ²)。",
 "Lognormal MLE regression table; log T ~ N(beta0 + sum beta_k x_k, sigma^2)."},
{"interp.life_data_regression_coef_exponential",
 "Exponential MLE 回归表；λ_i = exp(β₀ + Σβ_k x_k)。",
 "Exponential MLE regression table; lambda_i = exp(beta0 + sum beta_k x_k)."},
{"interp.mixture_analyze_terms_summary",
 "Mixture 分析（%1）：q = %2，项数 = %3，PV = %4。",
 "Mixture analyze (%1): q = %2, term count = %3, PV = %4."},
{"interp.mixture_analyze_terms_method",
 "Scheffé OLS + 可选过程变量与交叉项；完整 Terms 表。",
 "Scheffé OLS + optional process variable and crosses; full Terms table."},
{"interp.mixture_analyze_terms_scope",
 "专用 mixture_analyze_dialog；不作配方优化结论。",
 "Dedicated mixture_analyze_dialog; no recipe-optimization claims."},
};

}  // namespace

void append_report_text_catalog_part28(std::vector<ReportTextEntry>& out)
{
    out.insert(
        out.end(),
        std::begin(kReportTextCatalogPart28),
        std::end(kReportTextCatalogPart28));
}

}  // namespace datalab::domain
