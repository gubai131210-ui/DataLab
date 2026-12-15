#include "application/model_report_text.h"

#include <string>
#include <unordered_map>

namespace datalab::application {
namespace {

using Text = std::string;

// Translate only generated labels in their known positions. A column or batch
// may itself be called "保留", "方法" or "截距" and must survive an English export.
void exact(Text& value)
{
    static const std::unordered_map<Text, Text> words = {
        {"预测误差", "Prediction errors"}, {"数据", "Data"}, {"行数", "Rows"},
        {"全量拟合", "Full fit"}, {"折外验证合计", "Pooled out-of-fold validation"},
        {"方法", "Method"}, {"外层 RMSE", "Outer RMSE"}, {"外层 MAE", "Outer MAE"},
        {"外层 R²", "Outer R²"}, {"最终 λ", "Final λ"}, {"L1 占比", "L1 ratio"},
        {"导出", "Export"}, {"选中", "Selected"}, {"模型对比与最终参数", "Model comparison and final settings"},
        {"训练范围", "Training set"}, {"内层折数", "Inner folds"}, {"全部有效行", "All valid rows"},
        {"内层 RMSE", "Inner RMSE"}, {"分折选参记录", "Parameter choices by fold"},
        {"全量拟合系数", "Full-fit coefficients"}, {"变量", "Variable"},
        {"原单位系数", "Original units"}, {"每个标准差的系数", "Per predictor SD"},
        {"标准差", "SD"}, {"状态", "Status"}, {"截距", "Intercept"},
        {"不惩罚", "Unpenalized"}, {"常数列", "Constant"}, {"零系数", "Zero"}, {"保留", "Retained"},
        {"绝对误差最大的留出记录（最多 50 行）", "Largest absolute out-of-fold errors (up to 50 rows)"},
        {"工作表行", "Worksheet row"}, {"验证折", "Fold"}, {"实测", "Observed"},
        {"折外预测", "Out-of-fold prediction"}, {"实测 − 预测", "Observed minus predicted"},
        {"预测等于实测", "Prediction = observation"},
        {"折外验证合并每行唯一的留出预测。R² 以当前行集的响应均值为基准，响应无变异时显示 *。",
         "Each row contributes one held-out prediction. R² uses the response mean of the scored rows. * indicates a constant response."},
        {"各方法共用外层留出行。每折独立调参，外层误差评价该方法的调参流程。",
         "All methods use the same outer folds. Each outer score evaluates a separately tuned method."},
        {"导出模型由全量数据的内层验证选定，可能与外层误差最低的方法不同。",
         "Inner validation on all valid rows selects the exported model. Its method may differ from the lowest outer error."},
        {"候选 λ 为输入值的 0.01、0.1、1、10、100 倍。弹性网络另试 L1 占比 0.25、0.5、0.75。",
         "Search multipliers for λ are 0.01, 0.1, 1, 10 and 100. Elastic Net tests L1 ratios of 0.25, 0.5 and 0.75."},
        {"内层合并每行留出误差，选择 RMSE 最低的组合。外层验证行不参与选参。",
         "Selection minimizes pooled inner RMSE. Outer test rows are excluded from tuning."},
        {"每个训练折单独中心化并按总体标准差缩放预测列。响应保留原单位。常数列系数固定为 0。",
         "Each training fold centers and scales predictors by their population SD. The response retains its units. Constant predictors have zero coefficients."},
        {"残差用中心化后的响应计算，显示值经舍入，直接相减可能略有差异。",
         "Residuals use centered responses. Subtracting rounded display values may give slightly different results."},
        {"验证 R² 为负，预测误差平方和超过用全部有效响应均值作常数预测的误差平方和。",
         "Negative validation R² means squared errors exceed those from predicting the overall mean."},
        {"比较各折误差，检查模型在哪些批次上偏差较大。用全新批次复核选定的参数。",
         "Compare errors across folds to identify difficult batches. Verify the settings on new batches."},
        {"同一零件或批次有重复记录时，请指定批次列，避免相关记录分到训练和验证两侧。",
         "Group repeated parts or batches to keep related measurements on the same side of each split."},
        {"此结果评估固定参数。若据此挑选模型或 λ，请用独立数据再验证。系数受正则化约束，不能据此推断因果。",
         "This evaluation uses fixed settings. Validate any subsequent selection on independent data. Regularized coefficients do not establish causality."},
        {"外层评估整个选择流程。最终参数在全部有效行上重新选择。上线前请用独立批次复核，系数不代表因果。",
         "Outer validation evaluates the selection procedure. Final settings are selected again on all valid rows. Check independent batches before deployment. Coefficients do not establish causality."},
        {"控制图 OC / ARL 曲线", "Control chart OC and ARL curves"},
        {"控制限与受控时的误报", "Control limits and in-control false alarms"},
        {"OC 与 ARL", "OC and ARL"}, {"子组大小 n", "Subgroup size n"}, {"控制限", "Control limits"},
        {"一个点误报的概率 α", "False alarm probability α"}, {"受控 ARL", "In-control ARL"},
        {"图", "Chart"}, {"偏移量 δ", "Shift δ"}, {"C 图", "C chart"},
        {"均值偏移量（过程标准差的倍数）", "Mean shift (process SD units)"},
        {"实际不合格品率 p", "Actual proportion defective p"},
        {"实际缺陷数均值 λ", "Actual mean defect count λ"},
        {"不报警的概率 β", "No-signal probability β"},
        {"ARL 的常用对数 log10(ARL)", "Log run length log10(ARL)"},
        {"只考虑“单点超出控制限”这一条规则，超出按严格大于 / 小于判定；启用其他特殊原因规则时，实际的误报会更多、ARL 更短。",
         "Only points strictly outside the limits signal. Additional rules can increase false alarms and shorten ARL."},
        {"计数是整数，实际的误报概率由控制限之间能取到的整数决定，一般不等于正态近似的 0.0027。",
         "Discrete counts determine the false alarm probability. It generally differs from the normal approximation of 0.0027."},
        {"β：过程处在这一状态时，一个点落在控制限内（不报警）的概率。ARL = 1 / (1 − β)：平均要画多少个点才出现第一次报警。",
         "β is the probability of no signal for one observation. ARL = 1 / (1 − β) is the expected number of observations until the first signal."},
        {"OC / ARL 只考虑“单点超出控制限”一条规则，并假定各点独立、参数已知；用样本估计控制限或启用其他规则时，实际的 ARL 会不同。",
         "OC and ARL assume independent observations, known parameters and one rule for points outside the limits. Estimated limits or additional rules can change ARL."},
    };
    if (const auto it = words.find(value); it != words.end()) value = it->second;
}

void replace(Text& value, const Text& match, const Text& english)
{
    const auto pos = value.find(match);
    if (pos != Text::npos) value.replace(pos, match.size(), english);
}

void note(Text& text)
{
    exact(text);
    if (text.rfind("全量求解轮数 ", 0) == 0) {
        replace(text, "全量求解轮数 ", "Full-fit iterations ");
        replace(text, "，最大 KKT 残差 ", ", maximum KKT residual ");
        replace(text, "。", ".");
    } else if (text.find(" 行各留出一次，验证 RMSE 为 ") != Text::npos) {
        replace(text, " 行各留出一次，验证 RMSE 为 ", " rows held out once each. Validation RMSE = ");
        replace(text, "，MAE 为 ", ", MAE = ");
        replace(text, "，全量拟合 RMSE 为 ", ", full-fit RMSE = ");
        replace(text, "。", ".");
    } else if (text.rfind("受控时一个点误报的概率 α = ", 0) == 0) {
        replace(text, "受控时一个点误报的概率 α = ", "In-control false alarm probability α = ");
        replace(text, "，平均每 ", ", averaging one false alarm per ");
        replace(text, " 个点出现一次误报。", " observations. ");
        replace(text, "，这组控制限下受控时不会报警（控制限覆盖了全部可能的取值）。",
                ". All possible counts are inside the limits. ");
        replace(text, "OC 曲线越陡、ARL 降得越快，图对这种变化越灵敏。",
                "A steeper OC curve and a faster drop in ARL indicate greater sensitivity.");
    }
}

void translate_summary(Text& text)
{
    if (text.rfind("图类型 = ", 0) == 0) {
        replace(text, "图类型 = ", "Chart = ");
        replace(text, " 图    控制限", "    Limits");
        replace(text, "判定规则 = 单点超出控制限", "Rule = one point outside the limits");
        return;
    }
    // Keep the entire user-defined response label, even if it contains a keyword.
    const auto first_separator = text.find("    ");
    if (first_separator == Text::npos) return;
    const auto mode = text.substr(first_separator, text.find("    响应 ", first_separator) - first_separator);
    if (mode != "    三模型对比" && mode != "    单模型自动调参" && mode != "    固定参数") return;
    const bool tuned = mode != "    固定参数";
    const auto center = tuned ? text.rfind("    中心 λ = ") : Text::npos;
    if (center != Text::npos) text.replace(center, Text("    中心 λ").size(), "    Search center λ");
    const auto cut = text.find("    λ = ", first_separator);
    if (cut == Text::npos) return;
    Text heading = text.substr(0, cut);
    auto tail = text.substr(cut);
    replace(heading, mode + "    响应 ", mode == "    三模型对比" ? "    Model comparison    Response "
        : tuned ? "    Automatic tuning    Response " : "    Fixed settings    Response ");
    replace(tail, "L1 占比", "L1 ratio");
    if (tail.find(" 折 · 按 ") != Text::npos) {
        replace(tail, " 折 · 按 ", " folds · Grouped by ");
        const auto pos = tail.rfind(" 留出 ");
        if (pos != Text::npos) {
            tail.replace(pos, Text(" 留出 ").size(), ", ");
            const auto end = tail.find(" 个批次", pos);
            if (end != Text::npos) tail.replace(end, Text(" 个批次").size(), " batches");
        }
    } else {
        replace(tail, " 折 · 固定种子打乱行", " folds · Fixed-seed shuffle");
    }
    text = heading + tail;
}

}  // namespace

void localize_model_report(domain::ReportPageView& view)
{
    auto& page = view.source_page;
    const bool regression = page.facts.regularized_regression.has_value();
    if (!regression && !page.facts.oc_curve) return;
    if (regression && page.title.rfind("正则化回归 · ", 0) == 0) {
        replace(page.title, "正则化回归 · ", "Regularized regression · ");
    } else if (!regression) {
        exact(page.title);
    }
    translate_summary(page.parameter_summary);
    translate_summary(page.method_metadata.parameters);
    for (auto& section : view.visible_interpretation) {
        for (auto& bullet : section.bullets) note(bullet);
    }
    for (auto& table : view.visible_tables) {
        const auto title = table.title;
        const bool observations = title == "绝对误差最大的留出记录（最多 50 行）";
        exact(table.title);
        for (std::size_t j = 0; j < table.headers.size(); ++j) {
            if (!observations || j < 5) exact(table.headers[j]);
            if (title == "OC 与 ARL") {
                replace(table.headers[j], "（", " (");
                replace(table.headers[j], "）", ")");
            }
        }
        for (std::size_t i = 0; i < table.rows.size(); ++i) {
            auto& row = table.rows[i];
            if (row.empty()) continue;
            if (title == "全量拟合系数") {
                if (i == 0) exact(row.front());
                if (row.size() > 4) exact(row[4]);
            } else if (title == "模型对比与最终参数") {
                if (row.size() > 6) exact(row[6]);
            } else if (title == "预测误差" || title == "分折选参记录") {
                exact(row.front());
                replace(row.front(), "验证折 ", "Validation fold ");
                replace(row.front(), "外层训练折 ", "Outer training fold ");
            } else if (title == "控制限与受控时的误报") {
                exact(row.front());
                if (row.size() > 1) replace(row[1], "均值 ± ", "Mean ± ");
            }
        }
        for (auto& footnote : table.footnotes) note(footnote);
    }
    for (auto& plot : view.visible_plots) {
        if (regression) {
            if (plot.title.rfind("实测与折外预测 · RMSE = ", 0) == 0) {
                replace(plot.title, "实测与折外预测", "Observed vs. out-of-fold prediction");
                replace(plot.title, "虚线为预测等于实测", "Dashed line indicates equality");
            }
        } else {
            replace(plot.title, " 图 的 OC 曲线", " chart OC curve");
            replace(plot.title, " 图 的 ARL 曲线", " chart ARL curve");
            exact(plot.x_axis_title);
        }
        exact(plot.y_axis_title);
        for (auto& series : plot.series) exact(series.label);
    }
}

}  // namespace datalab::application
