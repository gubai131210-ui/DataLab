#include "ui/analysis_commands.h"

#include "application/analysis_service.h"
#include "application/graph_service.h"
#include "domain/statistics/arima.h"
#include "domain/statistics/control_charts.h"
#include "ui/input_option_catalog.h"
#include "ui/monitoring_commands.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <functional>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace analysis_commands {

namespace {

using datalab::application::AnalysisService;
using datalab::application::GraphService;
using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;
using datalab::domain::OutputPage;

using ApplyFn = std::function<AnalysisApplyResult(
    AnalysisConfiguration&, const datalab::application::AnalysisIntent&)>;
using RunFn = std::function<OutputPage(
    const DataTable&, const AnalysisConfiguration&)>;

std::string normalize(std::string value)
{
    value.erase(value.begin(),
                std::find_if(value.begin(), value.end(),
                             [](unsigned char character) {
                                 return !std::isspace(character);
                             }));
    value.erase(std::find_if(value.rbegin(), value.rend(),
                             [](unsigned char character) {
                                 return !std::isspace(character);
                             }).base(),
                value.end());
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

// 校验失败：弹出提示后中止（对应原 run_* 的 QMessageBox::information）。
AnalysisApplyResult apply_error(
    const QString& title,
    const QString& message,
    const QString& field_id = {})
{
    QString effective_field = field_id;
    if (effective_field.isEmpty()) {
        if (title.contains(QStringLiteral("变量"))
            || message.contains(QStringLiteral("至少需要选择"))
            || message.contains(QStringLiteral("请选择测量值"))
            || message.contains(QStringLiteral("变量不足"))) {
            effective_field = QStringLiteral("variables");
        } else if (message.contains(QStringLiteral("响应"))) {
            effective_field = QStringLiteral("response");
        } else if (message.contains(QStringLiteral("因子"))) {
            effective_field = QStringLiteral("factor_columns");
        } else if (message.contains(QStringLiteral("LSL"))
                   || message.contains(QStringLiteral("USL"))) {
            effective_field = QStringLiteral("lsl");
        }
    }
    return {false, title, message, effective_field};
}

// 校验失败：静默中止（对应原 run_* 中无提示的裸 return）。
AnalysisApplyResult apply_silent()
{
    return {false, {}, {}};
}

// 把可留空的输入框读成非负整数。留空时保留 target 的默认值并返回 true；
// 填了但不是非负整数时返回 false。这些回调在界面线程上执行，不能让解析异常逃出去。
bool read_optional_count(
    const datalab::application::AnalysisIntent& intent,
    const std::string& input_id,
    std::size_t& target)
{
    if (normalize(intent.line_text(input_id)).empty()) {
        return true;
    }
    const std::optional<int> value = intent.line_int(input_id);
    if (!value.has_value() || *value < 0) {
        return false;
    }
    target = static_cast<std::size_t>(*value);
    return true;
}

AnalysisApplyResult invalid_count_error(const QString& label, const QString& field_id)
{
    return apply_error(QStringLiteral("参数无效"),
                       QStringLiteral("“%1”必须是不小于 0 的整数。").arg(label),
                       field_id);
}

std::optional<AnalysisApplyResult> assign_catalog_enum(
    std::string& target,
    const QString& set_id,
    const std::string& raw,
    const QString& field_id,
    const QString& field_label,
    bool allow_empty_default = false)
{
    const InputOptionCatalog& catalog = InputOptionCatalogLoader::instance();
    if (!InputOptionCatalogLoader::contains(catalog, set_id)) {
        return apply_error(
            field_label,
            QStringLiteral("内部配置错误：未知选项集 %1").arg(set_id),
            field_id);
    }

    std::string value = normalize(raw);
    if (set_id == QStringLiteral("variance_test_method")
        && value == "brown_forsythe") {
        value = "levene";
    }

    if (value.empty()) {
        if (!allow_empty_default) {
            return apply_error(
                field_label,
                QStringLiteral("请选择有效选项。"),
                field_id);
        }
        const std::optional<InputOptionSet> set =
            InputOptionCatalogLoader::find_set(catalog, set_id);
        if (!set.has_value()) {
            return apply_error(
                field_label,
                QStringLiteral("选项集无效。"),
                field_id);
        }
        target = set->default_value.toStdString();
        return std::nullopt;
    }

    if (!InputOptionCatalogLoader::is_valid(
            catalog, set_id, QString::fromStdString(value))) {
        return apply_error(
            field_label,
            QStringLiteral("无效选项：%1").arg(QString::fromStdString(value)),
            field_id);
    }
    target = value;
    return std::nullopt;
}

AnalysisApplyResult apply_estimation_count(
    AnalysisConfiguration& configuration,
    const datalab::application::AnalysisIntent& intent)
{
    if (QString::fromStdString(intent.line_text("estimation_count")).trimmed().isEmpty()) {
        return {};
    }
    const std::optional<int> count = intent.line_int("estimation_count");
    if (!count.has_value() || *count < 1) {
        return apply_error(QStringLiteral("参数无效"),
                           QStringLiteral("“用前 k 个估计”的 k 必须是不小于 1 的整数；留空表示用全部数据估计。"));
    }
    configuration.control.estimation_point_count = static_cast<std::size_t>(*count);
    return {};
}

AnalysisApplyResult apply_special_cause_selection(
    AnalysisConfiguration& configuration,
    const datalab::application::AnalysisIntent& intent)
{
    if (auto err = assign_catalog_enum(
            configuration.control.special_cause_rule_policy,
            QStringLiteral("special_cause_rule_policy"),
            intent.line_text("rule_policy"),
            QStringLiteral("rule_policy"),
            QStringLiteral("规则默认策略"),
            true)) {
        return *err;
    }

    const std::string text = intent.line_text("tests");
    if (text.empty()) {
        configuration.control.enabled_special_cause_tests.clear();
        return {};
    }
    configuration.control.special_cause_rule_policy = "explicit";
    if (normalize(text) == "none") {
        configuration.control.enabled_special_cause_tests.clear();
        return {};
    }
    configuration.control.enabled_special_cause_tests =
        datalab::domain::statistics::parse_special_cause_tests(text);
    return {};
}

std::vector<InputSpec> regularized_inputs()
{
    InputSpec tuning{QStringLiteral("regularized_tuning"), QStringLiteral("参数选择"), QStringLiteral("fixed")};
    tuning.kind = InputKind::choice;
    tuning.choices = {
        {QStringLiteral("fixed"), QStringLiteral("固定参数")},
        {QStringLiteral("auto"), QStringLiteral("单一模型 · 自动调参")},
        {QStringLiteral("compare"), QStringLiteral("三模型对比 · 自动调参")}};
    tuning.help = QStringLiteral("外层留出评估，内层最多 3 折选最小 RMSE。试用输入 λ 的 0.01、0.1、1、10、100 倍，弹性网络另试 0.25、0.5、0.75。分组时每个训练集至少需要两个批次。");
    InputSpec method{QStringLiteral("regularized_method"), QStringLiteral("方法"), QStringLiteral("ridge")};
    method.kind = InputKind::choice;
    method.choices = {
        {QStringLiteral("ridge"), QStringLiteral("岭回归 · Ridge")},
        {QStringLiteral("lasso"), QStringLiteral("Lasso")},
        {QStringLiteral("elastic_net"), QStringLiteral("弹性网络 · Elastic Net")}};
    method.help = QStringLiteral("岭回归适合相关预测变量，Lasso 可将系数压到零，弹性网络结合两种惩罚。");
    InputSpec penalty{QStringLiteral("penalty"), QStringLiteral("正则化强度 λ"), QStringLiteral("0.1")};
    penalty.kind = InputKind::number;
    penalty.minimum = 0.000001;
    penalty.help = QStringLiteral("固定模式使用该正数，自动模式以它为搜索中心。岭回归对应 scikit-learn 的 alpha = 训练行数 × λ。");
    InputSpec ratio{QStringLiteral("l1_ratio"), QStringLiteral("L1 占比"), QStringLiteral("0.5")};
    ratio.kind = InputKind::number;
    ratio.minimum = 0;
    ratio.maximum = 1;
    ratio.help = QStringLiteral("0 为岭回归，1 为 Lasso。");
    InputSpec folds{QStringLiteral("regression_folds"), QStringLiteral("验证折数"), QStringLiteral("5")};
    folds.kind = InputKind::integer;
    folds.minimum = 2;
    folds.maximum = 20;
    folds.help = QStringLiteral("重复测量时请选择批次或零件编号，同一批次整批留出。留空时固定种子打乱行。");
    return {tuning, method, penalty, ratio, folds};
}

AnalysisApplyResult apply_regularized(
    AnalysisConfiguration& config, const datalab::application::AnalysisIntent& intent)
{
    datalab::domain::RegularizedRegressionConfiguration settings;
    const auto tuning = normalize(intent.line_text("regularized_tuning"));
    if (!tuning.empty()) settings.tuning = tuning;
    if (settings.tuning != "fixed" && settings.tuning != "auto" && settings.tuning != "compare") {
        return apply_error(QStringLiteral("参数选择无效"), QStringLiteral("请选择固定参数、自动调参或三模型对比。"),
                           QStringLiteral("regularized_tuning"));
    }
    const auto method = settings.tuning == "compare" ? std::string("ridge")
        : normalize(intent.line_text("regularized_method"));
    if (!method.empty()) {
        settings.method = method;
    }
    if (settings.method != "ridge" && settings.method != "lasso" && settings.method != "elastic_net") {
        return apply_error(QStringLiteral("方法无效"), QStringLiteral("请重新选择正则化方法。"),
                           QStringLiteral("regularized_method"));
    }
    const int response = intent.first_role_index("response");
    const int batch = intent.first_role_index("cv_batch");
    if (response < 0) {
        return apply_error(QStringLiteral("未选择响应"), QStringLiteral("请选择一个数值响应列。"),
                           QStringLiteral("response"));
    }
    settings.response_column = static_cast<std::size_t>(response);
    if (batch == response) {
        return apply_error(QStringLiteral("批次无效"), QStringLiteral("批次不能与响应相同。"),
                           QStringLiteral("cv_batch"));
    }
    if (batch >= 0) {
        settings.batch_column = static_cast<std::size_t>(batch);
    }
    auto& columns = settings.predictor_columns;
    for (const int index : intent.role_indices("predictors")) {
        const auto col = static_cast<std::size_t>(index);
        if (index < 0 || index == response || index == batch
            || std::find(columns.begin(), columns.end(), col) != columns.end()) {
            return apply_error(QStringLiteral("预测列无效"),
                               QStringLiteral("预测列不能重复，也不能包含响应或批次列。"),
                               QStringLiteral("predictors"));
        }
        columns.push_back(col);
    }
    if (columns.empty()) {
        return apply_error(QStringLiteral("缺少预测变量"), QStringLiteral("请至少选择一个数值预测变量。"),
                           QStringLiteral("predictors"));
    }
    if (!intent.line_text("penalty").empty()) {
        const auto penalty = intent.line_number("penalty");
        if (!penalty || !std::isfinite(*penalty) || *penalty <= 0) {
            return apply_error(QStringLiteral("强度无效"), QStringLiteral("λ 必须是有限正数。"),
                               QStringLiteral("penalty"));
        }
        settings.penalty = *penalty;
    }
    if (settings.tuning == "fixed" && settings.method == "elastic_net" && !intent.line_text("l1_ratio").empty()) {
        const auto ratio = intent.line_number("l1_ratio");
        if (!ratio || !std::isfinite(*ratio) || *ratio < 0 || *ratio > 1) {
            return apply_error(QStringLiteral("占比无效"), QStringLiteral("L1 占比应在 0 至 1 之间。"),
                               QStringLiteral("l1_ratio"));
        }
        settings.l1_ratio = *ratio;
    }
    if (!intent.line_text("regression_folds").empty()) {
        const auto folds = intent.line_int("regression_folds");
        if (!folds || *folds < 2 || *folds > 20) {
            return apply_error(QStringLiteral("折数无效"), QStringLiteral("请输入 2 至 20 的整数。"),
                               QStringLiteral("regression_folds"));
        }
        settings.folds = static_cast<std::size_t>(*folds);
    }
    config.analysis_name = "正则化回归";
    config.chart_type = "regularized_regression";
    config.regularized_regression = std::move(settings);
    return {};
}

std::vector<InputSpec> classification_inputs()
{
    InputSpec method{QStringLiteral("classification_method"), QStringLiteral("分析方法"),
                     QStringLiteral("lda")};
    method.kind = InputKind::choice;
    method.choices = {
        {QStringLiteral("lda"), QStringLiteral("线性判别 · 训练集描述")},
        {QStringLiteral("compare"), QStringLiteral("交叉验证 · 比较两个模型")},
        {QStringLiteral("gaussian_nb"), QStringLiteral("交叉验证 · 高斯朴素贝叶斯")},
        {QStringLiteral("knn"), QStringLiteral("交叉验证 · K 近邻")},
        {QStringLiteral("knn_auto"), QStringLiteral("嵌套交叉验证 · 自动选 K")}};
    method.help = QStringLiteral("重复测量同一零件时，可用零件编号作为批次。自动选 K 在每个训练折内按平衡准确率选择邻居数，批次不会跨折。");
    InputSpec folds{QStringLiteral("cv_folds"), QStringLiteral("验证折数"), QStringLiteral("5")};
    folds.kind = InputKind::integer;
    folds.minimum = 2;
    folds.maximum = 20;
    folds.help = QStringLiteral("不选批次时按类别分层，每类有效行数至少等于折数。选批次后同一批次整批留出。");
    InputSpec k{QStringLiteral("cv_neighbors"), QStringLiteral("邻居数 K"), QStringLiteral("5")};
    k.kind = InputKind::integer;
    k.minimum = 1;
    k.help = QStringLiteral("标准化后按欧氏距离等权投票。K 不能超过任一折的训练行数。大数据可单独选朴素贝叶斯。");
    return {method, folds, k};
}

AnalysisApplyResult apply_classification(
    AnalysisConfiguration& config, const datalab::application::AnalysisIntent& intent)
{
    datalab::domain::DiscriminantConfiguration settings;
    const auto method = normalize(intent.line_text("classification_method"));
    if (!method.empty()) {
        settings.method = method;
    }
    if (settings.method != "lda" && settings.method != "compare"
        && settings.method != "gaussian_nb" && settings.method != "knn"
        && settings.method != "knn_auto") {
        return apply_error(QStringLiteral("方法无效"), QStringLiteral("请重新选择分类方法。"),
                           QStringLiteral("classification_method"));
    }
    const int response = intent.first_role_index("response");
    if (response < 0) {
        return apply_error(QStringLiteral("未选择响应"), QStringLiteral("请选择类别响应列。"),
                           QStringLiteral("response"));
    }
    settings.response_column = static_cast<std::size_t>(response);
    if (settings.method != "lda") {
        const int batch = intent.first_role_index("cv_batch");
        if (batch == response) {
            return apply_error(QStringLiteral("批次无效"), QStringLiteral("批次列不能与类别列相同。"),
                               QStringLiteral("cv_batch"));
        }
        if (batch >= 0) {
            settings.batch_column = static_cast<std::size_t>(batch);
        }
        if (!intent.line_text("cv_folds").empty()) {
            const auto folds = intent.line_int("cv_folds");
            if (!folds || *folds < 2 || *folds > 20) {
                return apply_error(QStringLiteral("折数无效"), QStringLiteral("请输入 2 至 20 的整数。"),
                                   QStringLiteral("cv_folds"));
            }
            settings.folds = static_cast<std::size_t>(*folds);
        }
        if ((settings.method == "compare" || settings.method == "knn")
            && !intent.line_text("cv_neighbors").empty()) {
            const auto k = intent.line_int("cv_neighbors");
            if (!k || *k < 1) {
                return apply_error(QStringLiteral("邻居数无效"), QStringLiteral("请输入正整数。"),
                                   QStringLiteral("cv_neighbors"));
            }
            settings.neighbors = static_cast<std::size_t>(*k);
        }
    }
    auto& columns = settings.predictor_columns;
    for (const auto index : intent.role_indices("predictors")) {
        const auto column = static_cast<std::size_t>(index);
        if (index < 0 || column == settings.response_column || column == settings.batch_column
            || std::find(columns.begin(), columns.end(), column) != columns.end()) {
            return apply_error(QStringLiteral("预测列无效"),
                               QStringLiteral("预测变量不能重复，也不能包含类别或批次列。"),
                               QStringLiteral("predictors"));
        }
        columns.push_back(column);
    }
    if (columns.empty()) {
        return apply_error(QStringLiteral("未选择预测变量"), QStringLiteral("请至少选择一个数值预测列。"),
                           QStringLiteral("predictors"));
    }
    config.analysis_name = settings.method == "lda" ? "线性判别分析" : "分类模型交叉验证";
    config.chart_type = "discriminant";
    config.discriminant = std::move(settings);
    return {};
}

InputSpec gage_interaction_input()
{
    InputSpec spec{QStringLiteral("gage_interaction"), QStringLiteral("交互项处理"),
                   QStringLiteral("auto")};
    spec.kind = InputKind::choice;
    spec.choices = {
        {QStringLiteral("auto"), QStringLiteral("P > 0.25 时并入重复性")},
        {QStringLiteral("keep"), QStringLiteral("始终保留交互项")}};
    spec.help = QStringLiteral("只影响方差分量及衍生指标。ANOVA 表始终展示完整模型。");
    return spec;
}

InputSpec one_way_method_input()
{
    InputSpec spec{QStringLiteral("one_way_method"), QStringLiteral("分析方法"),
                   QStringLiteral("classic")};
    spec.kind = InputKind::choice;
    spec.choices = {
        {QStringLiteral("classic"), QStringLiteral("等方差 · 单因素 ANOVA")},
        {QStringLiteral("welch_games_howell"), QStringLiteral("不等方差 · Welch + Games–Howell")},
        {QStringLiteral("welch"), QStringLiteral("不等方差 · Welch 总体检验")}};
    spec.help = QStringLiteral("比较独立组。各组波动不同时可选 Welch，需定位具体组对时加选 Games–Howell。"
                               "每组至少两个有效观测，且组内方差须大于零。");
    return spec;
}

InputSpec special_cause_tests_input(const QString& chart_kind)
{
    return {
        QStringLiteral("tests"),
        QStringLiteral("特殊原因测试"),
        chart_kind};
}

InputSpec special_cause_policy_input()
{
    InputSpec spec = catalog_input(
        QStringLiteral("rule_policy"),
        QStringLiteral("规则默认策略"),
        QStringLiteral("special_cause_rule_policy"));
    spec.help = QStringLiteral(
        "未改动下方勾选时按此策略取默认检验。默认只启用「单点超出 3σ 控制限」（与 Minitab 一致）；"
        "选“全部适用检验”更灵敏，但误报也更多。");
    return spec;
}

// DOE 2 水平全因子：doe_factorial 与 doe_response 共用配置构建与执行。
const ApplyFn doe_apply = [](AnalysisConfiguration& c,
                             const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
    auto split = [](const std::string& text) {
        std::vector<std::string> values;
        const QString input = QString::fromStdString(text).trimmed();
        if (!input.isEmpty()) {
            for (const auto& item : input.split(QLatin1Char(','), Qt::KeepEmptyParts)) {
                values.push_back(item.trimmed().toStdString());
            }
        }
        return values;
    };
    c.analysis_name = "2 水平析因设计";
    c.chart_type = "doe_factorial";
    c.doe.factor_names = split(d.line_text("factors"));
    c.doe.low_levels = split(d.line_text("low"));
    c.doe.high_levels = split(d.line_text("high"));
    for (const auto* levels : {&c.doe.factor_names, &c.doe.low_levels, &c.doe.high_levels}) {
        if (std::find(levels->begin(), levels->end(), std::string{}) != levels->end()) {
            return apply_error(QStringLiteral("因子设置无效"),
                               QStringLiteral("因子名和高低水平之间不能留空项，请检查逗号。"));
        }
    }
    c.doe.center_point_count = 0;
    if (!read_optional_count(d, "centers", c.doe.center_point_count)) {
        return invalid_count_error(QStringLiteral("中心点数"), QStringLiteral("centers"));
    }
    c.doe.block_count = static_cast<std::size_t>(
        std::max(1, d.line_int("blocks").value_or(1)));
    c.doe.fraction_p = static_cast<std::size_t>(
        std::max(0, d.line_int("fraction_p").value_or(0)));
    c.doe.generators_text = normalize(d.line_text("generators"));
    c.doe.randomize = true;
    c.doe.random_seed = static_cast<std::uint64_t>(
        std::max(0, d.line_int("seed").value_or(0)));
    c.doe.contour_x_factor = QString::fromStdString(d.line_text("x_factor")).trimmed().toStdString();
    c.doe.contour_y_factor = QString::fromStdString(d.line_text("y_factor")).trimmed().toStdString();
    c.doe.contour_hold_actual.clear();
    const QString hold_text = QString::fromStdString(d.line_text("hold")).trimmed();
    if (!hold_text.isEmpty()) {
        const QStringList parts = hold_text.split(QChar(';'), Qt::SkipEmptyParts);
        for (const QString& part : parts) {
            const int eq = part.indexOf(QChar('='));
            if (eq <= 0 || part.left(eq).trimmed().isEmpty() || part.mid(eq + 1).trimmed().isEmpty()) {
                return apply_error(QStringLiteral("固定因子无效"),
                                   QStringLiteral("请按 因子名=值 填写，用分号分隔。"),
                                   QStringLiteral("hold"));
            }
            const std::string name = part.left(eq).trimmed().toStdString();
            const std::string value = part.mid(eq + 1).trimmed().toStdString();
            if (!name.empty()) {
                c.doe.contour_hold_actual[name] = value;
            }
        }
    }
    c.doe.response_column.reset();
    c.doe.factor_columns.clear();
    const auto responses = d.role_indices("response");
    const auto factors = d.role_indices("factor_columns");
    if (responses.empty() && !factors.empty()) {
        return apply_error(QStringLiteral("参数不足"), QStringLiteral("请选择响应列。"),
                           QStringLiteral("response"));
    }
    if (!responses.empty()) {
        if (factors.empty()) {
            return apply_error(QStringLiteral("因子列不足"),
                               QStringLiteral("响应分析至少需要选择一个已导入因子列。"),
                               QStringLiteral("factor_columns"));
        }
        c.doe.response_column = static_cast<std::size_t>(responses.front());
        for (const int column : factors) {
            if (std::find(responses.begin(), responses.end(), column) != responses.end()) {
                return apply_error(QStringLiteral("因子列无效"),
                                   QStringLiteral("响应列不能同时用作因子列。"),
                                   QStringLiteral("factor_columns"));
            }
            c.doe.factor_columns.push_back(static_cast<std::size_t>(column));
        }
    }
    return {};
};

const ApplyFn doe_response_apply = [](
    AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
    if (d.first_role_index("response") < 0) {
        return apply_error(QStringLiteral("参数不足"), QStringLiteral("请选择响应列。"),
                           QStringLiteral("response"));
    }
    const auto result = doe_apply(c, d);
    if (!result.valid) {
        return result;
    }
    if (c.doe.low_levels.empty() && c.doe.high_levels.empty()) {
        c.doe.low_levels.assign(c.doe.factor_columns.size(), "-1");
        c.doe.high_levels.assign(c.doe.factor_columns.size(), "+1");
    }
    if (c.doe.low_levels.size() != c.doe.factor_columns.size()
        || c.doe.high_levels.size() != c.doe.factor_columns.size()) {
        return apply_error(QStringLiteral("水平数量不一致"),
                           QStringLiteral("请按已导入因子列的顺序，为每列各填写一个低水平和高水平。"),
                           c.doe.low_levels.size() != c.doe.factor_columns.size()
                               ? QStringLiteral("low") : QStringLiteral("high"));
    }
    for (std::size_t i = 0; i < c.doe.factor_columns.size(); ++i) {
        const auto& low = c.doe.low_levels[i];
        const auto& high = c.doe.high_levels[i];
        bool numeric_low = false;
        bool numeric_high = false;
        const auto lo = QString::fromStdString(low).toDouble(&numeric_low);
        const auto hi = QString::fromStdString(high).toDouble(&numeric_high);
        if (low == high || (numeric_low && numeric_high && lo == hi)) {
            return apply_error(QStringLiteral("水平设置无效"),
                               QStringLiteral("第 %1 个因子的低水平和高水平相同。").arg(i + 1),
                               QStringLiteral("high"));
        }
    }
    c.analysis_name = "DOE 响应分析";
    return {};
};

const RunFn doe_run = [](const DataTable& table,
                         const AnalysisConfiguration& configuration) {
    return AnalysisService::doe_factorial(table, configuration);
};

const ApplyFn response_optimization_apply = [](
    AnalysisConfiguration& c,
    const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
    const AnalysisApplyResult base = doe_apply(c, d);
    if (!base.valid) {
        return base;
    }
    const std::vector<int> response_columns = d.role_indices("response");
    if (response_columns.empty() || c.doe.factor_columns.empty()) {
        return apply_error(QStringLiteral("响应优化"),
                           QStringLiteral("响应优化需要选择至少一个响应列和一个因子列。"));
    }
    c.doe.response_columns.clear();
    for (const int column : response_columns) {
        c.doe.response_columns.push_back(static_cast<std::size_t>(column));
    }
    c.doe.response_column = c.doe.response_columns.front();
    c.analysis_name = "DOE 响应优化";
    c.chart_type = "response_optimization";
    if (auto err = assign_catalog_enum(
            c.doe.optimization_goal,
            QStringLiteral("doe_optimization_goal"),
            d.line_text("goal"),
            QStringLiteral("goal"),
            QStringLiteral("优化目标"),
            true)) {
        return *err;
    }
    c.doe.optimization_lower = d.line_number("lower");
    c.doe.optimization_upper = d.line_number("upper");
    c.doe.optimization_target = d.line_number("target");
    c.doe.optimization_weight = d.line_number("weight").value_or(1.0);
    c.doe.optimization_confidence = d.line_number("confidence").value_or(0.95);
    c.doe.optimization_objectives.clear();
    QJsonArray objective_rows;
    const QByteArray encoded = QByteArray::fromStdString(d.line_text("objectives"));
    if (!encoded.trimmed().isEmpty()) {
        objective_rows = QJsonDocument::fromJson(encoded).array();
    }
    auto optional_from_json = [](const QJsonValue& value) -> std::optional<double> {
        if (value.isDouble()) {
            return value.toDouble();
        }
        if (value.isString()) {
            bool ok = false;
            const double parsed = value.toString().trimmed().toDouble(&ok);
            return ok ? std::optional<double>(parsed) : std::nullopt;
        }
        return std::nullopt;
    };
    for (std::size_t index = 0; index < c.doe.response_columns.size(); ++index) {
        datalab::domain::DoeResponseObjectiveConfig objective;
        objective.goal = c.doe.optimization_goal;
        objective.lower = c.doe.optimization_lower;
        objective.upper = c.doe.optimization_upper;
        objective.target = c.doe.optimization_target;
        objective.weight = c.doe.optimization_weight;
        if (index < static_cast<std::size_t>(objective_rows.size())) {
            const QJsonObject row = objective_rows.at(static_cast<int>(index)).toObject();
            const std::string goal = normalize(row.value(QStringLiteral("goal"))
                                                   .toString().toStdString());
            if (!goal.empty()) {
                objective.goal = goal;
            }
            if (row.contains(QStringLiteral("lower"))
                && !(row.value(QStringLiteral("lower")).isString()
                     && row.value(QStringLiteral("lower")).toString().trimmed().isEmpty())) {
                objective.lower = optional_from_json(row.value(QStringLiteral("lower")));
            }
            if (row.contains(QStringLiteral("upper"))
                && !(row.value(QStringLiteral("upper")).isString()
                     && row.value(QStringLiteral("upper")).toString().trimmed().isEmpty())) {
                objective.upper = optional_from_json(row.value(QStringLiteral("upper")));
            }
            if (row.contains(QStringLiteral("target"))
                && !(row.value(QStringLiteral("target")).isString()
                     && row.value(QStringLiteral("target")).toString().trimmed().isEmpty())) {
                objective.target = optional_from_json(row.value(QStringLiteral("target")));
            }
            if (row.contains(QStringLiteral("weight"))) {
                objective.weight = optional_from_json(row.value(QStringLiteral("weight")))
                                       .value_or(objective.weight);
            }
        }
        c.doe.optimization_objectives.push_back(objective);
    }
    return {};
};

}  // namespace

InputSpec catalog_input(
    QString input_id,
    QString input_label,
    const QString& option_set_id)
{
    QString placeholder;
    const InputOptionCatalog& catalog = InputOptionCatalogLoader::instance();
    if (const std::optional<InputOptionSet> set =
            InputOptionCatalogLoader::find_set(catalog, option_set_id)) {
        placeholder = set->default_value;
    }
    InputSpec spec{std::move(input_id), std::move(input_label), placeholder};
    spec.option_set_id = option_set_id;
    spec.kind = InputKind::choice;
    return spec;
}

InputSpec hypothesis_alternative_input()
{
    return catalog_input(
        QStringLiteral("alternative"),
        QStringLiteral("备择方向"),
        QStringLiteral("hypothesis_alternative"));
}

AnalysisApplyResult apply_hypothesis_alternative(
    std::string& target,
    const datalab::application::AnalysisIntent& intent)
{
    if (auto err = assign_catalog_enum(
            target,
            QStringLiteral("hypothesis_alternative"),
            intent.line_text("alternative"),
            QStringLiteral("alternative"),
            QStringLiteral("备择方向"),
            true)) {
        return *err;
    }
    return {};
}

InputSpec::InputSpec(QString input_id, QString input_label, QString input_placeholder)
    : id(std::move(input_id))
    , label(std::move(input_label))
    , placeholder(std::move(input_placeholder))
{
    const QString normalized = id.toLower();
    if (placeholder.contains(QStringLiteral("pearson"), Qt::CaseInsensitive)
        && placeholder.contains(QStringLiteral("spearman"), Qt::CaseInsensitive)) {
        kind = InputKind::choice;
        choices = {{QStringLiteral("pearson"), QStringLiteral("Pearson")},
                   {QStringLiteral("spearman"), QStringLiteral("Spearman")}};
    } else if (placeholder.contains(QStringLiteral("welch"), Qt::CaseInsensitive)
               && placeholder.contains(QStringLiteral("pooled"), Qt::CaseInsensitive)) {
        kind = InputKind::choice;
        choices = {{QStringLiteral("welch"), QStringLiteral("Welch")},
                   {QStringLiteral("pooled"), QStringLiteral("Pooled")}};
    } else if (placeholder.contains(QStringLiteral("exact"), Qt::CaseInsensitive)
               && placeholder.contains(QStringLiteral("normal"), Qt::CaseInsensitive)
               && placeholder.contains(QStringLiteral("wilson"), Qt::CaseInsensitive)) {
        kind = InputKind::choice;
        choices = {{QStringLiteral("exact"), QStringLiteral("精确 (Clopper-Pearson)")},
                   {QStringLiteral("blaker"), QStringLiteral("精确 (调整的 Blaker)")},
                   {QStringLiteral("normal"), QStringLiteral("正态近似 (Wald CI)")},
                   {QStringLiteral("wilson"), QStringLiteral("Wilson score CI")},
                   {QStringLiteral("agresti_coull"), QStringLiteral("Agresti-Coull CI")}};
    } else if (placeholder.contains(QStringLiteral("normal"), Qt::CaseInsensitive)
               && placeholder.contains(QStringLiteral("wilson"), Qt::CaseInsensitive)
               && !placeholder.contains(QStringLiteral("exact"), Qt::CaseInsensitive)) {
        kind = InputKind::choice;
        choices = {{QStringLiteral("normal"), QStringLiteral("正态近似 (Wald CI)")},
                   {QStringLiteral("wilson"), QStringLiteral("Newcombe-Wilson 差值 CI")}};
    } else if (placeholder.contains(QStringLiteral("exact"), Qt::CaseInsensitive)
               && placeholder.contains(QStringLiteral("normal"), Qt::CaseInsensitive)) {
        kind = InputKind::choice;
        choices = {{QStringLiteral("exact"), QStringLiteral("精确 (Clopper-Pearson)")},
                   {QStringLiteral("normal"), QStringLiteral("正态近似")}};
    } else if (placeholder.contains(QStringLiteral("single"), Qt::CaseInsensitive)
               && placeholder.contains(QStringLiteral("double"), Qt::CaseInsensitive)) {
        kind = InputKind::choice;
        choices = {{QStringLiteral("single"), QStringLiteral("单指数")},
                   {QStringLiteral("double"), QStringLiteral("双指数")}};
    } else if (normalized == QStringLiteral("goal")) {
        kind = InputKind::choice;
        choices = {{QStringLiteral("maximize"), QStringLiteral("最大化")},
                   {QStringLiteral("minimize"), QStringLiteral("最小化")},
                   {QStringLiteral("target"), QStringLiteral("目标值")}};
    } else if (normalized == QStringLiteral("objectives")) {
        kind = InputKind::response_objectives;
    }
    if (normalized == QStringLiteral("confidence")) {
        if (placeholder.contains(QStringLiteral("0.95"))) {
            kind = InputKind::number;
            minimum = 0.0;
            maximum = 1.0;
        } else {
            kind = InputKind::percentage;
            minimum = 0.0;
            maximum = 100.0;
            unit = QStringLiteral("%");
        }
    } else if (normalized == QStringLiteral("alpha")
               || normalized == QStringLiteral("beta")
               || normalized == QStringLiteral("gamma")
               || normalized == QStringLiteral("lambda")) {
        kind = InputKind::number;
        minimum = 0.0;
        maximum = 1.0;
    } else if (normalized == QStringLiteral("period")
               || normalized == QStringLiteral("periods")
               || normalized == QStringLiteral("forecast")
               || normalized == QStringLiteral("levels")
               || normalized == QStringLiteral("bins")
               || normalized == QStringLiteral("groups")
               || normalized == QStringLiteral("blocks")
               || normalized == QStringLiteral("iterations")
               || normalized == QStringLiteral("subgroup_size")
               || normalized == QStringLiteral("mr_length")
               || normalized == QStringLiteral("units")) {
        kind = InputKind::integer;
        minimum = 1.0;
    } else if (normalized == QStringLiteral("seed")
               || normalized == QStringLiteral("centers")
               || normalized == QStringLiteral("centers_n")) {
        kind = InputKind::integer;
        minimum = 0.0;
    } else if (normalized == QStringLiteral("ordinal")) {
        kind = InputKind::boolean;
    } else if (normalized == QStringLiteral("lsl")
               || normalized == QStringLiteral("usl")
               || normalized == QStringLiteral("tolerance")
               || normalized == QStringLiteral("sigma")
               || normalized == QStringLiteral("k")
               || normalized == QStringLiteral("h")
               || normalized == QStringLiteral("limit")
               || normalized == QStringLiteral("effect")
               || normalized == QStringLiteral("weight")) {
        kind = InputKind::number;
    }
    if (normalized == QStringLiteral("tests")) {
        kind = InputKind::special_cause_tests;
        help = QStringLiteral(
            "特殊原因规则使用稳定 rule_id 与具体名称（如「单点超出 3σ 控制限」）。"
            "默认勾选当前控制图的全部适用规则；"
            "R/S/MR 仅前四条规则，EWMA 仅「单点超出 3σ 控制限」，CUSUM 使用专用累计和信号。");
    }
    if (normalized == QStringLiteral("seed")
        || normalized == QStringLiteral("iterations")
        || normalized == QStringLiteral("tolerance")) {
        advanced = true;
        group = QStringLiteral("高级选项");
    }
    if (help.isEmpty()) {
        if (normalized == QStringLiteral("alpha")) {
            help = QStringLiteral("α：第一类错误概率，通常取 0.05。");
        } else if (normalized == QStringLiteral("confidence")) {
            help = QStringLiteral("置信水平：区间覆盖真值的目标比例；可输入 95 或 0.95。");
        } else if (normalized == QStringLiteral("sigma")) {
            help = QStringLiteral("过程 Sigma：过程波动的标准差估计，必须大于 0。");
        } else if (normalized == QStringLiteral("lsl")
                   || normalized == QStringLiteral("usl")) {
            help = QStringLiteral("规格限用于能力指数；LSL 应小于 USL。");
        } else if (normalized == QStringLiteral("subgroup_size")) {
            help = QStringLiteral("子组大小：每个连续子组包含的观测数量，必须为正整数。");
        }
    }
}

// These fields contain lists, even when their IDs also name scalar counts.
static InputSpec list_input(QString id, QString label, QString placeholder)
{
    InputSpec spec;
    spec.id = std::move(id);
    spec.label = std::move(label);
    spec.placeholder = std::move(placeholder);
    return spec;
}

static AnalysisApplyResult read_surface_factors(
    const datalab::application::AnalysisIntent& intent,
    datalab::domain::ResponseSurfaceDesignConfiguration& cfg)
{
    const auto list = [&](const char* key) {
        const auto text = QString::fromStdString(intent.line_text(key)).trimmed();
        return text.isEmpty() ? QStringList{} : text.split(QLatin1Char(','), Qt::KeepEmptyParts);
    };
    const auto ids = list("factor_ids");
    const auto names = list("factor_names");
    const auto units = list("units");
    const auto lows = list("low");
    const auto highs = list("high");
    const auto centers = list("centers");
    const auto count = ids.size();
    const int minimum = cfg.design_kind == "bbd" ? 3 : 2;
    if (count < minimum) {
        return apply_error(QStringLiteral("因素不足"),
                           QStringLiteral("请提供至少 %1 个因素 ID。").arg(minimum),
                           QStringLiteral("factor_ids"));
    }
    if (lows.size() != count || highs.size() != count || names.size() > count
        || units.size() > count || centers.size() > count) {
        return apply_error(QStringLiteral("因素设置无效"),
                           QStringLiteral("请按因素 ID 顺序填写各列，每个因素须有一对低、高水平。"));
    }
    for (qsizetype i = 0; i < count; ++i) {
        const auto id = ids[i].trimmed();
        if (id.isEmpty() || std::find(cfg.factor_ids.begin(), cfg.factor_ids.end(),
                                     id.toStdString()) != cfg.factor_ids.end()) {
            return apply_error(QStringLiteral("因素设置无效"),
                               QStringLiteral("因素 ID 不能为空或重复。"), QStringLiteral("factor_ids"));
        }
        bool low_ok = false;
        bool high_ok = false;
        const double low = lows[i].trimmed().toDouble(&low_ok);
        const double high = highs[i].trimmed().toDouble(&high_ok);
        if (!low_ok || !high_ok || !std::isfinite(low) || !std::isfinite(high) || low >= high) {
            return apply_error(QStringLiteral("水平无效"),
                               QStringLiteral("因素 %1 需要两个数值，且低水平应小于高水平。").arg(id),
                               !low_ok ? QStringLiteral("low") : QStringLiteral("high"));
        }
        const auto name = names.value(i).trimmed();
        cfg.factor_ids.push_back(id.toStdString());
        cfg.factor_names.push_back((name.isEmpty() ? id : name).toStdString());
        cfg.factor_units.push_back(units.value(i).trimmed().toStdString());
        cfg.low_levels.push_back(low);
        cfg.high_levels.push_back(high);
        if (!centers.isEmpty()) {
            const auto text = centers.value(i).trimmed();
            bool ok = true;
            const double center = text.isEmpty() ? 0.5 * low + 0.5 * high : text.toDouble(&ok);
            if (!ok || !std::isfinite(center) || center <= low || center >= high) {
                return apply_error(QStringLiteral("中心无效"),
                                   QStringLiteral("因素 %1 的中心须介于低、高水平之间。").arg(id),
                                   QStringLiteral("centers"));
            }
            cfg.centers.push_back(center);
        }
    }
    if (!read_optional_count(intent, "centers_n", cfg.center_point_count)) {
        return invalid_count_error(QStringLiteral("中心点数"), QStringLiteral("centers_n"));
    }
    return {};
}

static InputSpec arima_periods_input()
{
    InputSpec spec{QStringLiteral("periods"), QStringLiteral("预测期数"), QStringLiteral("3")};
    spec.maximum = datalab::domain::statistics::kMaxArimaReportPeriods;
    spec.help = QStringLiteral("单次预测 1 到 %1 期。").arg(*spec.maximum);
    return spec;
}

static InputSpec local_choice_input(
    QString input_id,
    QString input_label,
    QString default_value,
    std::vector<std::pair<QString, QString>> choices)
{
    InputSpec spec{std::move(input_id), std::move(input_label), std::move(default_value)};
    spec.kind = InputKind::choice;
    spec.choices = std::move(choices);
    return spec;
}

const std::vector<AnalysisCommand>& all()
{
    static const std::vector<AnalysisCommand> commands = {
        // ------------------------------------------------------------ 统计
        {
            QStringLiteral("descriptive"),
            QStringLiteral("显示描述性统计"),
            QStringLiteral("显示描述性统计"),
            QStringLiteral("统计"),
            QStringLiteral("descriptive"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), true, false},
             {QStringLiteral("by"), QStringLiteral("By 变量"), false, true}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "显示描述性统计";
                c.chart_type = "descriptive";
                for (const int index : d.role_indices("variables")) {
                    c.variable_columns.push_back(static_cast<std::size_t>(index));
                }
                if (d.first_role_index("by") >= 0) {
                    c.by_column = static_cast<std::size_t>(
                        d.first_role_index("by"));
                }
                if (c.variable_columns.empty()) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请从左侧选择至少一列到“变量”。"));
                }
                return {};
            },
            AnalysisService::descriptive,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("normality_test"),
            QStringLiteral("正态性检验"),
            QStringLiteral("正态性检验"),
            QStringLiteral("统计"),
            QStringLiteral("normality_test"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                           QStringLiteral("normality_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.analysis_name = "正态性检验";
                c.chart_type = "normality_test";
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                if (auto err = assign_catalog_enum(
                        c.inference.normality_method,
                        QStringLiteral("normality_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::normality_test,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("outlier_test"),
            QStringLiteral("异常值检验"),
            QStringLiteral("异常值检验"),
            QStringLiteral("统计"),
            QStringLiteral("outlier_test"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                           QStringLiteral("outlier_method")),
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.analysis_name = "异常值检验";
                c.chart_type = "outlier_test";
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                if (auto err = assign_catalog_enum(
                        c.inference.outlier_method,
                        QStringLiteral("outlier_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"), true)) {
                    return *err;
                }
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                return {};
            },
            AnalysisService::outlier_test,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("correlation"),
            QStringLiteral("相关分析"),
            QStringLiteral("相关分析"),
            QStringLiteral("统计"),
            QStringLiteral("correlation"),
            true, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（至少两列）"), true, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                           QStringLiteral("correlation_method")),
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             catalog_input(QStringLiteral("partial"), QStringLiteral("偏相关"),
                           QStringLiteral("yes_no_choice"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择至少两列数值变量。"));
                }
                c.analysis_name = "相关分析";
                c.chart_type = "correlation";
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (auto err = assign_catalog_enum(
                        c.inference.correlation_method,
                        QStringLiteral("correlation_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                const double confidence = d.line_number("confidence").value_or(95.0);
                c.inference.confidence_level = confidence > 1.0 ? confidence / 100.0 : confidence;
                std::string partial;
                if (auto err = assign_catalog_enum(
                        partial,
                        QStringLiteral("yes_no_choice"),
                        d.line_text("partial"),
                        QStringLiteral("partial"),
                        QStringLiteral("偏相关"),
                        true)) {
                    return *err;
                }
                c.inference.compute_partial_correlation = partial == "yes";
                return {};
            },
            AnalysisService::correlation,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("one_sample_t"),
            QStringLiteral("单样本 t 检验"),
            QStringLiteral("单样本 t 检验"),
            QStringLiteral("统计"),
            QStringLiteral("one_sample_t"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("hypothesis_mean"), QStringLiteral("假设均值"), QStringLiteral("例如 10")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                const auto hypothesis = d.line_number("hypothesis_mean");
                if (column < 0 || !hypothesis.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量列并输入假设均值。"));
                }
                c.analysis_name = "单样本 t 检验";
                c.chart_type = "one_sample_t";
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                c.inference.hypothesis_mean = hypothesis;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                return {};
            },
            AnalysisService::one_sample_t,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("one_sample_z"),
            QStringLiteral("单样本 Z 检验"),
            QStringLiteral("单样本 Z 检验"),
            QStringLiteral("统计"),
            QStringLiteral("one_sample_z"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("hypothesis_mean"), QStringLiteral("假设均值"), QStringLiteral("例如 10")},
             {QStringLiteral("known_sigma"), QStringLiteral("已知标准差 σ"), QStringLiteral("例如 1.5")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                const auto hypothesis = d.line_number("hypothesis_mean");
                const auto known_sigma = d.line_number("known_sigma");
                if (column < 0 || !hypothesis.has_value() || !known_sigma.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量列并输入假设均值与已知标准差。"));
                }
                if (!(*known_sigma > 0.0)) {
                    return apply_error(QStringLiteral("标准差无效"),
                                       QStringLiteral("已知标准差必须为正。"));
                }
                c.analysis_name = "单样本 Z 检验";
                c.chart_type = "one_sample_z";
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                c.inference.hypothesis_mean = hypothesis;
                c.inference.known_sigma = known_sigma;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                return {};
            },
            AnalysisService::one_sample_z,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("one_proportion"),
            QStringLiteral("单比例检验"),
            QStringLiteral("单比例检验"),
            QStringLiteral("统计"),
            QStringLiteral("one_proportion"),
            false, true,
            {{QStringLiteral("events"), QStringLiteral("事件数"), false, false},
             {QStringLiteral("trials"), QStringLiteral("试验数"), false, false}},
            {{QStringLiteral("hypothesis_mean"), QStringLiteral("假设比例"), QStringLiteral("例如 0.5")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input(),
             catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                            QStringLiteral("proportion_ci_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int events = d.first_role_index("events");
                const int trials = d.first_role_index("trials");
                const auto hypothesis = d.line_number("hypothesis_mean");
                if (events < 0 || trials < 0 || !hypothesis.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择事件列、试验列并输入假设比例。"));
                }
                if (*hypothesis <= 0.0 || *hypothesis >= 1.0) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("假设比例必须位于 0 和 1 之间。"));
                }
                c.analysis_name = "单比例检验";
                c.chart_type = "one_proportion";
                c.inference.first_events_column = static_cast<std::size_t>(events);
                c.inference.first_trials_column = static_cast<std::size_t>(trials);
                c.inference.hypothesis_mean = hypothesis;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                if (auto err = assign_catalog_enum(
                        c.inference.proportion_method,
                        QStringLiteral("proportion_ci_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::one_proportion,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("one_poisson_rate"),
            QStringLiteral("单样本泊松率"),
            QStringLiteral("单样本泊松率检验"),
            QStringLiteral("统计"),
            QStringLiteral("one_poisson_rate"),
            false, true,
            {{QStringLiteral("defects"), QStringLiteral("缺陷数"), false, false},
             {QStringLiteral("length"), QStringLiteral("观测长度（列）"), false, true}},
            {{QStringLiteral("inspected_constant"), QStringLiteral("观测长度（常数）"), QString()},
             {QStringLiteral("hypothesis_mean"), QStringLiteral("假设发生率"), QStringLiteral("例如 0.5")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input(),
             catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                            QStringLiteral("poisson_rate_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int defects = d.first_role_index("defects");
                const int length = d.first_role_index("length");
                const auto hypothesis = d.line_number("hypothesis_mean");
                if (defects < 0 || !hypothesis.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择缺陷列并输入假设发生率。"));
                }
                if (*hypothesis <= 0.0) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("假设发生率必须大于 0。"));
                }
                if (length < 0 && !d.line_int("inspected_constant").has_value()) {
                    return apply_error(QStringLiteral("未指定观测长度"),
                                       QStringLiteral("请选择观测长度列或输入观测长度常数。"));
                }
                c.analysis_name = "单样本泊松率";
                c.chart_type = "one_poisson_rate";
                c.inference.first_events_column = static_cast<std::size_t>(defects);
                if (length >= 0) {
                    c.inference.first_trials_column = static_cast<std::size_t>(length);
                }
                if (d.line_int("inspected_constant").has_value()) {
                    c.inspected_constant = static_cast<std::size_t>(
                        *d.line_int("inspected_constant"));
                }
                c.inference.hypothesis_mean = hypothesis;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                if (auto err = assign_catalog_enum(
                        c.inference.proportion_method,
                        QStringLiteral("poisson_rate_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::one_poisson_rate,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("two_poisson_rate"),
            QStringLiteral("双样本泊松率"),
            QStringLiteral("双样本泊松率检验"),
            QStringLiteral("统计"),
            QStringLiteral("two_poisson_rate"),
            false, true,
            {{QStringLiteral("first_events"), QStringLiteral("第一组缺陷数"), false, false},
             {QStringLiteral("first_trials"), QStringLiteral("第一组观测长度"), false, false},
             {QStringLiteral("second_events"), QStringLiteral("第二组缺陷数"), false, false},
             {QStringLiteral("second_trials"), QStringLiteral("第二组观测长度"), false, false}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input(),
             catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                            QStringLiteral("poisson_rate_method")),
             catalog_input(QStringLiteral("comparison"), QStringLiteral("比较量"),
                            QStringLiteral("two_poisson_comparison"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int first_events = d.first_role_index("first_events");
                const int first_trials = d.first_role_index("first_trials");
                const int second_events = d.first_role_index("second_events");
                const int second_trials = d.first_role_index("second_trials");
                if (first_events < 0 || first_trials < 0 || second_events < 0 || second_trials < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择两组缺陷数和观测长度列。"));
                }
                c.analysis_name = "双样本泊松率";
                c.chart_type = "two_poisson_rate";
                c.inference.first_events_column = static_cast<std::size_t>(first_events);
                c.inference.first_trials_column = static_cast<std::size_t>(first_trials);
                c.inference.second_events_column = static_cast<std::size_t>(second_events);
                c.inference.second_trials_column = static_cast<std::size_t>(second_trials);
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                if (auto err = assign_catalog_enum(
                        c.inference.proportion_method,
                        QStringLiteral("poisson_rate_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                if (auto err = assign_catalog_enum(
                        c.inference.rate_comparison,
                        QStringLiteral("two_poisson_comparison"),
                        d.line_text("comparison"),
                        QStringLiteral("comparison"),
                        QStringLiteral("比较量"), true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::two_poisson_rate,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("two_sample_t"),
            QStringLiteral("双样本 t 检验"),
            QStringLiteral("双样本 t 检验"),
            QStringLiteral("统计"),
            QStringLiteral("two_sample_t"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("两列独立样本"), true, false}},
            {catalog_input(QStringLiteral("variance"), QStringLiteral("方差方法"),
                           QStringLiteral("two_sample_t_method")),
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() != 2) {
                    return apply_error(QStringLiteral("变量数量错误"),
                                       QStringLiteral("请选择正好两列独立样本变量。"));
                }
                c.analysis_name = "双样本 t 检验";
                c.chart_type = "two_sample_t";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]), static_cast<std::size_t>(columns[1])};
                if (auto err = assign_catalog_enum(
                        c.inference.variance_method,
                        QStringLiteral("two_sample_t_method"),
                        d.line_text("variance"),
                        QStringLiteral("variance"),
                        QStringLiteral("方差方法"))) {
                    return *err;
                }
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                return {};
            },
            AnalysisService::two_sample_t,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("one_sample_equivalence"),
            QStringLiteral("单样本等价性检验"),
            QStringLiteral("单样本等价性检验"),
            QStringLiteral("统计"),
            QStringLiteral("equivalence_t"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("hypothesis_mean"), QStringLiteral("目标值"), QStringLiteral("0")},
             {QStringLiteral("lower"), QStringLiteral("等价下限"), QStringLiteral("例如 -1")},
             {QStringLiteral("upper"), QStringLiteral("等价上限"), QStringLiteral("例如 1")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                const auto lower = d.line_number("lower");
                const auto upper = d.line_number("upper");
                if (column < 0 || !lower.has_value() || !upper.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量列并输入等价下限与上限。"));
                }
                if (!(*lower < *upper)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("等价下限必须小于上限。"));
                }
                c.analysis_name = "单样本等价性检验";
                c.chart_type = "one_sample_equivalence";
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                c.inference.hypothesis_mean = d.line_number("hypothesis_mean").value_or(0.0);
                c.inference.equivalence_lower = lower;
                c.inference.equivalence_upper = upper;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                return {};
            },
            AnalysisService::one_sample_equivalence,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("two_sample_equivalence"),
            QStringLiteral("双样本等价性检验"),
            QStringLiteral("双样本等价性检验"),
            QStringLiteral("统计"),
            QStringLiteral("equivalence_t"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("两列独立样本"), true, false}},
            {{QStringLiteral("lower"), QStringLiteral("等价下限"), QStringLiteral("例如 -1")},
             {QStringLiteral("upper"), QStringLiteral("等价上限"), QStringLiteral("例如 1")},
             {catalog_input(QStringLiteral("variance"), QStringLiteral("方差方法"),
                            QStringLiteral("two_sample_t_method"))},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                const auto lower = d.line_number("lower");
                const auto upper = d.line_number("upper");
                if (columns.size() != 2 || !lower.has_value() || !upper.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择两列独立样本并输入等价下限与上限。"));
                }
                if (!(*lower < *upper)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("等价下限必须小于上限。"));
                }
                c.analysis_name = "双样本等价性检验";
                c.chart_type = "two_sample_equivalence";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]), static_cast<std::size_t>(columns[1])};
                c.inference.equivalence_lower = lower;
                c.inference.equivalence_upper = upper;
                if (auto err = assign_catalog_enum(
                        c.inference.variance_method,
                        QStringLiteral("two_sample_t_method"),
                        d.line_text("variance"),
                        QStringLiteral("variance"),
                        QStringLiteral("方差方法"))) {
                    return *err;
                }
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                return {};
            },
            AnalysisService::two_sample_equivalence,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("two_sample_equivalence_ratio"),
            QStringLiteral("双样本均值比等价性检验"),
            QStringLiteral("双样本均值比等价性检验"),
            QStringLiteral("统计"),
            QStringLiteral("equivalence_t"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("检验列 + 参考列"), true, false}},
            {{QStringLiteral("lower"), QStringLiteral("比值等价下限"), QStringLiteral("例如 0.8")},
             {QStringLiteral("upper"), QStringLiteral("比值等价上限"), QStringLiteral("例如 1.25")},
             {catalog_input(QStringLiteral("variance"), QStringLiteral("方差方法"),
                            QStringLiteral("two_sample_t_method"))},
             {catalog_input(QStringLiteral("transform"), QStringLiteral("变换"),
                            QStringLiteral("equivalence_transform"))},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                const auto lower = d.line_number("lower");
                const auto upper = d.line_number("upper");
                if (columns.size() != 2 || !lower.has_value() || !upper.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择检验列与参考列，并输入比值等价下限与上限。"));
                }
                if (!(*lower > 0.0) || !(*lower < *upper)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("比值等价下限必须大于 0 且小于上限。"));
                }
                c.analysis_name = "双样本均值比等价性检验";
                c.chart_type = "two_sample_equivalence_ratio";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]), static_cast<std::size_t>(columns[1])};
                c.inference.equivalence_lower = lower;
                c.inference.equivalence_upper = upper;
                if (auto err = assign_catalog_enum(
                        c.inference.variance_method,
                        QStringLiteral("two_sample_t_method"),
                        d.line_text("variance"),
                        QStringLiteral("variance"),
                        QStringLiteral("方差方法"))) {
                    return *err;
                }
                if (auto err = assign_catalog_enum(
                        c.inference.equivalence_ratio_transform,
                        QStringLiteral("equivalence_transform"),
                        d.line_text("transform"),
                        QStringLiteral("transform"),
                        QStringLiteral("变换"))) {
                    return *err;
                }
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                return {};
            },
            AnalysisService::two_sample_equivalence_ratio,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("paired_equivalence"),
            QStringLiteral("配对等价性检验"),
            QStringLiteral("配对等价性检验"),
            QStringLiteral("统计"),
            QStringLiteral("equivalence_t"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("两列配对样本"), true, false}},
            {{QStringLiteral("lower"), QStringLiteral("等价下限"), QStringLiteral("例如 -1")},
             {QStringLiteral("upper"), QStringLiteral("等价上限"), QStringLiteral("例如 1")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                const auto lower = d.line_number("lower");
                const auto upper = d.line_number("upper");
                if (columns.size() != 2 || !lower.has_value() || !upper.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择两列配对样本并输入等价下限与上限。"));
                }
                if (!(*lower < *upper)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("等价下限必须小于上限。"));
                }
                c.analysis_name = "配对等价性检验";
                c.chart_type = "paired_equivalence";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]), static_cast<std::size_t>(columns[1])};
                c.inference.equivalence_lower = lower;
                c.inference.equivalence_upper = upper;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                return {};
            },
            AnalysisService::paired_equivalence,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("one_proportion_equivalence"),
            QStringLiteral("单比例等价性检验"),
            QStringLiteral("单比例等价性检验"),
            QStringLiteral("统计"),
            QStringLiteral("equivalence_t"),
            false, true,
            {{QStringLiteral("events"), QStringLiteral("事件数"), false, false},
             {QStringLiteral("trials"), QStringLiteral("试验数"), false, false}},
            {{QStringLiteral("hypothesis_mean"), QStringLiteral("目标比例"), QStringLiteral("例如 0.5")},
             {QStringLiteral("lower"), QStringLiteral("等价下限"), QStringLiteral("例如 -0.05")},
             {QStringLiteral("upper"), QStringLiteral("等价上限"), QStringLiteral("例如 0.05")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int events = d.first_role_index("events");
                const int trials = d.first_role_index("trials");
                const auto hypothesis = d.line_number("hypothesis_mean");
                const auto lower = d.line_number("lower");
                const auto upper = d.line_number("upper");
                if (events < 0 || trials < 0 || !hypothesis.has_value()
                    || !lower.has_value() || !upper.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择事件/试验列，并输入目标比例与等价界限。"));
                }
                if (!(*lower < *upper)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("等价下限必须小于上限。"));
                }
                if (!(*hypothesis >= 0.0 && *hypothesis <= 1.0)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("目标比例必须在 0 与 1 之间。"));
                }
                c.analysis_name = "单比例等价性检验";
                c.chart_type = "one_proportion_equivalence";
                c.inference.first_events_column = static_cast<std::size_t>(events);
                c.inference.first_trials_column = static_cast<std::size_t>(trials);
                c.inference.hypothesis_mean = hypothesis;
                c.inference.equivalence_lower = lower;
                c.inference.equivalence_upper = upper;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                return {};
            },
            AnalysisService::one_proportion_equivalence,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("two_proportion_equivalence"),
            QStringLiteral("两比例等价性检验"),
            QStringLiteral("两比例等价性检验"),
            QStringLiteral("统计"),
            QStringLiteral("equivalence_t"),
            false, true,
            {{QStringLiteral("first_events"), QStringLiteral("第一组事件数"), false, false},
             {QStringLiteral("first_trials"), QStringLiteral("第一组试验数"), false, false},
             {QStringLiteral("second_events"), QStringLiteral("第二组事件数"), false, false},
             {QStringLiteral("second_trials"), QStringLiteral("第二组试验数"), false, false}},
            {{QStringLiteral("lower"), QStringLiteral("等价下限"), QStringLiteral("例如 -0.05")},
             {QStringLiteral("upper"), QStringLiteral("等价上限"), QStringLiteral("例如 0.05")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int first_events = d.first_role_index("first_events");
                const int first_trials = d.first_role_index("first_trials");
                const int second_events = d.first_role_index("second_events");
                const int second_trials = d.first_role_index("second_trials");
                const auto lower = d.line_number("lower");
                const auto upper = d.line_number("upper");
                if (first_events < 0 || first_trials < 0 || second_events < 0
                    || second_trials < 0 || !lower.has_value() || !upper.has_value()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择两组事件/试验列并输入等价界限。"));
                }
                if (!(*lower < *upper)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("等价下限必须小于上限。"));
                }
                c.analysis_name = "两比例等价性检验";
                c.chart_type = "two_proportion_equivalence";
                c.inference.first_events_column = static_cast<std::size_t>(first_events);
                c.inference.first_trials_column = static_cast<std::size_t>(first_trials);
                c.inference.second_events_column = static_cast<std::size_t>(second_events);
                c.inference.second_trials_column = static_cast<std::size_t>(second_trials);
                c.inference.equivalence_lower = lower;
                c.inference.equivalence_upper = upper;
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                if (c.inference.confidence_level > 1.0) {
                    c.inference.confidence_level /= 100.0;
                }
                return {};
            },
            AnalysisService::two_proportion_equivalence,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("one_way_anova"),
            QStringLiteral("单因素 ANOVA"),
            QStringLiteral("单因素 ANOVA"),
            QStringLiteral("统计"),
            QStringLiteral("one_way_anova"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应变量"), false, false},
             {QStringLiteral("factor"), QStringLiteral("因子/分组列"), false, false}},
            {one_way_method_input(),
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                const int factor = d.first_role_index("factor");
                if (response < 0 || factor < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择响应变量和因子/分组列。"));
                }
                if (response == factor) {
                    return apply_error(QStringLiteral("分组列无效"),
                                       QStringLiteral("响应变量和分组列必须不同。"),
                                       QStringLiteral("factor"));
                }
                const auto method = normalize(d.line_text("one_way_method"));
                if (!method.empty() && method != "classic" && method != "welch"
                    && method != "welch_games_howell") {
                    return apply_error(QStringLiteral("分析方法无效"),
                                       QStringLiteral("请重新选择单因素分析方法。"),
                                       QStringLiteral("one_way_method"));
                }
                c.inference.one_way_method = method.empty() ? "classic" : method;
                const auto percent = d.line_text("confidence").empty()
                    ? std::optional<double>(95.0) : d.line_number("confidence");
                if (!percent || !(*percent > 0.0 && *percent < 100.0)) {
                    return apply_error(QStringLiteral("置信水平无效"),
                                       QStringLiteral("请输入大于 0 且小于 100 的百分数。"),
                                       QStringLiteral("confidence"));
                }
                c.inference.confidence_level = *percent / 100.0;
                c.analysis_name = "单因素 ANOVA";
                c.chart_type = "one_way_anova";
                c.variable_columns.push_back(static_cast<std::size_t>(response));
                c.selection.measurement_column = static_cast<std::size_t>(response);
                c.by_column = static_cast<std::size_t>(factor);
                return {};
            },
            AnalysisService::one_way_anova,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("paired_t"),
            QStringLiteral("配对 t 检验"),
            QStringLiteral("配对 t 检验"),
            QStringLiteral("统计"),
            QStringLiteral("paired_t"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("配对变量（两列）"), true, false}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             hypothesis_alternative_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() != 2) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("配对 t 检验必须选择恰好两列。"));
                }
                c.analysis_name = "配对 t 检验";
                c.chart_type = "paired_t";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]), static_cast<std::size_t>(columns[1])};
                const auto confidence = d.line_number("confidence");
                if (confidence.has_value()) {
                    c.inference.confidence_level = *confidence > 1.0 ? *confidence / 100.0 : *confidence;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                return {};
            },
            AnalysisService::paired_t,
            QStringLiteral("基础统计")},
        {
            QStringLiteral("regression"),
            QStringLiteral("线性回归"),
            QStringLiteral("线性回归"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（第一列响应，其余为预测变量）"),
              true, false}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() < 2) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("回归至少需要一列响应变量和一列预测变量。"));
                }
                c.analysis_name = "线性回归";
                c.chart_type = "regression";
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                const auto confidence = d.line_number("confidence");
                if (confidence.has_value()) {
                    c.inference.confidence_level = *confidence > 1.0 ? *confidence / 100.0 : *confidence;
                }
                return {};
            },
            AnalysisService::regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("two_proportions"),
            QStringLiteral("两比例检验"),
            QStringLiteral("两比例检验"),
            QStringLiteral("统计"),
            QStringLiteral("two_proportions"),
            false, true,
            {{QStringLiteral("first_events"), QStringLiteral("第一组事件数"), false, false},
             {QStringLiteral("first_trials"), QStringLiteral("第一组试验数"), false, false},
             {QStringLiteral("second_events"), QStringLiteral("第二组事件数"), false, false},
             {QStringLiteral("second_trials"), QStringLiteral("第二组试验数"), false, false}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                            QStringLiteral("two_proportion_ci_method")),
             hypothesis_alternative_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int first_events = d.first_role_index("first_events");
                const int first_trials = d.first_role_index("first_trials");
                const int second_events = d.first_role_index("second_events");
                const int second_trials = d.first_role_index("second_trials");
                if (first_events < 0 || first_trials < 0 || second_events < 0 || second_trials < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择四个计数列。"));
                }
                c.analysis_name = "两比例检验";
                c.chart_type = "two_proportions";
                c.inference.first_events_column = static_cast<std::size_t>(first_events);
                c.inference.first_trials_column = static_cast<std::size_t>(first_trials);
                c.inference.second_events_column = static_cast<std::size_t>(second_events);
                c.inference.second_trials_column = static_cast<std::size_t>(second_trials);
                const auto confidence = d.line_number("confidence");
                if (confidence.has_value()) {
                    c.inference.confidence_level = *confidence > 1.0 ? *confidence / 100.0 : *confidence;
                }
                if (auto err = assign_catalog_enum(
                        c.inference.proportion_method,
                        QStringLiteral("two_proportion_ci_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                return {};
            },
            AnalysisService::two_proportions,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("chi_square"),
            QStringLiteral("列联表卡方"),
            QStringLiteral("列联表卡方"),
            QStringLiteral("统计"),
            QStringLiteral("chi_square"),
            false, true,
            {{QStringLiteral("row_category"), QStringLiteral("行分类列"), false, false},
             {QStringLiteral("column_category"), QStringLiteral("列分类列"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int row = d.first_role_index("row_category");
                const int column = d.first_role_index("column_category");
                if (row < 0 || column < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择行分类列和列分类列。"));
                }
                c.analysis_name = "列联表卡方";
                c.chart_type = "chi_square";
                c.inference.row_category_column = static_cast<std::size_t>(row);
                c.inference.column_category_column = static_cast<std::size_t>(column);
                return {};
            },
            AnalysisService::chi_square,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("cross_tabulation"),
            QStringLiteral("交叉表"),
            QStringLiteral("交叉表 / Tally"),
            QStringLiteral("统计"),
            QStringLiteral("chi_square"),
            false, true,
            {{QStringLiteral("row_category"), QStringLiteral("行分类列"), false, false},
             {QStringLiteral("column_category"), QStringLiteral("列分类列"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int row = d.first_role_index("row_category");
                const int column = d.first_role_index("column_category");
                if (row < 0 || column < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择行分类列和列分类列。"));
                }
                c.analysis_name = "交叉表";
                c.chart_type = "cross_tabulation";
                c.inference.row_category_column = static_cast<std::size_t>(row);
                c.inference.column_category_column = static_cast<std::size_t>(column);
                return {};
            },
            AnalysisService::cross_tabulation,
            QStringLiteral("表格")},
        {
            QStringLiteral("chi_square_gof"),
            QStringLiteral("卡方拟合优度"),
            QStringLiteral("卡方拟合优度"),
            QStringLiteral("统计"),
            QStringLiteral("chi_square"),
            false, true,
            {{QStringLiteral("category"), QStringLiteral("分类列"), false, false}},
            {{QStringLiteral("expected_proportions"), QStringLiteral("期望比例（逗号，可选）"),
              QStringLiteral("留空则等比例")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("category");
                if (column < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择分类列。"));
                }
                c.analysis_name = "卡方拟合优度";
                c.chart_type = "chi_square_gof";
                c.inference.gof_category_column = static_cast<std::size_t>(column);
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.inference.expected_proportions = normalize(d.line_text("expected_proportions"));
                return {};
            },
            AnalysisService::chi_square_gof,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("poisson_gof"),
            QStringLiteral("泊松拟合优度"),
            QStringLiteral("泊松拟合优度"),
            QStringLiteral("统计"),
            QStringLiteral("chi_square"),
            false, true,
            {{QStringLiteral("counts"), QStringLiteral("计数列（非负整数）"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("counts");
                if (column < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择一列非负整数计数。"));
                }
                c.analysis_name = "泊松拟合优度";
                c.chart_type = "poisson_gof";
                c.variable_columns = {static_cast<std::size_t>(column)};
                return {};
            },
            AnalysisService::poisson_gof,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("anom"),
            QStringLiteral("均值分析 (ANOM)"),
            QStringLiteral("均值分析 (ANOM)"),
            QStringLiteral("统计"),
            QStringLiteral("one_way_anova"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应变量"), false, false},
             {QStringLiteral("factor"), QStringLiteral("因子/分组列"), false, false}},
            {{QStringLiteral("alpha"), QStringLiteral("族误差率 α"), QStringLiteral("0.05")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                const int factor = d.first_role_index("factor");
                if (response < 0 || factor < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择响应变量和因子/分组列。"));
                }
                c.analysis_name = "均值分析 (ANOM)";
                c.chart_type = "anom";
                c.variable_columns.push_back(static_cast<std::size_t>(response));
                c.selection.measurement_column = static_cast<std::size_t>(response);
                c.by_column = static_cast<std::size_t>(factor);
                c.inference.anom_alpha = d.line_number("alpha").value_or(0.05);
                if (c.inference.anom_alpha <= 0.0 || c.inference.anom_alpha >= 1.0) {
                    return apply_error(QStringLiteral("α 无效"),
                                       QStringLiteral("α 必须在 (0, 1) 内。"));
                }
                return {};
            },
            AnalysisService::anom,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("anom_attribute"),
            QStringLiteral("属性 ANOM（二项/泊松）"),
            QStringLiteral("Attribute ANOM (Binomial/Poisson)"),
            QStringLiteral("统计"),
            QStringLiteral("one_way_anova"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应列"), false, false},
             {QStringLiteral("factor"), QStringLiteral("因子/分组列"), true, false},
             {QStringLiteral("sample_size"), QStringLiteral("样本量列"), true, false}},
            {catalog_input(QStringLiteral("distribution"), QStringLiteral("分布"),
                           QStringLiteral("anom_attribute_distribution")),
             {QStringLiteral("inspected_constant"), QStringLiteral("常数检验数"), QString()},
             {QStringLiteral("alpha"), QStringLiteral("族误差率 α"), QStringLiteral("0.05")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.analysis_name = "属性 ANOM（二项/泊松）";
                c.chart_type = "anom_attribute";
                c.anom_attribute.response_column = static_cast<std::size_t>(response);
                c.variable_columns.push_back(static_cast<std::size_t>(response));
                const int factor = d.first_role_index("factor");
                if (factor >= 0) {
                    c.anom_attribute.factor_column = static_cast<std::size_t>(factor);
                    c.by_column = static_cast<std::size_t>(factor);
                }
                if (auto err = assign_catalog_enum(
                        c.anom_attribute.distribution,
                        QStringLiteral("anom_attribute_distribution"),
                        d.line_text("distribution"),
                        QStringLiteral("distribution"),
                        QStringLiteral("分布"))) {
                    return *err;
                }
                if (c.anom_attribute.distribution == "binomial") {
                    const int sample_size = d.first_role_index("sample_size");
                    if (sample_size >= 0) {
                        c.anom_attribute.sample_size_column = static_cast<std::size_t>(sample_size);
                    } else if (d.line_int("inspected_constant").has_value()) {
                        c.anom_attribute.inspected_constant = static_cast<std::size_t>(
                            *d.line_int("inspected_constant"));
                    } else {
                        return apply_error(QStringLiteral("样本量缺失"),
                                           QStringLiteral("二项 ANOM 需要样本量列或常数检验数。"));
                    }
                }
                c.anom_attribute.alpha = d.line_number("alpha").value_or(0.05);
                if (c.anom_attribute.alpha <= 0.0 || c.anom_attribute.alpha >= 1.0) {
                    return apply_error(QStringLiteral("α 无效"),
                                       QStringLiteral("α 必须在 (0, 1) 内。"));
                }
                return {};
            },
            AnalysisService::anom_attribute,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("mann_whitney"),
            QStringLiteral("Mann-Whitney 检验"),
            QStringLiteral("Mann-Whitney 检验"),
            QStringLiteral("统计"),
            QStringLiteral("mann_whitney"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("两列独立样本"), true, false}},
            {hypothesis_alternative_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() != 2) {
                    return apply_error(QStringLiteral("变量数量错误"),
                                       QStringLiteral("请选择正好两列独立样本。"));
                }
                c.analysis_name = "Mann-Whitney 检验";
                c.chart_type = "mann_whitney";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]), static_cast<std::size_t>(columns[1])};
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                return {};
            },
            AnalysisService::mann_whitney,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("wilcoxon_signed_rank"),
            QStringLiteral("Wilcoxon 符号秩检验"),
            QStringLiteral("Wilcoxon 符号秩检验"),
            QStringLiteral("统计"),
            QStringLiteral("wilcoxon_signed_rank"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("一列或两列配对"), true, false}},
            {{QStringLiteral("hypothesized_median"), QStringLiteral("假设中位数 η0"),
              QStringLiteral("单样本默认 0；配对忽略")},
             hypothesis_alternative_input(),
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"),
              QStringLiteral("Walsh CI，默认 95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.empty() || columns.size() > 2) {
                    return apply_error(QStringLiteral("变量数量错误"),
                                       QStringLiteral("请选择一列（相对 η0）或两列配对样本。"));
                }
                c.analysis_name = "Wilcoxon 符号秩检验";
                c.chart_type = "wilcoxon_signed_rank";
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                c.inference.hypothesis_mean =
                    d.line_number("hypothesized_median").value_or(0.0);
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                return {};
            },
            AnalysisService::wilcoxon_signed_rank,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("sign_test"),
            QStringLiteral("符号检验"),
            QStringLiteral("符号检验"),
            QStringLiteral("统计"),
            QStringLiteral("sign_test"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("一列或两列配对"), true, false}},
            {{QStringLiteral("hypothesized_median"), QStringLiteral("假设中位数 η0"),
              QStringLiteral("单样本默认 0；配对忽略")},
             hypothesis_alternative_input(),
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"),
              QStringLiteral("中位数 CI，默认 95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.empty() || columns.size() > 2) {
                    return apply_error(QStringLiteral("变量数量错误"),
                                       QStringLiteral("请选择一列（单样本）或两列（配对）。"));
                }
                c.analysis_name = "符号检验";
                c.chart_type = "sign_test";
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                c.inference.hypothesis_mean =
                    d.line_number("hypothesized_median").value_or(0.0);
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                return {};
            },
            AnalysisService::sign_test,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("runs_test"),
            QStringLiteral("游程检验"),
            QStringLiteral("游程检验"),
            QStringLiteral("统计"),
            QStringLiteral("wilcoxon_signed_rank"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("数值序列（一列）"), false, false}},
            {{catalog_input(QStringLiteral("runs_criterion"), QStringLiteral("比较准则"),
                             QStringLiteral("runs_criterion"))},
             {QStringLiteral("criterion_value"), QStringLiteral("常数 K（criterion=value）"),
              QStringLiteral("仅 value 时使用")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择一列数值序列。"));
                }
                c.analysis_name = "游程检验";
                c.chart_type = "runs_test";
                c.variable_columns = {static_cast<std::size_t>(column)};
                if (auto err = assign_catalog_enum(
                        c.inference.runs_criterion,
                        QStringLiteral("runs_criterion"),
                        d.line_text("runs_criterion"),
                        QStringLiteral("runs_criterion"),
                        QStringLiteral("比较准则"),
                        true)) {
                    return *err;
                }
                if (c.inference.runs_criterion == "value") {
                    const std::optional<double> value = d.line_number("criterion_value");
                    if (!value.has_value()) {
                        return apply_error(QStringLiteral("参数不足"),
                                           QStringLiteral("比较准则为 value 时请填写常数 K。"));
                    }
                    c.inference.hypothesis_mean = value;
                }
                return {};
            },
            AnalysisService::runs_test,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("mcnemar"),
            QStringLiteral("McNemar 检验"),
            QStringLiteral("McNemar 检验"),
            QStringLiteral("统计"),
            QStringLiteral("mcnemar"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("两列配对二元结果"), true, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() != 2) {
                    return apply_error(QStringLiteral("变量数量错误"),
                                       QStringLiteral("请选择正好两列配对二元结果。"));
                }
                c.analysis_name = "McNemar 检验";
                c.chart_type = "mcnemar";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]),
                    static_cast<std::size_t>(columns[1])};
                return {};
            },
            AnalysisService::mcnemar,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("fisher_exact"),
            QStringLiteral("Fisher 精确检验"),
            QStringLiteral("Fisher 精确检验"),
            QStringLiteral("统计"),
            QStringLiteral("chi_square"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("两列分类（2×2）"), true, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() != 2) {
                    return apply_error(QStringLiteral("变量数量错误"),
                                       QStringLiteral("请选择正好两列分类变量。"));
                }
                c.analysis_name = "Fisher 精确检验";
                c.chart_type = "fisher_exact";
                c.variable_columns = {
                    static_cast<std::size_t>(columns[0]),
                    static_cast<std::size_t>(columns[1])};
                return {};
            },
            AnalysisService::fisher_exact,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("cochran_q"),
            QStringLiteral("Cochran Q 检验"),
            QStringLiteral("Cochran Q 检验"),
            QStringLiteral("统计"),
            QStringLiteral("cochran_q"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("≥3 列配对二元"), true, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.size() < 2) {
                    return apply_error(QStringLiteral("变量数量错误"),
                                       QStringLiteral("请选择至少两列配对二元结果（计算需 k≥3）。"));
                }
                c.analysis_name = "Cochran Q 检验";
                c.chart_type = "cochran_q";
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                return {};
            },
            AnalysisService::cochran_q,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("mood_median"),
            QStringLiteral("Mood 中位数检验"),
            QStringLiteral("Mood 中位数检验"),
            QStringLiteral("统计"),
            QStringLiteral("mood_median"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("factor"), QStringLiteral("分组列"), false, false}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"),
              QStringLiteral("各组 Sign CI，默认 95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                const int factor = d.first_role_index("factor");
                if (response < 0 || factor < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量值和分组列。"));
                }
                c.analysis_name = "Mood 中位数检验";
                c.chart_type = "mood_median";
                c.variable_columns = {static_cast<std::size_t>(response)};
                c.by_column = static_cast<std::size_t>(factor);
                c.inference.confidence_level = d.line_number("confidence").value_or(95.0);
                return {};
            },
            AnalysisService::mood_median,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("kruskal_wallis"),
            QStringLiteral("Kruskal-Wallis 检验"),
            QStringLiteral("Kruskal-Wallis 检验"),
            QStringLiteral("统计"),
            QStringLiteral("kruskal_wallis"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("factor"), QStringLiteral("分组列"), false, false}},
            {catalog_input(QStringLiteral("posthoc"), QStringLiteral("多重比较"),
                           QStringLiteral("kruskal_posthoc"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                const int factor = d.first_role_index("factor");
                if (response < 0 || factor < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量值和分组列。"));
                }
                c.analysis_name = "Kruskal-Wallis 检验";
                c.chart_type = "kruskal_wallis";
                c.variable_columns = {static_cast<std::size_t>(response)};
                c.by_column = static_cast<std::size_t>(factor);
                if (auto err = assign_catalog_enum(
                        c.inference.nonparametric_posthoc,
                        QStringLiteral("kruskal_posthoc"),
                        d.line_text("posthoc"),
                        QStringLiteral("posthoc"),
                        QStringLiteral("多重比较"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::kruskal_wallis,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("friedman"),
            QStringLiteral("Friedman 检验"),
            QStringLiteral("Friedman 检验"),
            QStringLiteral("统计"),
            QStringLiteral("friedman"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("treatment"), QStringLiteral("处理"), false, false},
             {QStringLiteral("block"), QStringLiteral("区组"), false, false}},
            {catalog_input(QStringLiteral("posthoc"), QStringLiteral("多重比较"),
                           QStringLiteral("friedman_posthoc"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                const int treatment = d.first_role_index("treatment");
                const int block = d.first_role_index("block");
                if (response < 0 || treatment < 0 || block < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择响应、处理与区组列。"));
                }
                c.analysis_name = "Friedman 检验";
                c.chart_type = "friedman";
                c.variable_columns = {static_cast<std::size_t>(response)};
                c.by_column = static_cast<std::size_t>(treatment);
                c.inference.anova_factor_b_column = static_cast<std::size_t>(block);
                if (auto err = assign_catalog_enum(
                        c.inference.nonparametric_posthoc,
                        QStringLiteral("friedman_posthoc"),
                        d.line_text("posthoc"),
                        QStringLiteral("posthoc"),
                        QStringLiteral("多重比较"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::friedman,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("time_series_smoothing"),
            QStringLiteral("时间序列平滑"),
            QStringLiteral("时间序列平滑"),
            QStringLiteral("统计"),
            QStringLiteral("time_series_smoothing"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("时间序列"), false, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                           QStringLiteral("smoothing_method")),
             {QStringLiteral("alpha"), QStringLiteral("Alpha"), QStringLiteral("0.2")},
             {QStringLiteral("gamma"), QStringLiteral("Gamma（双指数）"), QStringLiteral("0.2")},
             {QStringLiteral("periods"), QStringLiteral("预测期数"), QStringLiteral("1")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_silent();
                }
                c.analysis_name = "时间序列平滑";
                c.chart_type = "time_series_smoothing";
                c.variable_columns = {static_cast<std::size_t>(column)};
                if (auto err = assign_catalog_enum(
                        c.time_series.smoothing_method,
                        QStringLiteral("smoothing_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                c.time_series.smoothing_alpha = d.line_number("alpha").value_or(0.2);
                c.time_series.smoothing_gamma = d.line_number("gamma").value_or(0.2);
                c.time_series.forecast_periods = d.line_int("periods").value_or(1);
                return {};
            },
            AnalysisService::time_series_smoothing,
            QStringLiteral("时间序列")},
        {
            QStringLiteral("arima"),
            QStringLiteral("ARIMA 基础预测"),
            QStringLiteral("ARIMA 基础预测"),
            QStringLiteral("统计"),
            QStringLiteral("arima"),
            false, true,
            {{QStringLiteral("value"), QStringLiteral("时间序列值"), false, false},
             {QStringLiteral("time"), QStringLiteral("时间列"), false, true,
              {datalab::domain::ColumnType::numeric}}},
            {local_choice_input(QStringLiteral("arima_differencing"), QStringLiteral("差分阶数 d"),
                                QStringLiteral("1"),
                                {{QStringLiteral("0"), QStringLiteral("0 · 原序列")},
                                 {QStringLiteral("1"), QStringLiteral("1 · 一阶差分")},
                                 {QStringLiteral("2"), QStringLiteral("2 · 二阶差分")}}),
             catalog_input(QStringLiteral("criterion"), QStringLiteral("选模准则"),
                           QStringLiteral("arima_selection_criterion")),
             arima_periods_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int value = d.first_role_index("value");
                if (value < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择时间序列值列。"));
                }
                c.analysis_name = "ARIMA 基础预测";
                c.chart_type = "arima";
                const int time = d.first_role_index("time");
                if (time == value) {
                    return apply_error(QStringLiteral("时间列无效"),
                                       QStringLiteral("时间列与数值列须分别选择。"),
                                       QStringLiteral("time"));
                }
                c.time_series.arima_time_column.reset();
                if (time >= 0) {
                    c.time_series.arima_time_column = static_cast<std::size_t>(time);
                }
                const int difference = d.line_text("arima_differencing").empty()
                    ? 1 : d.line_int("arima_differencing").value_or(-1);
                if (difference < 0 || difference > 2) {
                    return apply_error(QStringLiteral("差分阶数无效"),
                                       QStringLiteral("请选择 0、1 或 2。"),
                                       QStringLiteral("arima_differencing"));
                }
                c.time_series.arima_differencing = difference;
                c.time_series.arima_value_column = static_cast<std::size_t>(value);
                if (auto err = assign_catalog_enum(
                        c.time_series.arima_selection_criterion,
                        QStringLiteral("arima_selection_criterion"),
                        d.line_text("criterion"),
                        QStringLiteral("criterion"),
                        QStringLiteral("选模准则"))) {
                    return *err;
                }
                const int periods = d.line_text("periods").empty() ? 3 : d.line_int("periods").value_or(0);
                if (periods < 1 || periods > datalab::domain::statistics::kMaxArimaReportPeriods) {
                    return apply_error(QStringLiteral("预测期数无效"),
                                       arima_periods_input().help, QStringLiteral("periods"));
                }
                c.time_series.forecast_periods = periods;
                return {};
            },
            AnalysisService::arima,
            QStringLiteral("时间序列")},
        {
            QStringLiteral("two_factor_anova"),
            QStringLiteral("双因素 ANOVA"),
            QStringLiteral("双因素 ANOVA"),
            QStringLiteral("统计"),
            QStringLiteral("two_factor_anova"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应变量"), false, false},
             {QStringLiteral("factor_a"), QStringLiteral("因子 A"), false, false},
             {QStringLiteral("factor_b"), QStringLiteral("因子 B"), false, false}},
            {catalog_input(QStringLiteral("encoding"), QStringLiteral("因子编码"),
                            QStringLiteral("anova_factor_encoding"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                const int factor_a = d.first_role_index("factor_a");
                const int factor_b = d.first_role_index("factor_b");
                if (response < 0 || factor_a < 0 || factor_b < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择响应变量、因子 A 和因子 B。"));
                }
                c.analysis_name = "双因素 ANOVA";
                c.chart_type = "two_factor_anova";
                c.inference.anova_response_column = static_cast<std::size_t>(response);
                c.inference.anova_factor_a_column = static_cast<std::size_t>(factor_a);
                c.inference.anova_factor_b_column = static_cast<std::size_t>(factor_b);
                if (auto err = assign_catalog_enum(
                        c.inference.anova_factor_encoding,
                        QStringLiteral("anova_factor_encoding"),
                        d.line_text("encoding"),
                        QStringLiteral("encoding"),
                        QStringLiteral("因子编码"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::two_factor_anova,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("logistic_regression"),
            QStringLiteral("二元 Logistic 回归"),
            QStringLiteral("二元 Logistic 回归"),
            QStringLiteral("统计"),
            QStringLiteral("logistic_regression"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("二元响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("数值预测变量"), true, false}},
            {{QStringLiteral("event"), QStringLiteral("事件水平"),
              QStringLiteral("0/1 数据可留空；文本数据输入事件标签")},
             {QStringLiteral("iterations"), QStringLiteral("最大迭代次数"), QStringLiteral("100")},
             {QStringLiteral("tolerance"), QStringLiteral("收敛阈值"), QStringLiteral("1e-8")},
             catalog_input(QStringLiteral("stepwise"), QStringLiteral("逐步选择"),
                           QStringLiteral("logistic_stepwise_toggle")),
             catalog_input(QStringLiteral("stepwise_method"), QStringLiteral("逐步方法"),
                           QStringLiteral("stepwise_regression_method")),
             {QStringLiteral("stepwise_alpha_enter"), QStringLiteral("α 进入"), QStringLiteral("0.15")},
             {QStringLiteral("stepwise_alpha_remove"), QStringLiteral("α 移除"), QStringLiteral("0.15")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                const std::vector<int> predictors = d.role_indices("predictors");
                if (response < 0 || predictors.empty()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择一个二元响应列和至少一个预测变量。"));
                }
                c.analysis_name = "二元 Logistic 回归";
                c.chart_type = "logistic_regression";
                c.inference.logistic_response_column = static_cast<std::size_t>(response);
                for (const int predictor : predictors) {
                    c.inference.logistic_predictor_columns.push_back(
                        static_cast<std::size_t>(predictor));
                }
                c.inference.logistic_event_level = d.line_text("event");
                if (c.inference.logistic_event_level.empty()) {
                    c.inference.logistic_event_level = "1";
                }
                c.inference.logistic_max_iterations = d.line_int("iterations").value_or(100);
                c.inference.logistic_tolerance = d.line_number("tolerance").value_or(1.0e-8);
                std::string stepwise_toggle;
                if (auto err = assign_catalog_enum(
                        stepwise_toggle,
                        QStringLiteral("logistic_stepwise_toggle"),
                        d.line_text("stepwise"),
                        QStringLiteral("stepwise"),
                        QStringLiteral("逐步选择"),
                        true)) {
                    return *err;
                }
                c.inference.logistic_stepwise_enabled = stepwise_toggle == "on";
                if (c.inference.logistic_stepwise_enabled) {
                    if (auto err = assign_catalog_enum(
                            c.inference.logistic_stepwise_method,
                            QStringLiteral("stepwise_regression_method"),
                            d.line_text("stepwise_method"),
                            QStringLiteral("stepwise_method"),
                            QStringLiteral("逐步方法"))) {
                        return *err;
                    }
                }
                c.inference.logistic_stepwise_alpha_enter =
                    d.line_number("stepwise_alpha_enter").value_or(0.15);
                c.inference.logistic_stepwise_alpha_remove =
                    d.line_number("stepwise_alpha_remove").value_or(0.15);
                return {};
            },
            AnalysisService::logistic_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("variance_test"),
            QStringLiteral("方差检验"),
            QStringLiteral("方差检验"),
            QStringLiteral("统计"),
            QStringLiteral("variance_test"),
            false, true,
            {{QStringLiteral("first"), QStringLiteral("第一样本 / 测量列"), false, false},
             {QStringLiteral("second"), QStringLiteral("第二样本（两方差）"), false, false},
             {QStringLiteral("group"), QStringLiteral("分组列（k 组等方差）"), false, false}},
            {{QStringLiteral("hypothesis"), QStringLiteral("假设方差（一方差）"),
              QStringLiteral("例如 1.0")},
             catalog_input(QStringLiteral("method"), QStringLiteral("两方差 / 等方差方法"),
                            QStringLiteral("variance_test_method")),
             catalog_input(QStringLiteral("alternative"), QStringLiteral("备择方向"),
                            QStringLiteral("variance_alternative"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int first = d.first_role_index("first");
                const int second = d.first_role_index("second");
                const int group = d.first_role_index("group");
                if (first < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择第一样本列或测量列。"));
                }
                c.analysis_name = "方差检验";
                c.chart_type = "variance_test";
                c.inference.variance_first_column = static_cast<std::size_t>(first);
                if (second >= 0) {
                    c.inference.variance_second_column = static_cast<std::size_t>(second);
                }
                if (group >= 0) {
                    c.inference.variance_group_column = static_cast<std::size_t>(group);
                }
                c.inference.hypothesized_variance = d.line_number("hypothesis");
                if (auto err = assign_catalog_enum(
                        c.inference.variance_test_method,
                        QStringLiteral("variance_test_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("两方差 / 等方差方法"))) {
                    return *err;
                }
                if (auto err = assign_catalog_enum(
                        c.inference.variance_alternative,
                        QStringLiteral("variance_alternative"),
                        d.line_text("alternative"),
                        QStringLiteral("alternative"),
                        QStringLiteral("备择方向"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::variance_test,
            QStringLiteral("假设检验")},
        {
            QStringLiteral("time_series_decomposition"),
            QStringLiteral("时间序列分解"),
            QStringLiteral("时间序列分解"),
            QStringLiteral("统计"),
            QStringLiteral("time_series_decomposition"),
            false, true,
            {{QStringLiteral("value"), QStringLiteral("时间序列值"), false, false},
             {QStringLiteral("time"), QStringLiteral("时间列"), false, true,
              {datalab::domain::ColumnType::numeric}}},
            {{QStringLiteral("period"), QStringLiteral("季节周期"), QStringLiteral("例如 4 或 12")},
             catalog_input(QStringLiteral("model"), QStringLiteral("模型"),
                            QStringLiteral("decomposition_model")),
             {QStringLiteral("periods"), QStringLiteral("预测期数"), QStringLiteral("4")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int value = d.first_role_index("value");
                if (value < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择时间序列值列。"));
                }
                c.analysis_name = "时间序列分解";
                c.chart_type = "time_series_decomposition";
                const int time = d.first_role_index("time");
                if (time == value) {
                    return apply_error(QStringLiteral("时间列无效"),
                                       QStringLiteral("时间列与数值列须分别选择。"),
                                       QStringLiteral("time"));
                }
                c.time_series.decomposition_time_column.reset();
                if (time >= 0) {
                    c.time_series.decomposition_time_column = static_cast<std::size_t>(time);
                }
                c.time_series.decomposition_value_column = static_cast<std::size_t>(value);
                c.time_series.decomposition_seasonal_period = d.line_int("period").value_or(1);
                if (auto err = assign_catalog_enum(
                        c.time_series.decomposition_model,
                        QStringLiteral("decomposition_model"),
                        d.line_text("model"),
                        QStringLiteral("model"),
                        QStringLiteral("模型"))) {
                    return *err;
                }
                c.time_series.forecast_periods = d.line_int("periods").value_or(4);
                return {};
            },
            AnalysisService::time_series_decomposition,
            QStringLiteral("时间序列")},
        {
            QStringLiteral("trend_analysis"),
            QStringLiteral("趋势分析"),
            QStringLiteral("Trend Analysis"),
            QStringLiteral("统计"),
            QStringLiteral("trend_analysis"),
            false, true,
            {{QStringLiteral("value"), QStringLiteral("数值列"), false, false},
             {QStringLiteral("time"), QStringLiteral("时间列"), false, true,
              {datalab::domain::ColumnType::numeric}}},
            {catalog_input(QStringLiteral("mann_kendall"), QStringLiteral("Mann-Kendall"),
                           QStringLiteral("zero_one_flag"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int value = d.first_role_index("value");
                if (value < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择数值列。"));
                }
                c.analysis_name = "趋势分析";
                c.chart_type = "trend_analysis";
                const int time = d.first_role_index("time");
                if (time == value) {
                    return apply_error(QStringLiteral("时间列无效"),
                                       QStringLiteral("时间列与数值列须分别选择。"),
                                       QStringLiteral("time"));
                }
                c.trend_analysis.time_column.reset();
                if (time >= 0) {
                    c.trend_analysis.time_column = static_cast<std::size_t>(time);
                }
                c.trend_analysis.value_column = static_cast<std::size_t>(value);
                c.variable_columns.push_back(static_cast<std::size_t>(value));
                std::string mk_flag;
                if (auto err = assign_catalog_enum(
                        mk_flag,
                        QStringLiteral("zero_one_flag"),
                        d.line_text("mann_kendall"),
                        QStringLiteral("mann_kendall"),
                        QStringLiteral("Mann-Kendall"),
                        true)) {
                    return *err;
                }
                c.trend_analysis.include_mann_kendall = mk_flag == "1";
                return {};
            },
            AnalysisService::trend_analysis,
            QStringLiteral("时间序列")},
        mean_shift_command(),
        {
            QStringLiteral("seasonal_forecasting"),
            QStringLiteral("季节性预测"),
            QStringLiteral("季节性预测"),
            QStringLiteral("统计"),
            QStringLiteral("seasonal_forecasting"),
            false, true,
            {{QStringLiteral("value"), QStringLiteral("时间序列值"), false, false}},
            {{QStringLiteral("period"), QStringLiteral("季节周期"), QStringLiteral("12")},
             {catalog_input(QStringLiteral("error"), QStringLiteral("误差模型"),
                            QStringLiteral("seasonal_error_model"))},
             {catalog_input(QStringLiteral("trend"), QStringLiteral("趋势模型"),
                            QStringLiteral("seasonal_trend_model"))},
             {QStringLiteral("alpha"), QStringLiteral("Alpha"), QStringLiteral("0.2")},
             {QStringLiteral("beta"), QStringLiteral("Beta"), QStringLiteral("0.1")},
             {QStringLiteral("gamma"), QStringLiteral("Gamma"), QStringLiteral("0.2")},
             {QStringLiteral("forecast"), QStringLiteral("预测期数"), QStringLiteral("4")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int value = d.first_role_index("value");
                if (value < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择时间序列值列。"));
                }
                c.analysis_name = "季节性预测";
                c.chart_type = "seasonal_forecasting";
                c.time_series.decomposition_value_column = static_cast<std::size_t>(value);
                c.time_series.seasonal_period = static_cast<std::size_t>(
                    std::max(1, d.line_int("period").value_or(12)));
                if (auto err = assign_catalog_enum(
                        c.time_series.seasonal_error_model,
                        QStringLiteral("seasonal_error_model"),
                        d.line_text("error"),
                        QStringLiteral("error"),
                        QStringLiteral("误差模型"))) {
                    return *err;
                }
                if (auto err = assign_catalog_enum(
                        c.time_series.seasonal_trend_model,
                        QStringLiteral("seasonal_trend_model"),
                        d.line_text("trend"),
                        QStringLiteral("trend"),
                        QStringLiteral("趋势模型"))) {
                    return *err;
                }
                c.time_series.smoothing_alpha = d.line_number("alpha").value_or(0.2);
                c.time_series.seasonal_beta = d.line_number("beta").value_or(0.1);
                c.time_series.smoothing_gamma = d.line_number("gamma").value_or(0.2);
                c.time_series.forecast_periods = std::max(1, d.line_int("forecast").value_or(4));
                return {};
            },
            AnalysisService::seasonal_forecasting,
            QStringLiteral("时间序列")},
        {
            QStringLiteral("pca"),
            QStringLiteral("主成分分析"),
            QStringLiteral("主成分分析"),
            QStringLiteral("统计"),
            QStringLiteral("pca"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("数值变量（可多选）"), true, false}},
            {catalog_input(QStringLiteral("mode"), QStringLiteral("矩阵模式"),
                           QStringLiteral("pca_mode")),
             {QStringLiteral("components"), QStringLiteral("保留主成分数"),
              QStringLiteral("0 = 全部")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "主成分分析";
                c.chart_type = "pca";
                for (const int column : d.role_indices("variables")) {
                    if (column >= 0) {
                        c.pca.variable_columns.push_back(static_cast<std::size_t>(column));
                    }
                }
                if (auto err = assign_catalog_enum(
                        c.pca.mode,
                        QStringLiteral("pca_mode"),
                        d.line_text("mode"),
                        QStringLiteral("mode"),
                        QStringLiteral("矩阵模式"))) {
                    return *err;
                }
                c.pca.component_count = static_cast<std::size_t>(
                    std::max(0, d.line_int("components").value_or(0)));
                return {};
            },
            AnalysisService::pca,
            QStringLiteral("多变量")},
        {
            QStringLiteral("kmeans"),
            QStringLiteral("K-Means 聚类"),
            QStringLiteral("Cluster K-Means"),
            QStringLiteral("统计"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("数值变量（可多选）"), true, false}},
            {{QStringLiteral("k"), QStringLiteral("簇数 k"), QStringLiteral("2")},
             {QStringLiteral("max_iterations"), QStringLiteral("最大迭代"), QStringLiteral("100")},
             {QStringLiteral("standardize"), QStringLiteral("标准化"), QStringLiteral("false")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "K-Means 聚类";
                c.chart_type = "kmeans";
                for (const int column : d.role_indices("variables")) {
                    if (column >= 0) {
                        c.kmeans.variable_columns.push_back(static_cast<std::size_t>(column));
                    }
                }
                if (c.kmeans.variable_columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请至少选择两个数值变量。"));
                }
                c.kmeans.cluster_count = static_cast<std::size_t>(
                    std::max(2, d.line_int("k").value_or(2)));
                c.kmeans.max_iterations = static_cast<std::size_t>(
                    std::max(1, d.line_int("max_iterations").value_or(100)));
                const std::string standardize = normalize(d.line_text("standardize"));
                c.kmeans.standardize =
                    standardize == "true" || standardize == "1" || standardize == "yes";
                return {};
            },
            AnalysisService::kmeans,
            QStringLiteral("多变量")},
        {
            QStringLiteral("cart_tree"),
            QStringLiteral("CART 单树"),
            QStringLiteral("CART Tree"),
            QStringLiteral("统计"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("预测变量（数值）"), true, false}},
            {{catalog_input(QStringLiteral("task"), QStringLiteral("任务"),
                            QStringLiteral("ml_task"))},
             {QStringLiteral("max_depth"), QStringLiteral("最大深度"), QStringLiteral("5")},
             {QStringLiteral("min_leaf"), QStringLiteral("最小叶样本"), QStringLiteral("5")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.analysis_name = "CART 单树";
                c.chart_type = "cart_tree";
                c.cart_tree.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.cart_tree.predictor_columns.push_back(static_cast<std::size_t>(column));
                    }
                }
                if (c.cart_tree.predictor_columns.empty()) {
                    return apply_error(QStringLiteral("未选择预测变量"),
                                       QStringLiteral("请至少选择一个数值预测列。"));
                }
                if (auto err = assign_catalog_enum(
                        c.cart_tree.task,
                        QStringLiteral("ml_task"),
                        d.line_text("task"),
                        QStringLiteral("task"),
                        QStringLiteral("任务"))) {
                    return *err;
                }
                c.cart_tree.max_depth = static_cast<std::size_t>(
                    std::max(1, d.line_int("max_depth").value_or(5)));
                c.cart_tree.min_leaf = static_cast<std::size_t>(
                    std::max(1, d.line_int("min_leaf").value_or(5)));
                return {};
            },
            AnalysisService::cart_tree,
            QStringLiteral("多变量")},
        {
            QStringLiteral("random_forest"),
            QStringLiteral("随机森林"),
            QStringLiteral("Random Forest"),
            QStringLiteral("统计"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("预测变量（数值）"), true, false}},
            {{catalog_input(QStringLiteral("task"), QStringLiteral("任务"),
                            QStringLiteral("ml_task"))},
             {QStringLiteral("n_trees"), QStringLiteral("树数"), QStringLiteral("50")},
             {QStringLiteral("max_depth"), QStringLiteral("最大深度"), QStringLiteral("5")},
             {QStringLiteral("min_leaf"), QStringLiteral("最小叶样本"), QStringLiteral("5")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")},
             {QStringLiteral("oob"), QStringLiteral("计算 OOB"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.analysis_name = "随机森林";
                c.chart_type = "random_forest";
                c.random_forest.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.random_forest.predictor_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.random_forest.predictor_columns.empty()) {
                    return apply_error(QStringLiteral("未选择预测变量"),
                                       QStringLiteral("请至少选择一个数值预测列。"));
                }
                if (auto err = assign_catalog_enum(
                        c.random_forest.task,
                        QStringLiteral("ml_task"),
                        d.line_text("task"),
                        QStringLiteral("task"),
                        QStringLiteral("任务"))) {
                    return *err;
                }
                c.random_forest.n_trees = static_cast<std::size_t>(
                    std::max(1, d.line_int("n_trees").value_or(50)));
                c.random_forest.max_depth = static_cast<std::size_t>(
                    std::max(1, d.line_int("max_depth").value_or(5)));
                c.random_forest.min_leaf = static_cast<std::size_t>(
                    std::max(1, d.line_int("min_leaf").value_or(5)));
                c.random_forest.seed = static_cast<std::uint32_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                const std::string oob = normalize(d.line_text("oob"));
                c.random_forest.compute_oob =
                    !(oob == "false" || oob == "0" || oob == "no");
                return {};
            },
            AnalysisService::random_forest,
            QStringLiteral("多变量")},
        {
            QStringLiteral("adf_test"),
            QStringLiteral("ADF 单位根检验"),
            QStringLiteral("Augmented Dickey-Fuller"),
            QStringLiteral("统计"),
            QStringLiteral("time_series_plot"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("序列"), false, false}},
            {catalog_input(QStringLiteral("regression"), QStringLiteral("回归规格"),
                           QStringLiteral("adf_regression")),
             {QStringLiteral("lags"), QStringLiteral("滞后（可空=自动）"), QStringLiteral("")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择数值序列列。"));
                }
                c.analysis_name = "ADF 单位根检验";
                c.chart_type = "adf_test";
                c.adf.series_column = static_cast<std::size_t>(column);
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                if (auto err = assign_catalog_enum(
                        c.adf.regression,
                        QStringLiteral("adf_regression"),
                        d.line_text("regression"),
                        QStringLiteral("regression"),
                        QStringLiteral("回归规格"))) {
                    return *err;
                }
                c.adf.lags = static_cast<std::size_t>(
                    std::max(0, d.line_int("lags").value_or(0)));
                return {};
            },
            AnalysisService::adf_test,
            QStringLiteral("时间序列")},
        {
            QStringLiteral("poisson_regression"),
            QStringLiteral("Poisson 回归"),
            QStringLiteral("Poisson Regression"),
            QStringLiteral("统计"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("计数响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("数值预测变量"), true, false}},
            {{QStringLiteral("iterations"), QStringLiteral("最大迭代"), QStringLiteral("100")},
             {QStringLiteral("tolerance"), QStringLiteral("收敛阈值"), QStringLiteral("1e-8")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择计数响应列。"));
                }
                c.analysis_name = "Poisson 回归";
                c.chart_type = "poisson_regression";
                c.poisson_regression.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.poisson_regression.predictor_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.poisson_regression.predictor_columns.empty()) {
                    return apply_error(QStringLiteral("未选择预测变量"),
                                       QStringLiteral("请至少选择一个数值预测列。"));
                }
                c.poisson_regression.max_iterations = static_cast<std::size_t>(
                    std::max(1, d.line_int("iterations").value_or(100)));
                c.poisson_regression.tolerance = d.line_number("tolerance").value_or(1.0e-8);
                return {};
            },
            AnalysisService::poisson_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("isolation_forest"),
            QStringLiteral("Isolation Forest"),
            QStringLiteral("Isolation Forest"),
            QStringLiteral("统计"),
            QStringLiteral("time_series_plot"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("数值变量（可多选）"), true, false}},
            {{QStringLiteral("trees"), QStringLiteral("树数"), QStringLiteral("100")},
             {QStringLiteral("max_samples"), QStringLiteral("每树样本上限"), QStringLiteral("256")},
             {QStringLiteral("score_quantile"), QStringLiteral("分数分位阈值"), QStringLiteral("0.90")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Isolation Forest";
                c.chart_type = "isolation_forest";
                for (const int column : d.role_indices("variables")) {
                    if (column >= 0) {
                        c.isolation_forest.variable_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.isolation_forest.variable_columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请至少选择两个数值变量。"));
                }
                c.isolation_forest.tree_count = static_cast<std::size_t>(
                    std::max(1, d.line_int("trees").value_or(100)));
                c.isolation_forest.max_samples = static_cast<std::size_t>(
                    std::max(2, d.line_int("max_samples").value_or(256)));
                c.isolation_forest.score_quantile =
                    d.line_number("score_quantile").value_or(0.90);
                c.isolation_forest.seed = static_cast<std::uint32_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                return {};
            },
            AnalysisService::isolation_forest,
            QStringLiteral("多变量")},
        {
            QStringLiteral("bootstrap_mean"),
            QStringLiteral("Bootstrap 均值 CI"),
            QStringLiteral("Bootstrap Mean CI"),
            QStringLiteral("统计"),
            QStringLiteral("histogram"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false}},
            {{QStringLiteral("replicates"), QStringLiteral("重抽样次数 B"), QStringLiteral("2000")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")},
             catalog_input(QStringLiteral("method"), QStringLiteral("区间方法"),
                           QStringLiteral("bootstrap_ci_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择数值列。"));
                }
                c.analysis_name = "Bootstrap 均值 CI";
                c.chart_type = "bootstrap_mean";
                c.bootstrap_mean.series_column = static_cast<std::size_t>(column);
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.bootstrap_mean.replicates = static_cast<std::size_t>(
                    std::max(50, d.line_int("replicates").value_or(2000)));
                c.bootstrap_mean.confidence_level =
                    d.line_number("confidence").value_or(0.95);
                c.bootstrap_mean.seed = static_cast<std::uint32_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                if (auto err = assign_catalog_enum(
                        c.bootstrap_mean.method,
                        QStringLiteral("bootstrap_ci_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("区间方法"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::bootstrap_mean,
            QStringLiteral("推断 / 仿真")},
        {
            QStringLiteral("distribution_calculator"),
            QStringLiteral("分布计算器"),
            QStringLiteral("Distribution Calculator"),
            QStringLiteral("统计"),
            QStringLiteral("histogram"),
            false, false,
            {},
            {catalog_input(QStringLiteral("distribution"), QStringLiteral("分布"),
                           QStringLiteral("distribution_calculator_dist")),
             catalog_input(QStringLiteral("operation"), QStringLiteral("运算"),
                           QStringLiteral("distribution_calculator_op")),
             {QStringLiteral("param1"), QStringLiteral("参数1"), QStringLiteral("0")},
             {QStringLiteral("param2"), QStringLiteral("参数2"), QStringLiteral("1")},
             {QStringLiteral("param3"), QStringLiteral("参数3（F 的 df2）"), QStringLiteral("1")},
             {QStringLiteral("value"), QStringLiteral("x 或概率 p"), QStringLiteral("0")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "分布计算器";
                c.chart_type = "distribution_calculator";
                if (auto err = assign_catalog_enum(
                        c.distribution_calculator.distribution,
                        QStringLiteral("distribution_calculator_dist"),
                        d.line_text("distribution"),
                        QStringLiteral("distribution"),
                        QStringLiteral("分布"))) {
                    return *err;
                }
                if (auto err = assign_catalog_enum(
                        c.distribution_calculator.operation,
                        QStringLiteral("distribution_calculator_op"),
                        d.line_text("operation"),
                        QStringLiteral("operation"),
                        QStringLiteral("运算"))) {
                    return *err;
                }
                c.distribution_calculator.param1 =
                    d.line_number("param1").value_or(0.0);
                c.distribution_calculator.param2 =
                    d.line_number("param2").value_or(1.0);
                c.distribution_calculator.param3 =
                    d.line_number("param3").value_or(1.0);
                c.distribution_calculator.value =
                    d.line_number("value").value_or(0.0);
                return {};
            },
            AnalysisService::distribution_calculator,
            QStringLiteral("推断 / 仿真")},
        {
            QStringLiteral("bootstrap_two_sample"),
            QStringLiteral("Bootstrap 双样本均值差 CI"),
            QStringLiteral("Bootstrap Two-Sample Mean Difference CI"),
            QStringLiteral("统计"),
            QStringLiteral("histogram"),
            false, true,
            {{QStringLiteral("first"), QStringLiteral("样本 1"), false, false},
             {QStringLiteral("second"), QStringLiteral("样本 2"), false, false}},
            {{QStringLiteral("replicates"), QStringLiteral("重抽样次数 B"), QStringLiteral("2000")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")},
             catalog_input(QStringLiteral("method"), QStringLiteral("区间方法"),
                           QStringLiteral("bootstrap_ci_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int first = d.first_role_index("first");
                const int second = d.first_role_index("second");
                if (first < 0 || second < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择两个数值列。"));
                }
                if (first == second) {
                    return apply_error(QStringLiteral("变量重复"),
                                       QStringLiteral("两个样本列必须不同。"));
                }
                c.analysis_name = "Bootstrap 双样本均值差 CI";
                c.chart_type = "bootstrap_two_sample";
                c.bootstrap_two_sample.first_column = static_cast<std::size_t>(first);
                c.bootstrap_two_sample.second_column = static_cast<std::size_t>(second);
                c.variable_columns.push_back(static_cast<std::size_t>(first));
                c.variable_columns.push_back(static_cast<std::size_t>(second));
                c.bootstrap_two_sample.replicates = static_cast<std::size_t>(
                    std::max(50, d.line_int("replicates").value_or(2000)));
                c.bootstrap_two_sample.confidence_level =
                    d.line_number("confidence").value_or(0.95);
                c.bootstrap_two_sample.seed = static_cast<std::uint32_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                if (auto err = assign_catalog_enum(
                        c.bootstrap_two_sample.method,
                        QStringLiteral("bootstrap_ci_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("区间方法"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::bootstrap_two_sample,
            QStringLiteral("推断 / 仿真")},
        {
            QStringLiteral("randomization_test"),
            QStringLiteral("随机化检验（两样本均值差）"),
            QStringLiteral("Randomization Test"),
            QStringLiteral("统计"),
            QStringLiteral("histogram"),
            false, true,
            {{QStringLiteral("first"), QStringLiteral("样本 1"), false, false},
             {QStringLiteral("second"), QStringLiteral("样本 2"), false, false}},
            {{QStringLiteral("permutations"), QStringLiteral("置换次数 B"), QStringLiteral("4999")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")},
             catalog_input(QStringLiteral("exact"), QStringLiteral("精确枚举"),
                           QStringLiteral("randomization_mode"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int first = d.first_role_index("first");
                const int second = d.first_role_index("second");
                if (first < 0 || second < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择两个数值列。"));
                }
                if (first == second) {
                    return apply_error(QStringLiteral("变量重复"),
                                       QStringLiteral("两个样本列必须不同。"));
                }
                c.analysis_name = "随机化检验（两样本均值差）";
                c.chart_type = "randomization_test";
                c.randomization_test.first_column = static_cast<std::size_t>(first);
                c.randomization_test.second_column = static_cast<std::size_t>(second);
                c.variable_columns.push_back(static_cast<std::size_t>(first));
                c.variable_columns.push_back(static_cast<std::size_t>(second));
                c.randomization_test.permutations = static_cast<std::size_t>(
                    std::max(50, d.line_int("permutations").value_or(4999)));
                c.randomization_test.seed = static_cast<std::uint32_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                std::string exact_mode;
                if (auto err = assign_catalog_enum(
                        exact_mode,
                        QStringLiteral("randomization_mode"),
                        d.line_text("exact"),
                        QStringLiteral("exact"),
                        QStringLiteral("精确枚举"),
                        true)) {
                    return *err;
                }
                c.randomization_test.exact_enumeration = exact_mode == "true";
                return {};
            },
            AnalysisService::randomization_test,
            QStringLiteral("推断 / 仿真")},
        {
            QStringLiteral("probit_reliability"),
            QStringLiteral("Probit 可靠性"),
            QStringLiteral("Probit Reliability"),
            QStringLiteral("统计"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("events"), QStringLiteral("事件数"), false, false},
             {QStringLiteral("trials"), QStringLiteral("试验数"), false, false},
             {QStringLiteral("stress"), QStringLiteral("应力/剂量"), false, false}},
            {catalog_input(QStringLiteral("link"), QStringLiteral("链接函数"),
                           QStringLiteral("probit_reliability_link")),
             {QStringLiteral("iterations"), QStringLiteral("最大迭代次数"), QStringLiteral("100")},
             {QStringLiteral("tolerance"), QStringLiteral("收敛阈值"), QStringLiteral("1e-8")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int events = d.first_role_index("events");
                const int trials = d.first_role_index("trials");
                const int stress = d.first_role_index("stress");
                if (events < 0 || trials < 0 || stress < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择事件数、试验数与应力/剂量列。"));
                }
                c.analysis_name = "Probit 可靠性";
                c.chart_type = "probit_reliability";
                c.probit_reliability.events_column = static_cast<std::size_t>(events);
                c.probit_reliability.trials_column = static_cast<std::size_t>(trials);
                c.probit_reliability.stress_column = static_cast<std::size_t>(stress);
                c.probit_reliability.max_iterations = static_cast<std::size_t>(
                    std::max(1, d.line_int("iterations").value_or(100)));
                c.probit_reliability.tolerance = d.line_number("tolerance").value_or(1.0e-8);
                if (auto err = assign_catalog_enum(
                        c.probit_reliability.link,
                        QStringLiteral("probit_reliability_link"),
                        d.line_text("link"),
                        QStringLiteral("link"),
                        QStringLiteral("链接函数"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::probit_reliability,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("cluster_observations"),
            QStringLiteral("层次聚类（观测）"),
            QStringLiteral("Cluster Observations"),
            QStringLiteral("统计"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("数值变量（可多选）"), true, false}},
            {{QStringLiteral("k"), QStringLiteral("切簇数 k"), QStringLiteral("2")},
             {QStringLiteral("standardize"), QStringLiteral("标准化"), QStringLiteral("false")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "层次聚类（观测）";
                c.chart_type = "cluster_observations";
                for (const int column : d.role_indices("variables")) {
                    if (column >= 0) {
                        c.hierarchical_cluster.variable_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.hierarchical_cluster.variable_columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请至少选择两个数值变量。"));
                }
                c.hierarchical_cluster.cluster_count = static_cast<std::size_t>(
                    std::max(2, d.line_int("k").value_or(2)));
                const std::string standardize = normalize(d.line_text("standardize"));
                c.hierarchical_cluster.standardize =
                    standardize == "true" || standardize == "1" || standardize == "yes";
                return {};
            },
            AnalysisService::cluster_observations,
            QStringLiteral("多变量")},
        {
            QStringLiteral("ordinal_logistic"),
            QStringLiteral("有序 Logistic 回归"),
            QStringLiteral("Ordinal Logistic"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("有序响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("数值预测变量"), true, false}},
            {{QStringLiteral("iterations"), QStringLiteral("最大迭代"), QStringLiteral("50")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择有序响应列。"));
                }
                c.analysis_name = "有序 Logistic 回归";
                c.chart_type = "ordinal_logistic";
                c.ordinal_logistic.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.ordinal_logistic.predictor_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.ordinal_logistic.predictor_columns.empty()) {
                    return apply_error(QStringLiteral("未选择预测变量"),
                                       QStringLiteral("请至少选择一个数值预测列。"));
                }
                c.ordinal_logistic.max_iterations = static_cast<std::size_t>(
                    std::max(1, d.line_int("iterations").value_or(50)));
                return {};
            },
            AnalysisService::ordinal_logistic,
            QStringLiteral("回归")},
        {
            QStringLiteral("nominal_logistic"),
            QStringLiteral("名义 Logistic 回归"),
            QStringLiteral("Nominal Logistic"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("名义响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("数值预测变量"), true, false}},
            {{QStringLiteral("iterations"), QStringLiteral("最大迭代"), QStringLiteral("50")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择名义响应列。"));
                }
                c.analysis_name = "名义 Logistic 回归";
                c.chart_type = "nominal_logistic";
                c.nominal_logistic.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.nominal_logistic.predictor_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.nominal_logistic.predictor_columns.empty()) {
                    return apply_error(QStringLiteral("未选择预测变量"),
                                       QStringLiteral("请至少选择一个数值预测列。"));
                }
                c.nominal_logistic.max_iterations = static_cast<std::size_t>(
                    std::max(1, d.line_int("iterations").value_or(50)));
                return {};
            },
            AnalysisService::nominal_logistic,
            QStringLiteral("回归")},
        {
            QStringLiteral("discriminant"),
            QStringLiteral("线性判别与分类验证"),
            QStringLiteral("线性判别与分类验证"),
            QStringLiteral("统计"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("类别响应"), false, false,
              {datalab::domain::ColumnType::categorical, datalab::domain::ColumnType::numeric}},
             {QStringLiteral("predictors"), QStringLiteral("数值预测变量"), true, false,
              {datalab::domain::ColumnType::numeric}},
             {QStringLiteral("cv_batch"), QStringLiteral("批次 / 零件编号"), false, true}},
            classification_inputs(),
            apply_classification,
            AnalysisService::discriminant,
            QStringLiteral("多变量")},
        {
            QStringLiteral("ccf"),
            QStringLiteral("互相关（CCF）"),
            QStringLiteral("Cross Correlation"),
            QStringLiteral("统计"),
            QStringLiteral("time_series_plot"),
            false, true,
            {{QStringLiteral("x"), QStringLiteral("序列 X"), false, false},
             {QStringLiteral("y"), QStringLiteral("序列 Y"), false, false}},
            {{QStringLiteral("max_lag"), QStringLiteral("最大滞后（可空）"), QStringLiteral("")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int x = d.first_role_index("x");
                const int y = d.first_role_index("y");
                if (x < 0 || y < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择两个数值序列列。"));
                }
                c.analysis_name = "互相关（CCF）";
                c.chart_type = "ccf";
                c.ccf.x_column = static_cast<std::size_t>(x);
                c.ccf.y_column = static_cast<std::size_t>(y);
                c.ccf.max_lag = static_cast<std::size_t>(
                    std::max(0, d.line_int("max_lag").value_or(0)));
                c.inference.confidence_level =
                    d.line_number("confidence").value_or(0.95);
                return {};
            },
            AnalysisService::ccf,
            QStringLiteral("时间序列")},
        {
            QStringLiteral("correlogram"),
            QStringLiteral("Correlogram（相关热图）"),
            QStringLiteral("Correlogram"),
            QStringLiteral("图形"),
            QStringLiteral("heatmap"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("数值变量（可多选）"), true, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                           QStringLiteral("correlation_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Correlogram";
                c.chart_type = "correlogram";
                for (const int column : d.role_indices("variables")) {
                    if (column >= 0) {
                        c.correlogram.variable_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.correlogram.variable_columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请至少选择两个数值变量。"));
                }
                if (auto err = assign_catalog_enum(
                        c.correlogram.method,
                        QStringLiteral("correlation_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::correlogram,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("regularized_regression"),
            QStringLiteral("正则化回归（岭回归、Lasso、弹性网络）"),
            QStringLiteral("正则化回归"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("数值响应"), false, false,
              {datalab::domain::ColumnType::numeric}},
             {QStringLiteral("predictors"), QStringLiteral("数值预测变量"), true, false,
              {datalab::domain::ColumnType::numeric}},
             {QStringLiteral("cv_batch"), QStringLiteral("批次 / 零件编号"), false, true}},
            regularized_inputs(),
            apply_regularized,
            AnalysisService::regularized_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("stepwise_regression"),
            QStringLiteral("逐步回归"),
            QStringLiteral("Stepwise Regression"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("候选预测变量"), true, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                           QStringLiteral("stepwise_regression_method")),
             {QStringLiteral("alpha_enter"), QStringLiteral("α enter"), QStringLiteral("0.15")},
             {QStringLiteral("alpha_remove"), QStringLiteral("α remove"), QStringLiteral("0.15")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.analysis_name = "逐步回归";
                c.chart_type = "stepwise_regression";
                c.stepwise_regression.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.stepwise_regression.predictor_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.stepwise_regression.predictor_columns.size() < 2) {
                    return apply_error(QStringLiteral("预测变量不足"),
                                       QStringLiteral("请至少选择两个候选预测列。"));
                }
                if (auto err = assign_catalog_enum(
                        c.stepwise_regression.method,
                        QStringLiteral("stepwise_regression_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                c.stepwise_regression.alpha_enter =
                    d.line_number("alpha_enter").value_or(0.15);
                c.stepwise_regression.alpha_remove =
                    d.line_number("alpha_remove").value_or(0.15);
                return {};
            },
            AnalysisService::stepwise_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("best_subsets_regression"),
            QStringLiteral("Best Subsets 回归"),
            QStringLiteral("Best Subsets Regression"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("候选预测变量"), true, false}},
            {{QStringLiteral("min_predictors"), QStringLiteral("最小预测变量数"), QStringLiteral("1")},
             {QStringLiteral("max_predictors"), QStringLiteral("最大预测变量数（0=全部）"), QStringLiteral("0")},
             {QStringLiteral("models_per_size"), QStringLiteral("每规模模型数"), QStringLiteral("1")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.analysis_name = "Best Subsets 回归";
                c.chart_type = "best_subsets_regression";
                c.best_subsets_regression.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.best_subsets_regression.predictor_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.best_subsets_regression.predictor_columns.empty()) {
                    return apply_error(QStringLiteral("预测变量不足"),
                                       QStringLiteral("请至少选择一个候选预测列。"));
                }
                c.best_subsets_regression.min_predictors = static_cast<std::size_t>(
                    std::max(1.0, d.line_number("min_predictors").value_or(1.0)));
                const double max_raw = d.line_number("max_predictors").value_or(0.0);
                c.best_subsets_regression.max_predictors =
                    max_raw <= 0.0 ? 0 : static_cast<std::size_t>(max_raw);
                c.best_subsets_regression.models_per_size = static_cast<std::size_t>(
                    std::clamp(d.line_number("models_per_size").value_or(1.0), 1.0, 5.0));
                return {};
            },
            AnalysisService::best_subsets_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("km_interval"),
            QStringLiteral("区间删失 Kaplan–Meier"),
            QStringLiteral("Interval-Censored KM"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("left"), QStringLiteral("区间左端 L"), false, false},
             {QStringLiteral("right"), QStringLiteral("区间右端 R（空/Inf=右删失）"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int left = d.first_role_index("left");
                const int right = d.first_role_index("right");
                if (left < 0 || right < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择区间左右端列。"));
                }
                c.analysis_name = "区间删失 Kaplan–Meier";
                c.chart_type = "km_interval";
                c.km_interval.left_column = static_cast<std::size_t>(left);
                c.km_interval.right_column = static_cast<std::size_t>(right);
                return {};
            },
            AnalysisService::km_interval,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("doe_plackett_burman"),
            QStringLiteral("Plackett–Burman 设计生成"),
            QStringLiteral("Plackett-Burman Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("factors"), QStringLiteral("因子名（逗号分隔）"), QStringLiteral("A,B,C,D,E,F,G")},
             {QStringLiteral("low"), QStringLiteral("低水平（逗号，可空）"), QStringLiteral("")},
             {QStringLiteral("high"), QStringLiteral("高水平（逗号，可空）"), QStringLiteral("")},
             {QStringLiteral("centers"), QStringLiteral("中心点数"), QStringLiteral("0")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("false")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Plackett–Burman 设计";
                c.chart_type = "doe_plackett_burman";
                const QString factors_text =
                    QString::fromStdString(normalize(d.line_text("factors")));
                const QStringList names = factors_text.split(QLatin1Char(','), Qt::SkipEmptyParts);
                for (const QString& name : names) {
                    c.plackett_burman.factor_names.push_back(name.trimmed().toStdString());
                }
                if (c.plackett_burman.factor_names.empty()) {
                    return apply_error(QStringLiteral("因子不足"),
                                       QStringLiteral("请提供至少一个因子名称。"));
                }
                const QStringList lows =
                    QString::fromStdString(normalize(d.line_text("low")))
                        .split(QLatin1Char(','), Qt::KeepEmptyParts);
                const QStringList highs =
                    QString::fromStdString(normalize(d.line_text("high")))
                        .split(QLatin1Char(','), Qt::KeepEmptyParts);
                for (std::size_t i = 0; i < c.plackett_burman.factor_names.size(); ++i) {
                    c.plackett_burman.low_levels.push_back(
                        i < static_cast<std::size_t>(lows.size()) && !lows[static_cast<int>(i)].trimmed().isEmpty()
                            ? lows[static_cast<int>(i)].trimmed().toStdString() : "-1");
                    c.plackett_burman.high_levels.push_back(
                        i < static_cast<std::size_t>(highs.size()) && !highs[static_cast<int>(i)].trimmed().isEmpty()
                            ? highs[static_cast<int>(i)].trimmed().toStdString() : "+1");
                }
                c.plackett_burman.center_point_count = static_cast<std::size_t>(
                    std::max(0, d.line_int("centers").value_or(0)));
                const std::string randomize = normalize(d.line_text("randomize"));
                c.plackett_burman.randomize =
                    randomize == "true" || randomize == "1" || randomize == "yes";
                c.plackett_burman.random_seed = static_cast<std::uint64_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                return {};
            },
            AnalysisService::doe_plackett_burman,
            QStringLiteral("DOE")},
        {
            QStringLiteral("taguchi_orthogonal_design"),
            QStringLiteral("Taguchi 正交设计"),
            QStringLiteral("Taguchi Orthogonal Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("factors"), QStringLiteral("因子名（逗号分隔）"), QStringLiteral("A,B,C")},
             catalog_input(QStringLiteral("array"), QStringLiteral("阵列"),
                           QStringLiteral("taguchi_array")),
             {QStringLiteral("low"), QStringLiteral("低水平（逗号，可空）"), QStringLiteral("")},
             {QStringLiteral("high"), QStringLiteral("高水平（逗号，可空）"), QStringLiteral("")},
             {QStringLiteral("mid"), QStringLiteral("中水平（L9，逗号，可空）"), QStringLiteral("")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("false")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Taguchi 正交设计";
                c.chart_type = "taguchi_orthogonal_design";
                const QString factors_text =
                    QString::fromStdString(normalize(d.line_text("factors")));
                const QStringList names = factors_text.split(QLatin1Char(','), Qt::SkipEmptyParts);
                for (const QString& name : names) {
                    c.taguchi_orthogonal.factor_names.push_back(name.trimmed().toStdString());
                }
                if (c.taguchi_orthogonal.factor_names.empty()) {
                    return apply_error(QStringLiteral("因子不足"),
                                       QStringLiteral("请提供至少一个因子名称。"));
                }
                if (auto err = assign_catalog_enum(
                        c.taguchi_orthogonal.array,
                        QStringLiteral("taguchi_array"),
                        d.line_text("array"),
                        QStringLiteral("array"),
                        QStringLiteral("阵列"))) {
                    return *err;
                }
                const QStringList lows =
                    QString::fromStdString(normalize(d.line_text("low")))
                        .split(QLatin1Char(','), Qt::KeepEmptyParts);
                const QStringList highs =
                    QString::fromStdString(normalize(d.line_text("high")))
                        .split(QLatin1Char(','), Qt::KeepEmptyParts);
                const QStringList mids =
                    QString::fromStdString(normalize(d.line_text("mid")))
                        .split(QLatin1Char(','), Qt::KeepEmptyParts);
                for (std::size_t i = 0; i < c.taguchi_orthogonal.factor_names.size(); ++i) {
                    c.taguchi_orthogonal.low_levels.push_back(
                        i < static_cast<std::size_t>(lows.size())
                                && !lows[static_cast<int>(i)].trimmed().isEmpty()
                            ? lows[static_cast<int>(i)].trimmed().toStdString() : "-1");
                    c.taguchi_orthogonal.high_levels.push_back(
                        i < static_cast<std::size_t>(highs.size())
                                && !highs[static_cast<int>(i)].trimmed().isEmpty()
                            ? highs[static_cast<int>(i)].trimmed().toStdString() : "+1");
                    if (i < static_cast<std::size_t>(mids.size())
                        && !mids[static_cast<int>(i)].trimmed().isEmpty()) {
                        c.taguchi_orthogonal.mid_levels.push_back(
                            mids[static_cast<int>(i)].trimmed().toStdString());
                    } else {
                        c.taguchi_orthogonal.mid_levels.push_back("0");
                    }
                }
                const std::string randomize = normalize(d.line_text("randomize"));
                c.taguchi_orthogonal.randomize =
                    randomize == "true" || randomize == "1" || randomize == "yes";
                c.taguchi_orthogonal.random_seed = static_cast<std::uint64_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                return {};
            },
            AnalysisService::taguchi_orthogonal_design,
            QStringLiteral("DOE")},
        {
            QStringLiteral("taguchi_analyze"),
            QStringLiteral("Taguchi 分析"),
            QStringLiteral("Analyze Taguchi Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("factors"), QStringLiteral("因子"), true, false},
             {QStringLiteral("responses"), QStringLiteral("响应"), true, false}},
            {catalog_input(QStringLiteral("sn_type"), QStringLiteral("S/N 类型"),
                           QStringLiteral("taguchi_sn_type"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto factors = d.role_indices("factors");
                const auto responses = d.role_indices("responses");
                if (factors.empty() || responses.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("请选择因子列与响应列。"));
                }
                c.analysis_name = "Taguchi 分析";
                c.chart_type = "taguchi_analyze";
                for (int col : factors) {
                    c.taguchi_analyze.factor_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                for (int col : responses) {
                    c.taguchi_analyze.response_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                if (auto err = assign_catalog_enum(
                        c.taguchi_analyze.sn_type,
                        QStringLiteral("taguchi_sn_type"),
                        d.line_text("sn_type"),
                        QStringLiteral("sn_type"),
                        QStringLiteral("S/N 类型"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::taguchi_analyze,
            QStringLiteral("DOE")},
        {
            QStringLiteral("mixture_design"),
            QStringLiteral("Mixture 设计"),
            QStringLiteral("Mixture Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("q"), QStringLiteral("分量数 q（3/4）"), QStringLiteral("3")},
             {QStringLiteral("names"), QStringLiteral("分量名（逗号）"), QStringLiteral("x1,x2,x3")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("false")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "Mixture 设计";
                c.chart_type = "mixture_design";
                const int q = d.line_int("q").value_or(3);
                if (q < 3 || q > 4) {
                    return apply_error(QStringLiteral("q 无效"),
                                       QStringLiteral("分量数 q 仅支持 3 或 4。"));
                }
                c.mixture_design.component_count = static_cast<std::size_t>(q);
                const QStringList names =
                    QString::fromStdString(normalize(d.line_text("names")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                for (const QString& name : names) {
                    c.mixture_design.component_names.push_back(
                        name.trimmed().toStdString());
                }
                const std::string randomize = normalize(d.line_text("randomize"));
                c.mixture_design.randomize =
                    randomize == "true" || randomize == "1" || randomize == "yes";
                c.mixture_design.random_seed = static_cast<std::uint64_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                return {};
            },
            AnalysisService::mixture_design,
            QStringLiteral("DOE")},
        {
            QStringLiteral("mixture_extreme_vertices_design"),
            QStringLiteral("极端顶点混料设计"),
            QStringLiteral("Mixture Extreme Vertices Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("q"), QStringLiteral("分量数 q（3～5）"), QStringLiteral("3")},
             {QStringLiteral("names"), QStringLiteral("分量名（逗号）"), QStringLiteral("x1,x2,x3")},
             {QStringLiteral("degree"), QStringLiteral("Degree"), QStringLiteral("2")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("false")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("1")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.chart_type = "mixture_extreme_vertices_design";
                const int q = d.line_int("q").value_or(3);
                if (q < 3 || q > 5) {
                    return apply_error(QStringLiteral("q 无效"),
                                       QStringLiteral("分量数 q 仅支持 3～5。"));
                }
                c.mixture_extreme_vertices_design.component_count =
                    static_cast<std::size_t>(q);
                const QStringList names =
                    QString::fromStdString(normalize(d.line_text("names")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                for (const QString& name : names) {
                    c.mixture_extreme_vertices_design.component_names.push_back(
                        name.trimmed().toStdString());
                }
                for (int i = 0; i < q; ++i) {
                    c.mixture_extreme_vertices_design.lower_bounds.push_back(0.0);
                    c.mixture_extreme_vertices_design.upper_bounds.push_back(1.0);
                }
                c.mixture_extreme_vertices_design.degree =
                    static_cast<std::size_t>(std::clamp(d.line_int("degree").value_or(2), 1, 3));
                const std::string randomize = normalize(d.line_text("randomize"));
                c.mixture_extreme_vertices_design.randomize =
                    randomize == "true" || randomize == "1" || randomize == "yes";
                c.mixture_extreme_vertices_design.random_seed = static_cast<std::uint64_t>(
                    std::max(0, d.line_int("seed").value_or(1)));
                return {};
            },
            AnalysisService::mixture_extreme_vertices_design,
            QStringLiteral("DOE")},
        {
            QStringLiteral("mixture_analyze"),
            QStringLiteral("Mixture 分析"),
            QStringLiteral("Analyze Mixture Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("components"), QStringLiteral("分量列"), true, false},
             {QStringLiteral("response"), QStringLiteral("响应"), true, false}},
            {catalog_input(QStringLiteral("model_order"), QStringLiteral("模型阶次"),
                           QStringLiteral("mixture_model_kind"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto components = d.role_indices("components");
                const auto responses = d.role_indices("response");
                if (components.size() < 2 || responses.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要至少两个分量列与一个响应列。"));
                }
                c.chart_type = "mixture_analyze";
                for (int col : components) {
                    c.mixture_analyze.component_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                c.mixture_analyze.response_column =
                    static_cast<std::size_t>(responses.front());
                if (auto err = assign_catalog_enum(
                        c.mixture_analyze.model_order,
                        QStringLiteral("mixture_model_kind"),
                        d.line_text("model_order"),
                        QStringLiteral("model_order"),
                        QStringLiteral("模型阶次"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::mixture_analyze,
            QStringLiteral("DOE")},
        {
            QStringLiteral("glm_two_way"),
            QStringLiteral("双因子 GLM"),
            QStringLiteral("GLM Two-Way"),
            QStringLiteral("统计"),
            QStringLiteral("two_factor_anova"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), true, false},
             {QStringLiteral("factor_a"), QStringLiteral("因子 A"), true, false},
             {QStringLiteral("factor_b"), QStringLiteral("因子 B"), true, false}},
            {{QStringLiteral("interaction"), QStringLiteral("含交互"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto response = d.role_indices("response");
                const auto fa = d.role_indices("factor_a");
                const auto fb = d.role_indices("factor_b");
                if (response.empty() || fa.empty() || fb.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要响应列与两个因子列。"));
                }
                c.chart_type = "glm_two_way";
                c.glm_two_way.response_column = static_cast<std::size_t>(response.front());
                c.glm_two_way.factor_a_column = static_cast<std::size_t>(fa.front());
                c.glm_two_way.factor_b_column = static_cast<std::size_t>(fb.front());
                const std::string inter = normalize(d.line_text("interaction"));
                c.glm_two_way.include_interaction =
                    inter.empty() || inter == "true" || inter == "1" || inter == "yes";
                return {};
            },
            AnalysisService::glm_two_way,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("analyze_variability"),
            QStringLiteral("Analyze Variability"),
            QStringLiteral("Analyze Variability"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("factors"), QStringLiteral("因子列"), true, false},
             {QStringLiteral("replicates"), QStringLiteral("重复列"), true, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("估计方法"),
                           QStringLiteral("analyze_variability_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto factors = d.role_indices("factors");
                const auto replicates = d.role_indices("replicates");
                if (factors.empty() || replicates.size() < 2) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要因子列与至少两个重复列。"));
                }
                c.chart_type = "analyze_variability";
                for (int col : factors) {
                    c.analyze_variability.factor_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                for (int col : replicates) {
                    c.analyze_variability.replicate_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                if (auto err = assign_catalog_enum(
                        c.analyze_variability.estimation_method,
                        QStringLiteral("analyze_variability_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("估计方法"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::analyze_variability,
            QStringLiteral("DOE")},
        {
            QStringLiteral("factor_analysis"),
            QStringLiteral("因子分析"),
            QStringLiteral("Factor Analysis"),
            QStringLiteral("统计"),
            QStringLiteral("pca"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量列"), true, false}},
            {{QStringLiteral("factors"), QStringLiteral("因子数（0=Kaiser）"), QStringLiteral("0")},
             {QStringLiteral("varimax"), QStringLiteral("Varimax 旋转"), QStringLiteral("false")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto variables = d.role_indices("variables");
                if (variables.size() < 3) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("至少需要三个数值变量。"));
                }
                c.chart_type = "factor_analysis";
                for (int col : variables) {
                    c.factor_analysis.variable_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                c.factor_analysis.factor_count = static_cast<std::size_t>(
                    std::max(0, d.line_int("factors").value_or(0)));
                c.factor_analysis.use_kaiser_rule = true;
                const std::string varimax = normalize(d.line_text("varimax"));
                c.factor_analysis.varimax_rotation =
                    varimax == "true" || varimax == "1" || varimax == "yes";
                return {};
            },
            AnalysisService::factor_analysis,
            QStringLiteral("多变量")},
        {
            QStringLiteral("binary_response_doe"),
            QStringLiteral("二值响应 DOE"),
            QStringLiteral("Binary Response DOE"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("factors"), QStringLiteral("因子列"), true, false},
             {QStringLiteral("events"), QStringLiteral("Events"), false, false},
             {QStringLiteral("trials"), QStringLiteral("Trials"), false, false},
             {QStringLiteral("binary"), QStringLiteral("Binary 0/1"), false, false}},
            {catalog_input(QStringLiteral("layout"), QStringLiteral("响应布局"),
                           QStringLiteral("binary_response_doe_layout")),
             {QStringLiteral("interaction"), QStringLiteral("A×B 交互"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto factors = d.role_indices("factors");
                if (factors.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要至少一个因子列。"));
                }
                c.chart_type = "binary_response_doe";
                for (int col : factors) {
                    c.binary_response_doe.factor_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                std::string layout;
                if (auto err = assign_catalog_enum(
                        layout,
                        QStringLiteral("binary_response_doe_layout"),
                        d.line_text("layout"),
                        QStringLiteral("layout"),
                        QStringLiteral("响应布局"),
                        true)) {
                    return *err;
                }
                c.binary_response_doe.use_events_trials = layout == "events_trials";
                if (c.binary_response_doe.use_events_trials) {
                    const auto events = d.role_indices("events");
                    const auto trials = d.role_indices("trials");
                    if (events.empty() || trials.empty()) {
                        return apply_error(QStringLiteral("列不足"),
                                           QStringLiteral("events/trials 模式需要两列。"));
                    }
                    c.binary_response_doe.events_column =
                        static_cast<std::size_t>(events.front());
                    c.binary_response_doe.trials_column =
                        static_cast<std::size_t>(trials.front());
                } else {
                    const auto binary = d.role_indices("binary");
                    if (binary.empty()) {
                        return apply_error(QStringLiteral("列不足"),
                                           QStringLiteral("0/1 模式需要响应列。"));
                    }
                    c.binary_response_doe.binary_column =
                        static_cast<std::size_t>(binary.front());
                }
                const std::string inter = normalize(d.line_text("interaction"));
                c.binary_response_doe.include_ab_interaction =
                    inter.empty() || inter == "true" || inter == "1" || inter == "yes";
                return {};
            },
            AnalysisService::binary_response_doe,
            QStringLiteral("DOE")},
        {
            QStringLiteral("cluster_variables"),
            QStringLiteral("变量聚类"),
            QStringLiteral("Cluster Variables"),
            QStringLiteral("统计"),
            QStringLiteral("correlation"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量列"), true, false}},
            {catalog_input(QStringLiteral("linkage"), QStringLiteral("连结"),
                           QStringLiteral("cluster_linkage"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto variables = d.role_indices("variables");
                if (variables.size() < 3) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("至少需要三个数值变量。"));
                }
                c.chart_type = "cluster_variables";
                for (int col : variables) {
                    c.cluster_variables.variable_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                if (auto err = assign_catalog_enum(
                        c.cluster_variables.linkage,
                        QStringLiteral("cluster_linkage"),
                        d.line_text("linkage"),
                        QStringLiteral("linkage"),
                        QStringLiteral("连结"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::cluster_variables,
            QStringLiteral("多变量")},
        {
            QStringLiteral("glm_three_factor"),
            QStringLiteral("三因子 GLM"),
            QStringLiteral("GLM Three-Factor"),
            QStringLiteral("统计"),
            QStringLiteral("two_factor_anova"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), true, false},
             {QStringLiteral("factor_a"), QStringLiteral("因子 A"), true, false},
             {QStringLiteral("factor_b"), QStringLiteral("因子 B"), true, false},
             {QStringLiteral("factor_c"), QStringLiteral("因子 C"), true, false}},
            {{QStringLiteral("ab"), QStringLiteral("A×B"), QStringLiteral("true")},
             {QStringLiteral("ac"), QStringLiteral("A×C"), QStringLiteral("true")},
             {QStringLiteral("bc"), QStringLiteral("B×C"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto response = d.role_indices("response");
                const auto fa = d.role_indices("factor_a");
                const auto fb = d.role_indices("factor_b");
                const auto fc = d.role_indices("factor_c");
                if (response.empty() || fa.empty() || fb.empty() || fc.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要响应与三个因子列。"));
                }
                c.chart_type = "glm_three_factor";
                c.glm_three_factor.response_column =
                    static_cast<std::size_t>(response.front());
                c.glm_three_factor.factor_a_column =
                    static_cast<std::size_t>(fa.front());
                c.glm_three_factor.factor_b_column =
                    static_cast<std::size_t>(fb.front());
                c.glm_three_factor.factor_c_column =
                    static_cast<std::size_t>(fc.front());
                auto flag = [&](const char* key) {
                    const std::string value = normalize(d.line_text(key));
                    return value.empty() || value == "true" || value == "1"
                        || value == "yes";
                };
                c.glm_three_factor.include_ab_interaction = flag("ab");
                c.glm_three_factor.include_ac_interaction = flag("ac");
                c.glm_three_factor.include_bc_interaction = flag("bc");
                return {};
            },
            AnalysisService::glm_three_factor,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("life_data_regression"),
            QStringLiteral("寿命数据回归"),
            QStringLiteral("Life Data Regression"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("时间"), true, false},
             {QStringLiteral("censor"), QStringLiteral("删失"), true, false},
             {QStringLiteral("covariates"), QStringLiteral("协变量"), true, false}},
            {{QStringLiteral("percentiles"), QStringLiteral("百分位"), QStringLiteral("1,5")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto time = d.role_indices("time");
                const auto censor = d.role_indices("censor");
                const auto covariates = d.role_indices("covariates");
                if (time.empty() || censor.empty() || covariates.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要时间、删失与协变量列。"));
                }
                if (covariates.size() > 3) {
                    return apply_error(QStringLiteral("协变量过多"),
                                       QStringLiteral("窄化实现最多 3 个协变量。"));
                }
                c.chart_type = "life_data_regression";
                c.life_data_regression.time_column =
                    static_cast<std::size_t>(time.front());
                c.life_data_regression.censor_column =
                    static_cast<std::size_t>(censor.front());
                for (int col : covariates) {
                    c.life_data_regression.covariate_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                c.life_data_regression.distribution = "weibull";
                c.life_data_regression.percentile_levels = {1.0, 5.0};
                return {};
            },
            AnalysisService::life_data_regression,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("expanded_gage_unbalanced"),
            QStringLiteral("不平衡 Expanded Gage R&R"),
            QStringLiteral("Expanded Gage Unbalanced"),
            QStringLiteral("统计"),
            QStringLiteral("gage_rr"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量"), true, false},
             {QStringLiteral("part"), QStringLiteral("Part"), true, false},
             {QStringLiteral("operator"), QStringLiteral("Operator"), true, false}},
            {{QStringLiteral("additional"), QStringLiteral("附加因子"), QStringLiteral("false")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto m = d.role_indices("measurement");
                const auto p = d.role_indices("part");
                const auto o = d.role_indices("operator");
                if (m.empty() || p.empty() || o.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要测量、Part 与 Operator 列。"));
                }
                c.chart_type = "expanded_gage_unbalanced";
                c.expanded_gage_unbalanced.measurement_column =
                    static_cast<std::size_t>(m.front());
                c.expanded_gage_unbalanced.part_column =
                    static_cast<std::size_t>(p.front());
                c.expanded_gage_unbalanced.operator_column =
                    static_cast<std::size_t>(o.front());
                const std::string add = normalize(d.line_text("additional"));
                c.expanded_gage_unbalanced.include_additional_factor =
                    add == "true" || add == "1" || add == "yes";
                return {};
            },
            AnalysisService::expanded_gage_unbalanced,
            QStringLiteral("MSA")},
        {
            QStringLiteral("split_plot_analyze"),
            QStringLiteral("裂区析因分析"),
            QStringLiteral("Split-Plot Analyze"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), true, false},
             {QStringLiteral("htc"), QStringLiteral("难改因子"), true, false},
             {QStringLiteral("etc_a"), QStringLiteral("易改因子 A"), true, false},
             {QStringLiteral("wp"), QStringLiteral("Whole Plot"), true, false}},
            {{QStringLiteral("etc_b"), QStringLiteral("易改因子 B"), QStringLiteral("")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto y = d.role_indices("response");
                const auto htc = d.role_indices("htc");
                const auto etc_a = d.role_indices("etc_a");
                const auto wp = d.role_indices("wp");
                if (y.empty() || htc.empty() || etc_a.empty() || wp.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要响应、难改/易改因子与 WP 列。"));
                }
                c.chart_type = "split_plot_analyze";
                c.split_plot_analyze.response_column = static_cast<std::size_t>(y.front());
                c.split_plot_analyze.htc_factor_column = static_cast<std::size_t>(htc.front());
                c.split_plot_analyze.etc_factor_a_column =
                    static_cast<std::size_t>(etc_a.front());
                c.split_plot_analyze.whole_plot_column = static_cast<std::size_t>(wp.front());
                return {};
            },
            AnalysisService::split_plot_analyze,
            QStringLiteral("DOE")},
        {
            QStringLiteral("mixture_process_variable"),
            QStringLiteral("Mixture + 过程变量"),
            QStringLiteral("Mixture Process Variable"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("components"), QStringLiteral("组分"), true, false},
             {QStringLiteral("response"), QStringLiteral("响应"), true, false},
             {QStringLiteral("process"), QStringLiteral("过程变量"), true, false}},
            {{QStringLiteral("order"), QStringLiteral("阶"), QStringLiteral("linear")},
             {QStringLiteral("interaction"), QStringLiteral("组分×过程"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto components = d.role_indices("components");
                const auto response = d.role_indices("response");
                const auto process = d.role_indices("process");
                if (components.size() < 2 || response.empty() || process.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要 2～4 组分、响应与过程变量列。"));
                }
                c.chart_type = "mixture_process_variable";
                for (int col : components) {
                    c.mixture_process_variable.component_columns.push_back(
                        static_cast<std::size_t>(col));
                }
                c.mixture_process_variable.response_column =
                    static_cast<std::size_t>(response.front());
                c.mixture_process_variable.process_column =
                    static_cast<std::size_t>(process.front());
                const std::string order = normalize(d.line_text("order"));
                c.mixture_process_variable.component_order =
                    order.empty() ? "linear" : order;
                const std::string inter = normalize(d.line_text("interaction"));
                c.mixture_process_variable.include_component_process_interaction =
                    inter.empty() || inter == "true" || inter == "1" || inter == "yes";
                return {};
            },
            AnalysisService::mixture_process_variable,
            QStringLiteral("DOE")},
        {
            QStringLiteral("manova_one_way"),
            QStringLiteral("单因子 MANOVA"),
            QStringLiteral("MANOVA One-Way"),
            QStringLiteral("统计"),
            QStringLiteral("one_way_anova"),
            false, true,
            {{QStringLiteral("responses"), QStringLiteral("响应"), true, false},
             {QStringLiteral("factor"), QStringLiteral("因子"), true, false}},
            {{QStringLiteral("wilks"), QStringLiteral("Wilks"), QStringLiteral("true")},
             {QStringLiteral("pillai"), QStringLiteral("Pillai"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto responses = d.role_indices("responses");
                const auto factor = d.role_indices("factor");
                if (responses.size() < 2 || factor.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要 2～4 响应列与 1 因子列。"));
                }
                if (responses.size() > 4) {
                    return apply_error(QStringLiteral("响应过多"),
                                       QStringLiteral("窄化实现最多 4 个响应。"));
                }
                c.chart_type = "manova_one_way";
                for (int col : responses) {
                    c.manova_one_way.response_columns.push_back(static_cast<std::size_t>(col));
                }
                c.manova_one_way.factor_column = static_cast<std::size_t>(factor.front());
                auto flag = [&](const char* key) {
                    const std::string value = normalize(d.line_text(key));
                    return value.empty() || value == "true" || value == "1" || value == "yes";
                };
                c.manova_one_way.wilks = flag("wilks");
                c.manova_one_way.pillai = flag("pillai");
                return {};
            },
            AnalysisService::manova_one_way,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("general_manova"),
            QStringLiteral("General MANOVA"),
            QStringLiteral("General MANOVA"),
            QStringLiteral("统计"),
            QStringLiteral("one_way_anova"),
            false, true,
            {{QStringLiteral("responses"), QStringLiteral("响应"), true, false},
             {QStringLiteral("factor_a"), QStringLiteral("因子 A"), true, false}},
            {{QStringLiteral("factor_b"), QStringLiteral("因子 B"), QStringLiteral("")},
             {QStringLiteral("wilks"), QStringLiteral("Wilks"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto responses = d.role_indices("responses");
                const auto factor_a = d.role_indices("factor_a");
                if (responses.size() < 2 || factor_a.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要 2～4 响应与因子 A。"));
                }
                c.chart_type = "general_manova";
                for (int col : responses) {
                    c.general_manova.response_columns.push_back(static_cast<std::size_t>(col));
                }
                c.general_manova.factor_a_column = static_cast<std::size_t>(factor_a.front());
                const auto factor_b = d.role_indices("factor_b");
                if (!factor_b.empty()) {
                    c.general_manova.factor_b_column = static_cast<std::size_t>(factor_b.front());
                }
                auto flag = [&](const char* key) {
                    const std::string value = normalize(d.line_text(key));
                    return value.empty() || value == "true" || value == "1" || value == "yes";
                };
                c.general_manova.wilks = flag("wilks");
                c.general_manova.pillai = flag("pillai");
                return {};
            },
            AnalysisService::general_manova,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("mixed_effects_reml"),
            QStringLiteral("混合效应 REML"),
            QStringLiteral("Mixed Effects REML"),
            QStringLiteral("统计"),
            QStringLiteral("one_way_anova"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), true, false},
             {QStringLiteral("random"), QStringLiteral("随机因子 A"), true, false}},
            {{QStringLiteral("random_b"), QStringLiteral("随机因子 B"), QStringLiteral("")},
             {QStringLiteral("fixed_a"), QStringLiteral("固定因子 A"), QStringLiteral("")},
             catalog_input(QStringLiteral("reml_method"), QStringLiteral("REML 方法"),
                           QStringLiteral("reml_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto response = d.role_indices("response");
                const auto random = d.role_indices("random");
                if (response.empty() || random.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要响应与随机因子列。"));
                }
                c.chart_type = "mixed_effects_reml";
                c.mixed_effects_reml.response_column = static_cast<std::size_t>(response.front());
                c.mixed_effects_reml.random_factor_column = static_cast<std::size_t>(random.front());
                const auto random_b = d.role_indices("random_b");
                if (!random_b.empty()) {
                    c.mixed_effects_reml.random_factor_b_column =
                        static_cast<std::size_t>(random_b.front());
                }
                const auto fixed_a = d.role_indices("fixed_a");
                if (!fixed_a.empty()) {
                    c.mixed_effects_reml.fixed_factor_a_column =
                        static_cast<std::size_t>(fixed_a.front());
                }
                if (auto err = assign_catalog_enum(
                        c.mixed_effects_reml.reml_method,
                        QStringLiteral("reml_method"),
                        d.line_text("reml_method"),
                        QStringLiteral("reml_method"),
                        QStringLiteral("REML 方法"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::mixed_effects_reml,
            QStringLiteral("ANOVA")},
        {
            QStringLiteral("binary_doe_probit"),
            QStringLiteral("二值 DOE Probit"),
            QStringLiteral("Binary DOE Probit"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("factors"), QStringLiteral("因子"), true, false},
             {QStringLiteral("events"), QStringLiteral("Events"), false, false}},
            {{QStringLiteral("trials"), QStringLiteral("Trials"), QStringLiteral("")},
             catalog_input(QStringLiteral("link"), QStringLiteral("Link"),
                           QStringLiteral("binary_doe_link"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto factors = d.role_indices("factors");
                if (factors.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要至少一个因子列。"));
                }
                c.chart_type = "binary_doe_probit";
                for (int col : factors) {
                    c.binary_doe_probit.factor_columns.push_back(static_cast<std::size_t>(col));
                }
                const auto events = d.role_indices("events");
                const auto trials = d.role_indices("trials");
                if (!events.empty() && !trials.empty()) {
                    c.binary_doe_probit.events_column = static_cast<std::size_t>(events.front());
                    c.binary_doe_probit.trials_column = static_cast<std::size_t>(trials.front());
                }
                if (auto err = assign_catalog_enum(
                        c.binary_doe_probit.link,
                        QStringLiteral("binary_doe_link"),
                        d.line_text("link"),
                        QStringLiteral("link"),
                        QStringLiteral("Link"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::binary_doe_probit,
            QStringLiteral("DOE")},
        {
            QStringLiteral("life_data_lognormal"),
            QStringLiteral("寿命 Lognormal"),
            QStringLiteral("Life Data Lognormal"),
            QStringLiteral("统计"),
            QStringLiteral("probability"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("时间"), true, false},
             {QStringLiteral("event"), QStringLiteral("删失"), true, false}},
            {{QStringLiteral("covariates"), QStringLiteral("协变量（逗号列号）"), QStringLiteral("")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto time = d.role_indices("time");
                const auto event = d.role_indices("event");
                if (time.empty() || event.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要时间与删失列。"));
                }
                c.chart_type = "life_data_lognormal";
                c.life_data_lognormal.time_column = static_cast<std::size_t>(time.front());
                c.life_data_lognormal.event_column = static_cast<std::size_t>(event.front());
                const std::string cov_text = normalize(d.line_text("covariates"));
                if (!cov_text.empty()) {
                    const QStringList parts =
                        QString::fromStdString(cov_text).split(QLatin1Char(','),
                                                                 Qt::SkipEmptyParts);
                    for (const QString& part : parts) {
                        c.life_data_lognormal.covariate_columns.push_back(
                            static_cast<std::size_t>(part.trimmed().toUInt()));
                    }
                }
                return {};
            },
            AnalysisService::life_data_lognormal,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("simple_correspondence"),
            QStringLiteral("简单对应分析"),
            QStringLiteral("Simple Correspondence"),
            QStringLiteral("统计"),
            QStringLiteral("pca"),
            false, true,
            {{QStringLiteral("row_var"), QStringLiteral("行变量"), true, false},
             {QStringLiteral("col_var"), QStringLiteral("列变量"), true, false}},
            {{QStringLiteral("components"), QStringLiteral("组件数"), QStringLiteral("2")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto row = d.role_indices("row_var");
                const auto col = d.role_indices("col_var");
                if (row.empty() || col.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要行变量与列变量。"));
                }
                c.chart_type = "simple_correspondence";
                c.simple_correspondence.row_variable_column =
                    static_cast<std::size_t>(row.front());
                c.simple_correspondence.column_variable_column =
                    static_cast<std::size_t>(col.front());
                if (!read_optional_count(
                        d, "components", c.simple_correspondence.component_count)) {
                    return invalid_count_error(
                        QStringLiteral("组件数"), QStringLiteral("components"));
                }
                return {};
            },
            AnalysisService::simple_correspondence,
            QStringLiteral("多变量")},
        {
            QStringLiteral("multiple_correspondence"),
            QStringLiteral("多重对应分析"),
            QStringLiteral("Multiple Correspondence"),
            QStringLiteral("统计"),
            QStringLiteral("pca"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("分类变量（逗号列号）"), true, false}},
            {{QStringLiteral("components"), QStringLiteral("组件数"), QStringLiteral("2")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const QStringList parts =
                    QString::fromStdString(normalize(d.line_text("variables")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                if (parts.size() < 3 || parts.size() > 6) {
                    return apply_error(QStringLiteral("列数无效"),
                                       QStringLiteral("需要 3～6 个分类变量列。"));
                }
                c.chart_type = "multiple_correspondence";
                for (const QString& part : parts) {
                    c.multiple_correspondence.categorical_columns.push_back(
                        static_cast<std::size_t>(part.trimmed().toUInt()));
                }
                if (!read_optional_count(
                        d, "components", c.multiple_correspondence.component_count)) {
                    return invalid_count_error(
                        QStringLiteral("组件数"), QStringLiteral("components"));
                }
                return {};
            },
            AnalysisService::multiple_correspondence,
            QStringLiteral("多变量")},
        {
            QStringLiteral("nonlinear_regression"),
            QStringLiteral("非线性回归"),
            QStringLiteral("Nonlinear Regression"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), true, false},
             {QStringLiteral("predictor"), QStringLiteral("预测"), true, false}},
            {catalog_input(QStringLiteral("model"), QStringLiteral("模型"),
                           QStringLiteral("nonlinear_model")),
             catalog_input(QStringLiteral("algorithm"), QStringLiteral("算法"),
                           QStringLiteral("nonlinear_algorithm"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const auto y = d.role_indices("response");
                const auto x = d.role_indices("predictor");
                if (y.empty() || x.empty()) {
                    return apply_error(QStringLiteral("列不足"),
                                       QStringLiteral("需要响应与预测列。"));
                }
                c.chart_type = "nonlinear_regression";
                c.nonlinear_regression.response_column = static_cast<std::size_t>(y.front());
                c.nonlinear_regression.predictor_column = static_cast<std::size_t>(x.front());
                if (auto err = assign_catalog_enum(
                        c.nonlinear_regression.model_id,
                        QStringLiteral("nonlinear_model"),
                        d.line_text("model"),
                        QStringLiteral("model"),
                        QStringLiteral("模型"),
                        true)) {
                    return *err;
                }
                if (auto err = assign_catalog_enum(
                        c.nonlinear_regression.algorithm,
                        QStringLiteral("nonlinear_algorithm"),
                        d.line_text("algorithm"),
                        QStringLiteral("algorithm"),
                        QStringLiteral("算法"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::nonlinear_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("pls_regression"),
            QStringLiteral("偏最小二乘回归"),
            QStringLiteral("PLS Regression"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("predictors"), QStringLiteral("预测变量"), true, false}},
            {{QStringLiteral("min_components"), QStringLiteral("最小成分数"), QStringLiteral("1")},
             {QStringLiteral("max_components"), QStringLiteral("最大成分数（0=自动）"), QStringLiteral("0")},
             {QStringLiteral("cv"), QStringLiteral("留一 CV"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.analysis_name = "偏最小二乘回归";
                c.chart_type = "pls_regression";
                c.pls_regression.response_column = static_cast<std::size_t>(response);
                for (const int column : d.role_indices("predictors")) {
                    if (column >= 0) {
                        c.pls_regression.predictor_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                }
                if (c.pls_regression.predictor_columns.size() < 2) {
                    return apply_error(QStringLiteral("预测变量不足"),
                                       QStringLiteral("请至少选择两个预测列。"));
                }
                c.pls_regression.min_components = static_cast<std::size_t>(
                    std::max(1.0, d.line_number("min_components").value_or(1.0)));
                const double max_raw = d.line_number("max_components").value_or(0.0);
                c.pls_regression.max_components =
                    max_raw <= 0.0 ? 0 : static_cast<std::size_t>(max_raw);
                const std::string cv = normalize(d.line_text("cv"));
                c.pls_regression.use_cross_validation = cv != "false" && cv != "0";
                return {};
            },
            AnalysisService::pls_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("orthogonal_regression"),
            QStringLiteral("正交回归"),
            QStringLiteral("Orthogonal Regression"),
            QStringLiteral("统计"),
            QStringLiteral("regression"),
            false, true,
            {{QStringLiteral("x"), QStringLiteral("X 列"), false, false},
             {QStringLiteral("y"), QStringLiteral("Y 列"), false, false}},
            {{QStringLiteral("fit_intercept"), QStringLiteral("拟合截距"), QStringLiteral("true")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const int x_column = d.first_role_index("x");
                const int y_column = d.first_role_index("y");
                if (x_column < 0 || y_column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择 X 与 Y 数值列。"));
                }
                if (x_column == y_column) {
                    return apply_error(QStringLiteral("列重复"),
                                       QStringLiteral("X 与 Y 不能为同一列。"));
                }
                c.analysis_name = "正交回归";
                c.chart_type = "orthogonal_regression";
                c.orthogonal_regression.x_column = static_cast<std::size_t>(x_column);
                c.orthogonal_regression.y_column = static_cast<std::size_t>(y_column);
                c.variable_columns.push_back(static_cast<std::size_t>(x_column));
                c.variable_columns.push_back(static_cast<std::size_t>(y_column));
                const std::string intercept = normalize(d.line_text("fit_intercept"));
                c.orthogonal_regression.fit_intercept =
                    intercept != "false" && intercept != "0";
                c.orthogonal_regression.confidence_level =
                    d.line_number("confidence").value_or(0.95);
                return {};
            },
            AnalysisService::orthogonal_regression,
            QStringLiteral("回归")},
        {
            QStringLiteral("split_plot_design"),
            QStringLiteral("2 水平裂区设计"),
            QStringLiteral("Split-Plot Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("factors"), QStringLiteral("因子名（逗号）"), QStringLiteral("A,B,C")},
             {QStringLiteral("htc"), QStringLiteral("难改因子索引(0-based)"), QStringLiteral("0")},
             {QStringLiteral("replicates"), QStringLiteral("Whole-plot 复制"), QStringLiteral("1")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const QStringList names =
                    QString::fromStdString(normalize(d.line_text("factors")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                if (names.size() < 2 || names.size() > 4) {
                    return apply_error(QStringLiteral("因子数无效"),
                                       QStringLiteral("需要 2～4 个因子。"));
                }
                c.chart_type = "split_plot_design";
                for (const QString& name : names) {
                    c.split_plot_design.factor_names.push_back(name.trimmed().toStdString());
                    c.split_plot_design.low_levels.push_back("-");
                    c.split_plot_design.high_levels.push_back("+");
                }
                if (!read_optional_count(d, "htc", c.split_plot_design.htc_factor_index)) {
                    return invalid_count_error(
                        QStringLiteral("难改因子索引"), QStringLiteral("htc"));
                }
                if (!read_optional_count(
                        d, "replicates", c.split_plot_design.whole_plot_replicates)) {
                    return invalid_count_error(
                        QStringLiteral("Whole-plot 复制"), QStringLiteral("replicates"));
                }
                const std::string rand = normalize(d.line_text("randomize"));
                c.split_plot_design.randomize = rand != "false" && rand != "0";
                return {};
            },
            AnalysisService::split_plot_design,
            QStringLiteral("DOE")},
        {
            QStringLiteral("definitive_screening_design"),
            QStringLiteral("确定性筛选设计"),
            QStringLiteral("Definitive Screening Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("factors"), QStringLiteral("因子名（逗号）"), QStringLiteral("A,B,C,D")},
             {QStringLiteral("centers"), QStringLiteral("中心复制数"), QStringLiteral("0")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const QStringList names =
                    QString::fromStdString(normalize(d.line_text("factors")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                if (names.size() < 4 || names.size() > 12) {
                    return apply_error(QStringLiteral("因子数无效"),
                                       QStringLiteral("需要 4～12 个因子。"));
                }
                c.chart_type = "definitive_screening_design";
                for (const QString& name : names) {
                    c.definitive_screening_design.factor_names.push_back(
                        name.trimmed().toStdString());
                    c.definitive_screening_design.low_levels.push_back("-1");
                    c.definitive_screening_design.center_levels.push_back("0");
                    c.definitive_screening_design.high_levels.push_back("+1");
                }
                if (!read_optional_count(
                        d, "centers", c.definitive_screening_design.center_replicates)) {
                    return invalid_count_error(
                        QStringLiteral("中心复制数"), QStringLiteral("centers"));
                }
                const std::string rand = normalize(d.line_text("randomize"));
                c.definitive_screening_design.randomize = rand != "false" && rand != "0";
                return {};
            },
            AnalysisService::definitive_screening_design,
            QStringLiteral("DOE")},
        {
            QStringLiteral("analyze_definitive_screening"),
            QStringLiteral("分析确定性筛选设计"),
            QStringLiteral("Analyze Definitive Screening"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            true, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("factors"), QStringLiteral("因子列"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.chart_type = "analyze_definitive_screening";
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.analyze_definitive_screening.response_column =
                    static_cast<std::size_t>(response);
                for (int column : d.role_indices("factors")) {
                    if (column == response) {
                        return apply_error(QStringLiteral("列重复"),
                                           QStringLiteral("因子列不能与响应列相同。"));
                    }
                    c.analyze_definitive_screening.factor_columns.push_back(
                        static_cast<std::size_t>(column));
                }
                if (c.analyze_definitive_screening.factor_columns.size() < 4
                    || c.analyze_definitive_screening.factor_columns.size() > 12) {
                    return apply_error(QStringLiteral("因子数无效"),
                                       QStringLiteral("需要 4～12 个因子列。"));
                }
                return {};
            },
            AnalysisService::analyze_definitive_screening,
            QStringLiteral("DOE")},
        {
            QStringLiteral("doe_ccd"),
            QStringLiteral("中心复合设计 CCD"),
            QStringLiteral("Central Composite Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("factor_ids"), QStringLiteral("因素 ID（逗号）"), QStringLiteral("A,B")},
             {QStringLiteral("factor_names"), QStringLiteral("因素名（逗号，可空）"), QStringLiteral("Temperature,Pressure")},
             list_input(QStringLiteral("units"), QStringLiteral("单位（逗号，可空）"), QStringLiteral("C,kPa")),
             {QStringLiteral("low"), QStringLiteral("低水平（逗号数值）"), QStringLiteral("60,100")},
             {QStringLiteral("high"), QStringLiteral("高水平（逗号数值）"), QStringLiteral("80,140")},
             list_input(QStringLiteral("centers"), QStringLiteral("中心（逗号，可空=中点）"), QStringLiteral("")),
             catalog_input(QStringLiteral("variant"), QStringLiteral("变体"),
                           QStringLiteral("ccd_variant")),
             {QStringLiteral("centers_n"), QStringLiteral("中心点数"), QStringLiteral("1")},
             {QStringLiteral("allow_beyond"), QStringLiteral("允许超范围星点(CCC)"), QStringLiteral("false")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("true")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("42")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "中心复合设计";
                c.chart_type = "doe_ccd";
                auto& cfg = c.response_surface_design;
                cfg = {};
                cfg.design_kind = "ccd";
                if (auto err = assign_catalog_enum(
                        cfg.ccd_variant,
                        QStringLiteral("ccd_variant"),
                        d.line_text("variant"),
                        QStringLiteral("variant"),
                        QStringLiteral("变体"))) {
                    return *err;
                }
                if (const auto result = read_surface_factors(d, cfg); !result.valid) {
                    return result;
                }
                const std::string allow = normalize(d.line_text("allow_beyond"));
                cfg.allow_beyond_range =
                    allow == "true" || allow == "1" || allow == "yes";
                const std::string randomize = normalize(d.line_text("randomize"));
                cfg.randomize =
                    randomize.empty() || randomize == "true" || randomize == "1"
                    || randomize == "yes";
                cfg.random_seed = static_cast<std::uint64_t>(
                    std::max(0, d.line_int("seed").value_or(42)));
                return {};
            },
            AnalysisService::doe_response_surface_design,
            QStringLiteral("DOE")},
        {
            QStringLiteral("doe_bbd"),
            QStringLiteral("Box–Behnken 设计"),
            QStringLiteral("Box-Behnken Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("factor_ids"), QStringLiteral("因素 ID（逗号，≥3）"), QStringLiteral("X1,X2,X3")},
             {QStringLiteral("factor_names"), QStringLiteral("因素名（逗号，可空）"), QStringLiteral("Factor1,Factor2,Factor3")},
             list_input(QStringLiteral("units"), QStringLiteral("单位（逗号，可空）"), QStringLiteral("1,1,1")),
             {QStringLiteral("low"), QStringLiteral("低水平（逗号数值）"), QStringLiteral("-1,-1,-1")},
             {QStringLiteral("high"), QStringLiteral("高水平（逗号数值）"), QStringLiteral("1,1,1")},
             list_input(QStringLiteral("centers"), QStringLiteral("中心（逗号，可空=中点）"), QStringLiteral("")),
             {QStringLiteral("centers_n"), QStringLiteral("中心点数"), QStringLiteral("1")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("true")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("7")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Box–Behnken 设计";
                c.chart_type = "doe_bbd";
                auto& cfg = c.response_surface_design;
                cfg = {};
                cfg.design_kind = "bbd";
                cfg.ccd_variant.clear();
                if (const auto result = read_surface_factors(d, cfg); !result.valid) {
                    return result;
                }
                const std::string randomize = normalize(d.line_text("randomize"));
                cfg.randomize =
                    randomize.empty() || randomize == "true" || randomize == "1"
                    || randomize == "yes";
                cfg.random_seed = static_cast<std::uint64_t>(
                    std::max(0, d.line_int("seed").value_or(7)));
                return {};
            },
            AnalysisService::doe_response_surface_design,
            QStringLiteral("DOE")},
        {
            QStringLiteral("doe_d_optimal"),
            QStringLiteral("D-最优设计"),
            QStringLiteral("D-Optimal Design"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {},
            {{QStringLiteral("factor_ids"), QStringLiteral("因素 ID（逗号）"), QStringLiteral("A,B")},
             {QStringLiteral("factor_names"), QStringLiteral("因素名（逗号，可空）"), QStringLiteral("A,B")},
             {QStringLiteral("low"), QStringLiteral("低水平（逗号数值）"), QStringLiteral("-1,-1")},
             {QStringLiteral("high"), QStringLiteral("高水平（逗号数值）"), QStringLiteral("1,1")},
             {QStringLiteral("runs"), QStringLiteral("运行数 n"), QStringLiteral("3")},
             {QStringLiteral("interactions"), QStringLiteral("包含 2FI"), QStringLiteral("false")},
             {QStringLiteral("starts"), QStringLiteral("随机起点数"), QStringLiteral("10")},
             {QStringLiteral("randomize"), QStringLiteral("随机化"), QStringLiteral("true")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("42")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "D-最优设计";
                c.chart_type = "doe_d_optimal";
                auto& cfg = c.doe_d_optimal;
                cfg = {};
                const QStringList ids =
                    QString::fromStdString(normalize(d.line_text("factor_ids")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                const QStringList names =
                    QString::fromStdString(normalize(d.line_text("factor_names")))
                        .split(QLatin1Char(','), Qt::KeepEmptyParts);
                const QStringList lows =
                    QString::fromStdString(normalize(d.line_text("low")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                const QStringList highs =
                    QString::fromStdString(normalize(d.line_text("high")))
                        .split(QLatin1Char(','), Qt::SkipEmptyParts);
                if (ids.size() < 2 || ids.size() > 6) {
                    return apply_error(QStringLiteral("因素数无效"),
                                       QStringLiteral("D-optimal 需要 2～6 个因子。"));
                }
                for (int i = 0; i < ids.size(); ++i) {
                    cfg.factor_ids.push_back(ids[i].trimmed().toStdString());
                    cfg.factor_names.push_back(
                        i < names.size() && !names[i].trimmed().isEmpty()
                            ? names[i].trimmed().toStdString()
                            : ids[i].trimmed().toStdString());
                    bool ok_low = false;
                    bool ok_high = false;
                    const double low = i < lows.size() ? lows[i].trimmed().toDouble(&ok_low) : -1.0;
                    const double high =
                        i < highs.size() ? highs[i].trimmed().toDouble(&ok_high) : 1.0;
                    if (!ok_low || !ok_high) {
                        return apply_error(QStringLiteral("水平无效"),
                                           QStringLiteral("低/高水平必须为数值。"));
                    }
                    cfg.low_levels.push_back(low);
                    cfg.high_levels.push_back(high);
                }
                cfg.run_count = static_cast<std::size_t>(
                    std::max(0, d.line_int("runs").value_or(3)));
                const std::string interactions = normalize(d.line_text("interactions"));
                cfg.include_interactions =
                    interactions == "true" || interactions == "1" || interactions == "yes";
                cfg.random_starts = static_cast<std::size_t>(
                    std::max(1, d.line_int("starts").value_or(10)));
                const std::string randomize = normalize(d.line_text("randomize"));
                cfg.randomize =
                    randomize.empty() || randomize == "true" || randomize == "1"
                    || randomize == "yes";
                cfg.random_seed = static_cast<std::uint64_t>(
                    std::max(0, d.line_int("seed").value_or(42)));
                return {};
            },
            AnalysisService::doe_d_optimal,
            QStringLiteral("DOE")},
        {
            QStringLiteral("reliability"),
            QStringLiteral("可靠性分析（Kaplan-Meier / Weibull）"),
            QStringLiteral("Reliability Analysis"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("寿命/时间"), false, false},
             {QStringLiteral("event"), QStringLiteral("失效指示（1=失效，0=删失；可与删失类型列二选一）"), false, true},
             {QStringLiteral("censor_type"), QStringLiteral("删失类型列（exact/right/left/interval，可选）"), false, true},
             {QStringLiteral("interval_left"), QStringLiteral("区间左界列（interval 行必填）"), false, true},
             {QStringLiteral("interval_right"), QStringLiteral("区间右界列（interval 行必填）"), false, true},
             {QStringLiteral("exposure"), QStringLiteral("暴露量列（可选，列求和）"), false, true},
             {QStringLiteral("failure_mode"), QStringLiteral("失效模式列（可选）"), false, true},
             {QStringLiteral("group"), QStringLiteral("分组列（Log-rank / Fine-Gray 二分类，可选）"), false, true},
             {QStringLiteral("covariate"), QStringLiteral("协变量列（Fine-Gray 连续/多列，可选；≥2 列走多协变量 IPCW，优先于二分类）"), true, true}},
            {catalog_input(QStringLiteral("model"), QStringLiteral("模型"),
                           QStringLiteral("reliability_model")),
             {QStringLiteral("target_mode"), QStringLiteral("Fine-Gray 目标失效模式（留空按名称排序取首项）"),
              QStringLiteral("")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int time = d.first_role_index("time");
                const int event = d.first_role_index("event");
                const int censor_type = d.first_role_index("censor_type");
                if (time < 0 || (event < 0 && censor_type < 0)) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择寿命列，以及失效指示列或删失类型列。"));
                }
                c.analysis_name = "Reliability Analysis";
                c.chart_type = "reliability";
                // A new selection replaces all optional column roles from the previous run.
                c.reliability.event_column.reset();
                c.reliability.censoring_type_column.reset();
                c.reliability.interval_left_column.reset();
                c.reliability.interval_right_column.reset();
                c.reliability.exposure_column.reset();
                c.reliability.time_column = static_cast<std::size_t>(time);
                if (event >= 0) {
                    c.reliability.event_column = static_cast<std::size_t>(event);
                }
                if (censor_type >= 0) {
                    c.reliability.censoring_type_column = static_cast<std::size_t>(censor_type);
                }
                const int interval_left = d.first_role_index("interval_left");
                const int interval_right = d.first_role_index("interval_right");
                if ((interval_left >= 0) != (interval_right >= 0)) {
                    return apply_error(
                        QStringLiteral("区间界列不完整"),
                        QStringLiteral("区间左界与右界列必须同时指定。"));
                }
                if (interval_left >= 0) {
                    c.reliability.interval_left_column =
                        static_cast<std::size_t>(interval_left);
                    c.reliability.interval_right_column =
                        static_cast<std::size_t>(interval_right);
                }
                const int exposure = d.first_role_index("exposure");
                if (exposure >= 0) {
                    c.reliability.exposure_column = static_cast<std::size_t>(exposure);
                }
                const int failure_mode = d.first_role_index("failure_mode");
                c.reliability.fine_gray_target_mode =
                    QString::fromStdString(d.line_text("target_mode")).trimmed().toStdString();
                c.reliability.failure_mode_column.reset();
                c.reliability.group_column.reset();
                if (failure_mode >= 0) {
                    c.reliability.failure_mode_column = static_cast<std::size_t>(failure_mode);
                }
                const int group = d.first_role_index("group");
                if (group >= 0) {
                    c.reliability.group_column = static_cast<std::size_t>(group);
                }
                c.reliability.covariate_columns.clear();
                c.reliability.covariate_column.reset();
                for (const int covariate : d.role_indices("covariate")) {
                    if (covariate < 0) {
                        continue;
                    }
                    c.reliability.covariate_columns.push_back(
                        static_cast<std::size_t>(covariate));
                }
                if (c.reliability.covariate_columns.size() == 1) {
                    c.reliability.covariate_column = c.reliability.covariate_columns.front();
                } else if (c.reliability.covariate_columns.size() > 5) {
                    return apply_error(
                        QStringLiteral("协变量过多"),
                        QStringLiteral("Fine-Gray 多协变量最多 5 列。"));
                }
                if (!c.reliability.fine_gray_target_mode.empty()
                    && (failure_mode < 0 || (group < 0 && c.reliability.covariate_columns.empty()))) {
                    return apply_error(QStringLiteral("Fine-Gray 参数不足"),
                        QStringLiteral("指定目标失效模式时，请选择失效模式列和分组列或协变量列。"),
                        QStringLiteral("target_mode"));
                }
                if (auto err = assign_catalog_enum(
                        c.reliability.model,
                        QStringLiteral("reliability_model"),
                        d.line_text("model"),
                        QStringLiteral("model"),
                        QStringLiteral("模型"))) {
                    return *err;
                }
                return {};
            },
            AnalysisService::reliability,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("accelerated_life"),
            QStringLiteral("加速寿命分析"),
            QStringLiteral("Accelerated Life Testing"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("寿命"), false, false},
             {QStringLiteral("event"), QStringLiteral("失效/删失"), false, false},
             {QStringLiteral("stress"), QStringLiteral("应力（摄氏温度）"), false, false}},
            {{QStringLiteral("use_stress"), QStringLiteral("使用应力（°C）"), QStringLiteral("25")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int time = d.first_role_index("time");
                const int event = d.first_role_index("event");
                const int stress = d.first_role_index("stress");
                if (time < 0 || event < 0 || stress < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择寿命、失效指示与应力列。"));
                }
                c.analysis_name = "加速寿命分析";
                c.chart_type = "accelerated_life";
                c.accelerated_life.time_column = static_cast<std::size_t>(time);
                c.accelerated_life.event_column = static_cast<std::size_t>(event);
                c.accelerated_life.stress_column = static_cast<std::size_t>(stress);
                c.accelerated_life.use_stress_celsius =
                    d.line_number("use_stress").value_or(25.0);
                return {};
            },
            AnalysisService::accelerated_life,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("reliability_warranty"),
            QStringLiteral("保修摘要"),
            QStringLiteral("Warranty Summary"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("exposure_col"), QStringLiteral("暴露量列（可选，列求和优先于标量）"), false, true}},
            {{QStringLiteral("warranty_time"), QStringLiteral("保修窗口 T_w"), QStringLiteral("1000")},
             {QStringLiteral("time_unit"), QStringLiteral("时间单位"), QStringLiteral("hours")},
             {QStringLiteral("exposure"), QStringLiteral("暴露量标量（无列时使用）"), QStringLiteral("1000")},
             {QStringLiteral("reliability"), QStringLiteral("R(T_w)"), QStringLiteral("0.98")},
             {QStringLiteral("model"), QStringLiteral("模型标签"), QStringLiteral("weibull")},
             {QStringLiteral("observed_failures"), QStringLiteral("观察失效数"), QStringLiteral("0")},
             {QStringLiteral("censored"), QStringLiteral("删失数"), QStringLiteral("0")},
             {QStringLiteral("valid"), QStringLiteral("有效观测数"), QStringLiteral("0")},
             catalog_input(QStringLiteral("prediction"), QStringLiteral("是否预测口径"),
                           QStringLiteral("true_false_flag"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "保修摘要";
                c.chart_type = "reliability_warranty";
                c.reliability.warranty_time = d.line_number("warranty_time").value_or(0.0);
                c.reliability.time_unit = normalize(d.line_text("time_unit"));
                c.reliability.exposure = d.line_number("exposure").value_or(0.0);
                c.reliability.reliability_at_warranty =
                    d.line_number("reliability").value_or(-1.0);
                c.reliability.model = normalize(d.line_text("model"));
                if (c.reliability.model.empty()) {
                    return apply_error(QStringLiteral("模型无效"),
                                       QStringLiteral("请选择有效的模型标签。"));
                }
                c.reliability.warranty_observed_failures = static_cast<std::size_t>(
                    std::max(0, d.line_int("observed_failures").value_or(0)));
                c.reliability.warranty_censored_count = static_cast<std::size_t>(
                    std::max(0, d.line_int("censored").value_or(0)));
                c.reliability.warranty_valid_count = static_cast<std::size_t>(
                    std::max(0, d.line_int("valid").value_or(0)));
                std::string prediction_flag;
                if (auto err = assign_catalog_enum(
                        prediction_flag,
                        QStringLiteral("true_false_flag"),
                        d.line_text("prediction"),
                        QStringLiteral("prediction"),
                        QStringLiteral("是否预测口径"),
                        true)) {
                    return *err;
                }
                c.reliability.reliability_is_prediction = prediction_flag == "true";
                const int exposure_col = d.first_role_index("exposure_col");
                if (exposure_col >= 0) {
                    c.reliability.exposure_column = static_cast<std::size_t>(exposure_col);
                }
                return {};
            },
            AnalysisService::reliability_warranty,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("t_power"),
            QStringLiteral("t 功效与样本量"),
            QStringLiteral("t 功效与样本量"),
            QStringLiteral("统计"),
            QStringLiteral("one_sample_t"),
            false, false,
            {},
            {{QStringLiteral("mode"), QStringLiteral("模式"),
              QStringLiteral("one_sample_sample_size / equivalence_one_sample_sample_size / "
                             "doe_factorial_power / tolerance_normal_sample_size / "
                             "tolerance_normal_max_coverage")},
             {QStringLiteral("effect"), QStringLiteral("效应量 / 覆盖率 P / 等价半宽(σ单位)"), QStringLiteral("0.5")},
             {QStringLiteral("target"), QStringLiteral("目标功效或容差置信度"), QStringLiteral("0.8")},
             {QStringLiteral("alpha"), QStringLiteral("显著性水平 / 容差 α*"), QStringLiteral("0.05")},
             hypothesis_alternative_input(),
             {QStringLiteral("sample_size"), QStringLiteral("样本量（计算功效时，可逗号分隔）"), QString()},
             {QStringLiteral("effect_list"), QStringLiteral("效应量列表（可逗号分隔）"), QString()},
             {QStringLiteral("groups"), QStringLiteral("ANOVA 组数 / DOE 因子数 k"), QStringLiteral("3")},
             {QStringLiteral("null_proportion"), QStringLiteral("第一/假设比例或泊松率 / 容差 max k"),
              QStringLiteral("0.5")},
             {QStringLiteral("second_proportion"), QStringLiteral("第二/备择比例或比较率 λ1/λ2 / 容差 P*"),
              QStringLiteral("0.7")},
             {QStringLiteral("observation_length"), QStringLiteral("泊松观测长度 L"),
              QStringLiteral("1")},
             {QStringLiteral("doe_fraction_p"), QStringLiteral("DOE 部分析因 p（0=全因子）"),
              QStringLiteral("0")},
             {QStringLiteral("equivalence_difference"), QStringLiteral("等价真实差(σ单位)"),
              QStringLiteral("0")},
             {catalog_input(QStringLiteral("variance_method"), QStringLiteral("比例方差"),
                            QStringLiteral("t_power_variance_method"))}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "t 功效与样本量";
                c.chart_type = "t_power";
                c.power.mode = normalize(d.line_text("mode"));
                if (c.power.mode.empty()) {
                    c.power.mode = "one_sample_sample_size";
                }
                c.power.effect_size = d.line_number("effect").value_or(0.5);
                c.power.target = d.line_number("target").value_or(0.8);
                c.power.alpha = d.line_number("alpha").value_or(0.05);
                c.power.sample_size = static_cast<std::size_t>(
                    std::max(0, d.line_int("sample_size").value_or(0)));
                c.power.sample_size_list = normalize(d.line_text("sample_size"));
                c.power.effect_size_list = normalize(d.line_text("effect_list"));
                if (c.power.effect_size_list.empty()) {
                    c.power.effect_size_list = normalize(d.line_text("effect"));
                }
                c.power.group_count = static_cast<std::size_t>(
                    std::max(0, d.line_int("groups").value_or(3)));
                c.power.null_proportion =
                    d.line_number("null_proportion").value_or(0.5);
                c.power.second_proportion =
                    d.line_number("second_proportion").value_or(0.7);
                c.power.observation_length =
                    d.line_number("observation_length").value_or(1.0);
                if (!(c.power.observation_length > 0.0)) {
                    c.power.observation_length = 1.0;
                }
                c.power.doe_fraction_p = static_cast<std::size_t>(
                    std::max(0, d.line_int("doe_fraction_p").value_or(0)));
                c.power.doe_replicates = std::max<std::size_t>(1, c.power.sample_size);
                c.power.equivalence_difference =
                    d.line_number("equivalence_difference").value_or(0.0);
                if (AnalysisApplyResult alt =
                        apply_hypothesis_alternative(c.inference.alternative, d);
                    !alt.valid) {
                    return alt;
                }
                if (auto err = assign_catalog_enum(
                        c.power.variance_method,
                        QStringLiteral("t_power_variance_method"),
                        d.line_text("variance_method"),
                        QStringLiteral("variance_method"),
                        QStringLiteral("比例方差"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::t_power,
            QStringLiteral("功效与样本量")},
        {
            QStringLiteral("acf_pacf"),
            QStringLiteral("ACF/PACF"),
            QStringLiteral("自相关与偏自相关"),
            QStringLiteral("统计"),
            QStringLiteral("time_series_plot"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("序列"), false, false}},
            {{QStringLiteral("max_lag"), QStringLiteral("最大滞后（可空=自动）"), QStringLiteral("")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平（带宽）"), QStringLiteral("0.95")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "ACF/PACF";
                c.chart_type = "acf_pacf";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择数值序列列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.graph.bin_count = d.line_int("max_lag").value_or(0);
                c.inference.confidence_level =
                    d.line_number("confidence").value_or(0.95);
                return {};
            },
            AnalysisService::acf_pacf,
            QStringLiteral("时间序列")},
        // ------------------------------------------------------------ 图形
        {
            QStringLiteral("histogram"),
            QStringLiteral("直方图"),
            QStringLiteral("直方图"),
            QStringLiteral("图形"),
            QStringLiteral("histogram"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（可多选）"), true, false},
             {QStringLiteral("by"), QStringLiteral("分组变量"), false, true}},
            {{QStringLiteral("bins"), QStringLiteral("组数（可选）"), QStringLiteral("留空则自动")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.chart_type = "histogram";
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.empty()) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择连续变量列。"));
                }
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.graph.bin_count = d.line_int("bins").value_or(0);
                if (d.first_role_index("by") >= 0) {
                    c.by_column = static_cast<std::size_t>(d.first_role_index("by"));
                    c.graph.by_column = c.by_column;
                }
                return {};
            },
            AnalysisService::histogram,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("eda_4plot"),
            QStringLiteral("EDA 四图"),
            QStringLiteral("EDA 四图（NIST）"),
            QStringLiteral("图形"),
            QStringLiteral("histogram"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false}},
            {{QStringLiteral("bins"), QStringLiteral("直方图组数（可选）"), QStringLiteral("留空则自动")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "EDA 四图";
                c.chart_type = "eda_4plot";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择连续变量列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.graph.bin_count = d.line_int("bins").value_or(0);
                return {};
            },
            AnalysisService::eda_4plot,
            QStringLiteral("时间 / 条形 / 其他")},
        {
            QStringLiteral("boxplot"),
            QStringLiteral("箱线图"),
            QStringLiteral("箱线图"),
            QStringLiteral("图形"),
            QStringLiteral("boxplot"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（可多选）"), true, false},
             {QStringLiteral("by"), QStringLiteral("分类变量"), false, true}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.chart_type = "boxplot";
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.empty()) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择连续变量列。"));
                }
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (d.first_role_index("by") >= 0) {
                    c.by_column = static_cast<std::size_t>(
                        d.first_role_index("by"));
                }
                return {};
            },
            AnalysisService::boxplot,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("dotplot"),
            QStringLiteral("点图"),
            QStringLiteral("点图"),
            QStringLiteral("图形"),
            QStringLiteral("histogram"),
            false, true,
            {{QStringLiteral("y_variable"), QStringLiteral("Y 变量（可多选）"), true, false},
             {QStringLiteral("by"), QStringLiteral("分组变量"), false, true}},
            {catalog_input(QStringLiteral("layout"), QStringLiteral("布局"),
                           QStringLiteral("dotplot_layout")),
             {QStringLiteral("jitter"), QStringLiteral("jitter"), QStringLiteral("true")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "点图";
                c.chart_type = "dotplot";
                c.graph.graph_kind = "dotplot";
                const std::vector<int> y_columns = d.role_indices("y_variable");
                if (y_columns.empty()) {
                    return apply_error(QStringLiteral("未选择 Y"),
                                       QStringLiteral("请选择至少一个 Y 变量。"));
                }
                c.graph.variable_columns.clear();
                for (const int column : y_columns) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.graph.y_column = static_cast<std::size_t>(y_columns.front());
                if (d.first_role_index("by") >= 0) {
                    c.graph.by_column =
                        static_cast<std::size_t>(d.first_role_index("by"));
                }
                if (auto err = assign_catalog_enum(
                        c.graph.dotplot_layout_mode,
                        QStringLiteral("dotplot_layout"),
                        d.line_text("layout"),
                        QStringLiteral("layout"),
                        QStringLiteral("布局"),
                        true)) {
                    return *err;
                }
                const std::string jitter = normalize(d.line_text("jitter"));
                c.graph.dotplot_jitter = jitter != "false" && jitter != "0";
                return {};
            },
            GraphService::run,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("pareto"),
            QStringLiteral("柏拉图"),
            QStringLiteral("柏拉图"),
            QStringLiteral("质量工具"),
            QStringLiteral("pareto"),
            false, true,
            {{QStringLiteral("category"), QStringLiteral("缺陷类别"), false, false},
             {QStringLiteral("counts"), QStringLiteral("计数列"), false, true}},
            {{QStringLiteral("other_threshold"), QStringLiteral("Other 合并阈值（可选 %）"),
              QStringLiteral("例如 95；留空则不合并")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.chart_type = "pareto";
                const int column = d.first_role_index("category");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择缺陷类别列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                if (d.first_role_index("counts") >= 0) {
                    c.selection.defect_count_column = static_cast<std::size_t>(
                        d.first_role_index("counts"));
                }
                const std::optional<double> threshold =
                    d.line_number("other_threshold");
                if (threshold.has_value() && *threshold >= 0.0 && *threshold <= 100.0) {
                    c.pareto_other_threshold_percent = threshold;
                } else if (threshold.has_value()) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("Other 合并阈值必须在 0 到 100 之间。"));
                }
                return {};
            },
            AnalysisService::pareto,
            QStringLiteral("质量图 / 规划")},
        {
            QStringLiteral("run_chart"),
            QStringLiteral("运行图"),
            QStringLiteral("运行图"),
            QStringLiteral("质量工具"),
            QStringLiteral("time_series"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("数值观测（一列）"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择一列数值观测。"));
                }
                c.analysis_name = "运行图";
                c.chart_type = "run_chart";
                c.variable_columns = {static_cast<std::size_t>(column)};
                return {};
            },
            AnalysisService::run_chart,
            QStringLiteral("质量图 / 规划")},
        {
            QStringLiteral("cause_and_effect"),
            QStringLiteral("因果图"),
            QStringLiteral("因果图（鱼骨）"),
            QStringLiteral("质量工具"),
            QStringLiteral("pareto"),
            false, true,
            {{QStringLiteral("category"), QStringLiteral("类别列"), false, false},
             {QStringLiteral("cause"), QStringLiteral("原因列"), false, false}},
            {{QStringLiteral("effect_title"), QStringLiteral("效应标题"),
              QStringLiteral("默认：效应")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int category = d.first_role_index("category");
                const int cause = d.first_role_index("cause");
                if (category < 0 || cause < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择类别列与原因列。"));
                }
                c.analysis_name = "因果图";
                c.chart_type = "cause_and_effect";
                c.variable_columns = {
                    static_cast<std::size_t>(category),
                    static_cast<std::size_t>(cause)};
                c.effect_title = d.line_text("effect_title");
                if (c.effect_title.empty()) {
                    c.effect_title = "效应";
                }
                return {};
            },
            AnalysisService::cause_and_effect,
            QStringLiteral("质量图 / 规划")},
        {
            QStringLiteral("density_plot"),
            QStringLiteral("密度图"),
            QStringLiteral("密度图"),
            QStringLiteral("图形"),
            QStringLiteral("histogram"),
            false, true,
            {{QStringLiteral("variable"), QStringLiteral("变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "密度图";
                c.chart_type = "density_plot";
                c.graph.graph_kind = "density";
                const int column = d.first_role_index("variable");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择连续变量。"));
                }
                c.graph.x_column = static_cast<std::size_t>(column);
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("hexbin_plot"),
            QStringLiteral("Hexbin"),
            QStringLiteral("Hexbin / 二维分箱"),
            QStringLiteral("图形"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("x_variable"), QStringLiteral("X 变量"), false, false},
             {QStringLiteral("y_variable"), QStringLiteral("Y 变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("bins"), QStringLiteral("分箱数（0=自动）"), QStringLiteral("0")},
             {QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Hexbin";
                c.chart_type = "hexbin_plot";
                c.graph.graph_kind = "hexbin";
                const int x = d.first_role_index("x_variable");
                const int y = d.first_role_index("y_variable");
                if (x < 0 || y < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择 X 与 Y。"));
                }
                c.graph.x_column = static_cast<std::size_t>(x);
                c.graph.y_column = static_cast<std::size_t>(y);
                c.graph.bin_count = d.line_int("bins").value_or(0);
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("violin_plot"),
            QStringLiteral("小提琴图"),
            QStringLiteral("小提琴图"),
            QStringLiteral("图形"),
            QStringLiteral("boxplot"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（可多选）"), true, false},
             {QStringLiteral("by"), QStringLiteral("分类变量"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "小提琴图";
                c.chart_type = "violin_plot";
                c.graph.graph_kind = "violin";
                const std::vector<int> columns = d.role_indices("variables");
                if (columns.empty()) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择连续变量列。"));
                }
                c.graph.variable_columns.clear();
                for (const int column : columns) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.graph.y_column = static_cast<std::size_t>(columns.front());
                if (d.first_role_index("by") >= 0) {
                    c.graph.by_column =
                        static_cast<std::size_t>(d.first_role_index("by"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("bar_chart"),
            QStringLiteral("条形图"),
            QStringLiteral("条形图"),
            QStringLiteral("图形"),
            QStringLiteral("pareto"),
            false, true,
            {{QStringLiteral("category"), QStringLiteral("类别"), false, false},
             {QStringLiteral("value"), QStringLiteral("数值变量（可多选）"), true, true},
             {QStringLiteral("weight"), QStringLiteral("权重/计数"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "条形图";
                c.chart_type = "bar_chart";
                c.graph.graph_kind = "bar";
                const int category = d.first_role_index("category");
                if (category < 0) {
                    return apply_error(QStringLiteral("未选择类别"),
                                       QStringLiteral("请选择分类变量。"));
                }
                c.graph.x_column = static_cast<std::size_t>(category);
                const std::vector<int> value_columns = d.role_indices("value");
                c.graph.variable_columns.clear();
                for (const int column : value_columns) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (!value_columns.empty()) {
                    c.graph.y_column = static_cast<std::size_t>(value_columns.front());
                }
                if (d.first_role_index("weight") >= 0) {
                    c.graph.weight_column =
                        static_cast<std::size_t>(d.first_role_index("weight"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("时间 / 条形 / 其他")},
        {
            QStringLiteral("scatter_plot"),
            QStringLiteral("散点图"),
            QStringLiteral("散点图"),
            QStringLiteral("图形"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("x_variable"), QStringLiteral("X 变量"), false, false},
             {QStringLiteral("y_variable"), QStringLiteral("Y 变量（可多选）"), true, false},
             {QStringLiteral("by"), QStringLiteral("分组变量（图内着色）"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true},
             {QStringLiteral("label"), QStringLiteral("标签变量"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "散点图";
                c.chart_type = "scatter_plot";
                c.graph.graph_kind = "scatter";
                const int x = d.first_role_index("x_variable");
                const std::vector<int> y_columns = d.role_indices("y_variable");
                if (x < 0 || y_columns.empty()) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择 X 变量和至少一个 Y 变量。"));
                }
                c.graph.x_column = static_cast<std::size_t>(x);
                c.graph.variable_columns.clear();
                for (const int column : y_columns) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.graph.y_column = static_cast<std::size_t>(y_columns.front());
                if (d.first_role_index("by") >= 0) {
                    c.graph.by_column =
                        static_cast<std::size_t>(d.first_role_index("by"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                if (d.first_role_index("label") >= 0) {
                    c.graph.label_column =
                        static_cast<std::size_t>(d.first_role_index("label"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("graph_gallery"),
            QStringLiteral("探索性图形"),
            QStringLiteral("Graph Gallery"),
            QStringLiteral("图形"),
            QStringLiteral("scatter"),
            false, true,
            {{QStringLiteral("x_variable"), QStringLiteral("X 变量"), false, true},
             {QStringLiteral("y_variable"), QStringLiteral("Y 变量"), false, true},
             {QStringLiteral("category"), QStringLiteral("类别"), false, true},
             {QStringLiteral("by"), QStringLiteral("分组变量"), false, true}},
            {},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "探索性图形";
                c.chart_type = "graph_gallery";
                c.graph_gallery.gallery_kind = "scatter";
                const int x = d.first_role_index("x_variable");
                const int y = d.first_role_index("y_variable");
                const int category = d.first_role_index("category");
                const int by = d.first_role_index("by");
                if (x >= 0) {
                    c.graph_gallery.x_column = static_cast<std::size_t>(x);
                }
                if (y >= 0) {
                    c.graph_gallery.y_column = static_cast<std::size_t>(y);
                }
                if (category >= 0) {
                    c.graph_gallery.category_column = static_cast<std::size_t>(category);
                }
                if (by >= 0) {
                    c.graph_gallery.by_column = static_cast<std::size_t>(by);
                }
                return {};
            },
            GraphService::graph_gallery,
            QStringLiteral("探索性图形")},
        {
            QStringLiteral("interval_plot"),
            QStringLiteral("区间散点图"),
            QStringLiteral("区间散点图"),
            QStringLiteral("图形"),
            QStringLiteral("interval"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应变量"), false, false},
             {QStringLiteral("category"), QStringLiteral("分类变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")},
             {QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "区间散点图";
                c.chart_type = "interval_plot";
                c.graph.graph_kind = "interval";
                const int response = d.first_role_index("response");
                const int category = d.first_role_index("category");
                if (response < 0 || category < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择响应变量和分类变量。"));
                }
                c.graph.y_column = static_cast<std::size_t>(response);
                c.graph.by_column = static_cast<std::size_t>(category);
                c.graph.confidence_level = d.line_number("confidence").value_or(0.95);
                if (!(c.graph.confidence_level > 0.0 && c.graph.confidence_level < 1.0)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("置信水平必须在 0 到 1 之间。"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("时间 / 条形 / 其他")},
        {
            QStringLiteral("correlation_plot"),
            QStringLiteral("相关图"),
            QStringLiteral("相关图"),
            QStringLiteral("图形"),
            QStringLiteral("correlation"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（可多选）"), true, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                            QStringLiteral("correlation_method"))},
             {QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")},
             {QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "相关图";
                c.chart_type = "correlation_plot";
                c.graph.graph_kind = "correlation";
                c.graph.variable_columns.clear();
                for (const int column : d.role_indices("variables")) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (c.graph.variable_columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("相关图至少需要两个连续变量。"));
                }
                if (auto err = assign_catalog_enum(
                        c.graph.correlation_method,
                        QStringLiteral("correlation_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"))) {
                    return *err;
                }
                c.graph.confidence_level = d.line_number("confidence").value_or(0.95);
                if (!(c.graph.confidence_level > 0.0 && c.graph.confidence_level < 1.0)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("置信水平必须在 0 到 1 之间。"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("bubble_plot"),
            QStringLiteral("气泡图"),
            QStringLiteral("气泡图"),
            QStringLiteral("图形"),
            QStringLiteral("bubble"),
            false, true,
            {{QStringLiteral("x_variable"), QStringLiteral("X 变量"), false, false},
             {QStringLiteral("y_variable"), QStringLiteral("Y 变量"), false, false},
             {QStringLiteral("size_variable"), QStringLiteral("气泡大小变量"), false, false},
             {QStringLiteral("by"), QStringLiteral("分组变量"), false, true},
             {QStringLiteral("label"), QStringLiteral("标签变量"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "气泡图";
                c.chart_type = "bubble_plot";
                c.graph.graph_kind = "bubble";
                const int x = d.first_role_index("x_variable");
                const int y = d.first_role_index("y_variable");
                const int size = d.first_role_index("size_variable");
                if (x < 0 || y < 0 || size < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择 X、Y 和气泡大小变量。"));
                }
                c.graph.x_column = static_cast<std::size_t>(x);
                c.graph.y_column = static_cast<std::size_t>(y);
                c.graph.size_column = static_cast<std::size_t>(size);
                if (d.first_role_index("by") >= 0) {
                    c.graph.by_column =
                        static_cast<std::size_t>(d.first_role_index("by"));
                }
                if (d.first_role_index("label") >= 0) {
                    c.graph.label_column =
                        static_cast<std::size_t>(d.first_role_index("label"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("simplex_design_plot"),
            QStringLiteral("混料三角图"),
            QStringLiteral("Simplex Design Plot"),
            QStringLiteral("图形"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("components"),
              QStringLiteral("分量列（3～4，可多选）"),
              true,
              false,
              {datalab::domain::ColumnType::numeric},
              3,
              4}},
            {},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "混料三角图";
                c.chart_type = "simplex_design_plot";
                c.graph.graph_kind = "simplex";
                const std::vector<int> components = d.role_indices("components");
                if (components.size() < 3 || components.size() > 4) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择 3～4 个分量列。"));
                }
                c.graph.variable_columns.clear();
                for (const int column : components) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.graph.simplex_layout_mode = "single";
                c.graph.simplex_unit_mode = "proportions";
                return {};
            },
            GraphService::run,
            QStringLiteral("DOE")},
        {
            QStringLiteral("mosaic_plot"),
            QStringLiteral("马赛克图"),
            QStringLiteral("Mosaic Plot"),
            QStringLiteral("图形"),
            QStringLiteral("chi_square"),
            false, true,
            {{QStringLiteral("categories"),
              QStringLiteral("分类列（2～3，可多选）"),
              true,
              false,
              {datalab::domain::ColumnType::categorical},
              2,
              3}},
            {},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "马赛克图";
                c.chart_type = "mosaic_plot";
                c.graph.graph_kind = "mosaic";
                const std::vector<int> columns = d.role_indices("categories");
                if (columns.size() < 2 || columns.size() > 3) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择 2～3 个分类列。"));
                }
                c.graph.variable_columns.clear();
                for (const int column : columns) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.graph.mosaic_measure_mode = "count";
                c.graph.mosaic_max_combinations = 30;
                return {};
            },
            GraphService::run,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("chi_square_mosaic_link"),
            QStringLiteral("卡方–马赛克联动"),
            QStringLiteral("Chi-Square Mosaic Link"),
            QStringLiteral("图形"),
            QStringLiteral("chi_square"),
            false, true,
            {{QStringLiteral("row_category"), QStringLiteral("行分类列"), false, false},
             {QStringLiteral("column_category"), QStringLiteral("列分类列"), false, false}},
            {},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int row = d.first_role_index("row_category");
                const int column = d.first_role_index("column_category");
                if (row < 0 || column < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择行分类列和列分类列。"));
                }
                if (row == column) {
                    return apply_error(QStringLiteral("列无效"),
                                       QStringLiteral("行分类列与列分类列必须不同。"));
                }
                c.analysis_name = "卡方–马赛克联动";
                c.chart_type = "chi_square_mosaic_link";
                c.chi_square_mosaic_link.row_category_column = static_cast<std::size_t>(row);
                c.chi_square_mosaic_link.column_category_column = static_cast<std::size_t>(column);
                c.chi_square_mosaic_link.table_mode = "association";
                c.chi_square_mosaic_link.include_percent_tables = true;
                c.chi_square_mosaic_link.include_cell_statistics = true;
                c.chi_square_mosaic_link.include_adjusted_residual_heatmap = true;
                c.chi_square_mosaic_link.include_mosaic_plot = true;
                c.chi_square_mosaic_link.mosaic_measure_mode = "count";
                c.chi_square_mosaic_link.mosaic_max_combinations = 30;
                return {};
            },
            GraphService::chi_square_mosaic_link,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("probability_plot"),
            QStringLiteral("概率图"),
            QStringLiteral("正态概率图"),
            QStringLiteral("图形"),
            QStringLiteral("probability"),
            false, true,
            {{QStringLiteral("variable"), QStringLiteral("变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "正态概率图";
                c.chart_type = "probability_plot";
                c.graph.graph_kind = "probability";
                const int column = d.first_role_index("variable");
                if (column < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择连续变量。"));
                }
                c.graph.y_column = static_cast<std::size_t>(column);
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("ecdf_plot"),
            QStringLiteral("经验累积分布图"),
            QStringLiteral("经验累积分布图"),
            QStringLiteral("图形"),
            QStringLiteral("ecdf"),
            false, true,
            {{QStringLiteral("variable"), QStringLiteral("变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "经验累积分布图";
                c.chart_type = "ecdf_plot";
                c.graph.graph_kind = "ecdf";
                const int column = d.first_role_index("variable");
                if (column < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择连续变量。"));
                }
                c.graph.y_column = static_cast<std::size_t>(column);
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("分布与单变量")},
        {
            QStringLiteral("matrix_plot"),
            QStringLiteral("矩阵图"),
            QStringLiteral("矩阵图"),
            QStringLiteral("图形"),
            QStringLiteral("matrix"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), true, false},
             {QStringLiteral("by"), QStringLiteral("分组变量"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "矩阵图";
                c.chart_type = "matrix_plot";
                c.graph.graph_kind = "matrix";
                for (const int column : d.role_indices("variables")) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (c.graph.variable_columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("矩阵图至少需要两个连续变量。"));
                }
                if (d.first_role_index("by") >= 0) {
                    c.graph.by_column = static_cast<std::size_t>(d.first_role_index("by"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("marginal_plot"),
            QStringLiteral("边际图"),
            QStringLiteral("边际图"),
            QStringLiteral("图形"),
            QStringLiteral("marginal"),
            false, true,
            {{QStringLiteral("x_variable"), QStringLiteral("X 变量"), false, false},
             {QStringLiteral("y_variable"), QStringLiteral("Y 变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "边际图";
                c.chart_type = "marginal_plot";
                c.graph.graph_kind = "marginal";
                const int x = d.first_role_index("x_variable");
                const int y = d.first_role_index("y_variable");
                if (x < 0 || y < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择 X 变量和 Y 变量。"));
                }
                c.graph.x_column = static_cast<std::size_t>(x);
                c.graph.y_column = static_cast<std::size_t>(y);
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("时间 / 条形 / 其他")},
        {
            QStringLiteral("parallel_plot"),
            QStringLiteral("平行坐标图"),
            QStringLiteral("平行坐标图"),
            QStringLiteral("图形"),
            QStringLiteral("parallel"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), true, false},
             {QStringLiteral("by"), QStringLiteral("分组变量"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "平行坐标图";
                c.chart_type = "parallel_plot";
                c.graph.graph_kind = "parallel";
                for (const int column : d.role_indices("variables")) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (c.graph.variable_columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("平行坐标图至少需要两个连续变量。"));
                }
                if (d.first_role_index("by") >= 0) {
                    c.graph.by_column = static_cast<std::size_t>(d.first_role_index("by"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("heatmap_plot"),
            QStringLiteral("热图"),
            QStringLiteral("热图"),
            QStringLiteral("图形"),
            QStringLiteral("heatmap"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("相关变量"), true, true},
             {QStringLiteral("x_variable"), QStringLiteral("列类别"), false, true},
             {QStringLiteral("y_variable"), QStringLiteral("行类别"), false, true},
             {QStringLiteral("z_variable"), QStringLiteral("数值"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{catalog_input(QStringLiteral("method"), QStringLiteral("相关方法"),
                            QStringLiteral("correlation_method"))},
             {QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "热图";
                c.chart_type = "heatmap_plot";
                c.graph.graph_kind = "heatmap";
                for (const int column : d.role_indices("variables")) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (d.first_role_index("x_variable") >= 0) {
                    c.graph.x_column = static_cast<std::size_t>(d.first_role_index("x_variable"));
                }
                if (d.first_role_index("y_variable") >= 0) {
                    c.graph.y_column = static_cast<std::size_t>(d.first_role_index("y_variable"));
                }
                if (d.first_role_index("z_variable") >= 0) {
                    c.graph.z_column = static_cast<std::size_t>(d.first_role_index("z_variable"));
                }
                if (auto err = assign_catalog_enum(
                        c.graph.correlation_method,
                        QStringLiteral("correlation_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("相关方法"))) {
                    return *err;
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                if (c.graph.variable_columns.size() < 2
                    && !(c.graph.x_column.has_value() && c.graph.y_column.has_value()
                         && c.graph.z_column.has_value())) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择至少两个连续变量，或行/列类别和数值。"));
                }
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("time_series_plot"),
            QStringLiteral("时间序列图"),
            QStringLiteral("时间序列图"),
            QStringLiteral("图形"),
            QStringLiteral("time_series"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("时间变量"), false, false},
             {QStringLiteral("value"), QStringLiteral("数值变量（可多选）"), true, false},
             {QStringLiteral("by"), QStringLiteral("分组变量"), false, true},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {catalog_input(QStringLiteral("connect_missing"), QStringLiteral("连接缺失间隔"),
                           QStringLiteral("yes_no_choice")),
             {QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "时间序列图";
                c.chart_type = "time_series_plot";
                c.graph.graph_kind = "time_series";
                const int time = d.first_role_index("time");
                const std::vector<int> value_columns = d.role_indices("value");
                if (time < 0 || value_columns.empty()) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择时间变量和至少一个数值变量。"));
                }
                c.graph.time_column = static_cast<std::size_t>(time);
                c.graph.x_column = static_cast<std::size_t>(time);
                c.graph.variable_columns.clear();
                for (const int column : value_columns) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.graph.y_column = static_cast<std::size_t>(value_columns.front());
                if (d.first_role_index("by") >= 0) {
                    c.graph.by_column = static_cast<std::size_t>(d.first_role_index("by"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                std::string connect_missing;
                if (auto err = assign_catalog_enum(
                        connect_missing,
                        QStringLiteral("yes_no_choice"),
                        d.line_text("connect_missing"),
                        QStringLiteral("connect_missing"),
                        QStringLiteral("连接缺失间隔"),
                        true)) {
                    return *err;
                }
                c.graph.connect_missing = connect_missing == "yes";
                return {};
            },
            GraphService::run,
            QStringLiteral("时间 / 条形 / 其他")},
        {
            QStringLiteral("area_plot"),
            QStringLiteral("区域图"),
            QStringLiteral("区域图"),
            QStringLiteral("图形"),
            QStringLiteral("area"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("顺序/时间变量"), false, false},
             {QStringLiteral("value"), QStringLiteral("数值变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "区域图";
                c.chart_type = "area_plot";
                c.graph.graph_kind = "area";
                const int time = d.first_role_index("time");
                const int value = d.first_role_index("value");
                if (time < 0 || value < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择顺序变量和数值变量。"));
                }
                c.graph.time_column = static_cast<std::size_t>(time);
                c.graph.x_column = static_cast<std::size_t>(time);
                c.graph.y_column = static_cast<std::size_t>(value);
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("时间 / 条形 / 其他")},
        {
            QStringLiteral("contour_plot"),
            QStringLiteral("等值线图"),
            QStringLiteral("等值线图"),
            QStringLiteral("图形"),
            QStringLiteral("contour"),
            false, true,
            {{QStringLiteral("x_variable"), QStringLiteral("X 变量"), false, false},
             {QStringLiteral("y_variable"), QStringLiteral("Y 变量"), false, false},
             {QStringLiteral("z_variable"), QStringLiteral("Z 变量"), false, false},
             {QStringLiteral("facet"), QStringLiteral("分面变量（多面板）"), false, true}},
            {{QStringLiteral("levels"), QStringLiteral("等值线层数"), QStringLiteral("8")},
             {QStringLiteral("facet_max_panels"), QStringLiteral("分面最大面板数"),
              QStringLiteral("6")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "等值线图";
                c.chart_type = "contour_plot";
                c.graph.graph_kind = "contour";
                const int x = d.first_role_index("x_variable");
                const int y = d.first_role_index("y_variable");
                const int z = d.first_role_index("z_variable");
                if (x < 0 || y < 0 || z < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择 X、Y 和 Z 变量。"));
                }
                c.graph.x_column = static_cast<std::size_t>(x);
                c.graph.y_column = static_cast<std::size_t>(y);
                c.graph.z_column = static_cast<std::size_t>(z);
                c.graph.contour_levels = d.line_int("levels").value_or(8);
                if (c.graph.contour_levels < 2 || c.graph.contour_levels > 20) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("等值线层数必须在 2 到 20 之间。"));
                }
                if (d.first_role_index("facet") >= 0) {
                    c.graph.facet_column =
                        static_cast<std::size_t>(d.first_role_index("facet"));
                }
                c.graph.facet_max_panels =
                    std::clamp(d.line_int("facet_max_panels").value_or(6), 1, 12);
                return {};
            },
            GraphService::run,
            QStringLiteral("关系与多元")},
        {
            QStringLiteral("pie_plot"),
            QStringLiteral("饼图"),
            QStringLiteral("饼图"),
            QStringLiteral("图形"),
            QStringLiteral("pie"),
            false, true,
            {{QStringLiteral("category"), QStringLiteral("分类变量"), false, false},
             {QStringLiteral("weight"), QStringLiteral("权重/计数"), false, true}},
            {{QStringLiteral("other_threshold"), QStringLiteral("小类别合并阈值 %"),
              QStringLiteral("5")}},
            [](AnalysisConfiguration& c,
               const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "饼图";
                c.chart_type = "pie_plot";
                c.graph.graph_kind = "pie";
                const int category = d.first_role_index("category");
                if (category < 0) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请选择分类变量。"));
                }
                if (d.role_indices("category").size() > 1) {
                    return apply_error(QStringLiteral("变量过多"),
                                       QStringLiteral("饼图只能选择一个分类变量。"));
                }
                c.graph.x_column = static_cast<std::size_t>(category);
                if (d.first_role_index("weight") >= 0) {
                    c.graph.weight_column =
                        static_cast<std::size_t>(d.first_role_index("weight"));
                }
                c.graph.other_threshold_percent =
                    d.line_number("other_threshold").value_or(5.0);
                if (c.graph.other_threshold_percent < 0.0
                    || c.graph.other_threshold_percent > 100.0) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("小类别合并阈值必须在 0 到 100 之间。"));
                }
                return {};
            },
            GraphService::run,
            QStringLiteral("时间 / 条形 / 其他")},
        // ------------------------------------------------------------ 控制图
        {
            QStringLiteral("imr"),
            QStringLiteral("I-MR 控制图"),
            QStringLiteral("I-MR 控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("imr"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {{QStringLiteral("mr_length"), QStringLiteral("移动极差长度"), QStringLiteral("2")},
             catalog_input(QStringLiteral("sigma_method"), QStringLiteral("σ 方法"),
                           QStringLiteral("imr_sigma_method")),
             catalog_input(QStringLiteral("use_nelson_estimate"), QStringLiteral("Nelson estimate"),
                           QStringLiteral("zero_one_flag")),
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("individuals")),
             {QStringLiteral("historical_center"), QStringLiteral("历史均值"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma"), QStringLiteral("历史 Sigma"),
              QStringLiteral("可选")},
             {QStringLiteral("estimation_count"), QStringLiteral("用前 k 个观测估计"),
              QStringLiteral("可选，其余只监控")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                if (auto ec = apply_estimation_count(c, d); !ec.valid) {
                    return ec;
                }
                c.analysis_name = "I-MR 控制图";
                c.chart_type = "imr";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                c.control.moving_range_length = d.line_int("mr_length").value_or(2);
                if (auto err = assign_catalog_enum(
                        c.control.sigma_method,
                        QStringLiteral("imr_sigma_method"),
                        d.line_text("sigma_method"),
                        QStringLiteral("sigma_method"),
                        QStringLiteral("σ 方法"),
                        true)) {
                    return *err;
                }
                std::string nelson_flag;
                if (auto err = assign_catalog_enum(
                        nelson_flag,
                        QStringLiteral("zero_one_flag"),
                        d.line_text("use_nelson_estimate"),
                        QStringLiteral("use_nelson_estimate"),
                        QStringLiteral("Nelson estimate"),
                        true)) {
                    return *err;
                }
                c.control.use_nelson_estimate = nelson_flag == "1";
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                c.control.historical_center = d.line_number("historical_center");
                c.control.historical_sigma = d.line_number("historical_sigma");
                return {};
            },
            AnalysisService::individuals_moving_range,
            QStringLiteral("计量图")},
        {
            QStringLiteral("xbar_r"),
            QStringLiteral("Xbar-R 控制图"),
            QStringLiteral("Xbar-R 控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("xbar_r"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false},
             {QStringLiteral("subgroup"), QStringLiteral("子组列"), false, true},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {{QStringLiteral("subgroup_size"), QStringLiteral("子组大小"), QStringLiteral("5")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("xbar")),
             {QStringLiteral("historical_center"), QStringLiteral("历史均值"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma"), QStringLiteral("历史 Sigma"),
              QStringLiteral("可选")},
             {QStringLiteral("estimation_count"), QStringLiteral("用前 k 个子组估计"),
              QStringLiteral("可选，其余只监控")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                if (auto ec = apply_estimation_count(c, d); !ec.valid) {
                    return ec;
                }
                c.control.historical_center = d.line_number("historical_center");
                c.control.historical_sigma = d.line_number("historical_sigma");
                c.analysis_name = "Xbar-R 控制图";
                c.chart_type = "xbar_r";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                if (d.first_role_index("subgroup") >= 0) {
                    c.selection.subgroup_column = static_cast<std::size_t>(
                        d.first_role_index("subgroup"));
                }
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                c.control.subgroup_size = d.line_int("subgroup_size").value_or(5);
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::xbar_range,
            QStringLiteral("计量图")},
        {
            QStringLiteral("xbar_s"),
            QStringLiteral("Xbar-S 控制图"),
            QStringLiteral("Xbar-S 控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("xbar_s"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false},
             {QStringLiteral("subgroup"), QStringLiteral("子组列"), false, true},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {{QStringLiteral("subgroup_size"), QStringLiteral("子组大小"), QStringLiteral("5")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("xbar")),
             {QStringLiteral("historical_center"), QStringLiteral("历史均值"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma"), QStringLiteral("历史 Sigma"),
              QStringLiteral("可选")},
             {QStringLiteral("estimation_count"), QStringLiteral("用前 k 个子组估计"),
              QStringLiteral("可选，其余只监控")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                if (auto ec = apply_estimation_count(c, d); !ec.valid) {
                    return ec;
                }
                c.control.historical_center = d.line_number("historical_center");
                c.control.historical_sigma = d.line_number("historical_sigma");
                c.analysis_name = "Xbar-S 控制图";
                c.chart_type = "xbar_s";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_silent();
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                if (d.first_role_index("subgroup") >= 0) {
                    c.selection.subgroup_column = static_cast<std::size_t>(
                        d.first_role_index("subgroup"));
                }
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                c.control.subgroup_size = d.line_int("subgroup_size").value_or(5);
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::xbar_s,
            QStringLiteral("计量图")},
        {
            QStringLiteral("imr_rs"),
            QStringLiteral("I-MR-R/S 控制图"),
            QStringLiteral("I-MR-R/S 控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("imr_rs"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false},
             {QStringLiteral("subgroup"), QStringLiteral("子组列"), false, true},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {{QStringLiteral("subgroup_size"), QStringLiteral("子组大小"), QStringLiteral("5")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("individuals"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "I-MR-R/S 控制图";
                c.chart_type = "imr_rs";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                if (d.first_role_index("subgroup") >= 0) {
                    c.selection.subgroup_column = static_cast<std::size_t>(
                        d.first_role_index("subgroup"));
                }
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                c.control.subgroup_size = d.line_int("subgroup_size").value_or(5);
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::imr_rs,
            QStringLiteral("计量图")},
        {
            QStringLiteral("p_chart"),
            QStringLiteral("P 图"),
            QStringLiteral("P 图"),
            QStringLiteral("控制图"),
            QStringLiteral("p_chart"),
            true, true,
            {{QStringLiteral("defectives"), QStringLiteral("不合格品数"), false, false},
             {QStringLiteral("inspected"), QStringLiteral("检验数（列）"), false, true},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {{QStringLiteral("inspected_constant"), QStringLiteral("检验数（常数）"), QString()},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("attribute")),
             {QStringLiteral("estimation_count"), QStringLiteral("用前 k 个子组估计"),
              QStringLiteral("可选，其余只监控")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                if (auto ec = apply_estimation_count(c, d); !ec.valid) {
                    return ec;
                }
                c.analysis_name = "P 图";
                c.chart_type = "p_chart";
                const int defectives = d.first_role_index("defectives");
                if (defectives < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择不合格品数列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defectives));
                c.selection.defect_count_column = static_cast<std::size_t>(defectives);
                if (d.first_role_index("inspected") >= 0) {
                    c.selection.inspected_count_column = static_cast<std::size_t>(
                        d.first_role_index("inspected"));
                }
                if (d.line_int("inspected_constant").has_value()) {
                    c.inspected_constant = static_cast<std::size_t>(
                        *d.line_int("inspected_constant"));
                }
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::p_chart,
            QStringLiteral("计数图")},
        {
            QStringLiteral("np_chart"),
            QStringLiteral("NP 图"),
            QStringLiteral("NP 图"),
            QStringLiteral("控制图"),
            QStringLiteral("np_chart"),
            false, true,
            {{QStringLiteral("defectives"), QStringLiteral("不合格品数"), false, false},
             {QStringLiteral("inspected"), QStringLiteral("检验数列"), false, true},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {{QStringLiteral("inspected_constant"), QStringLiteral("检验数常数"),
              QStringLiteral("例如 100")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("attribute"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.chart_type = "np_chart";
                const int defect_column = d.first_role_index("defectives");
                if (defect_column < 0) {
                    return apply_silent();
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defect_column));
                c.selection.defect_count_column = static_cast<std::size_t>(defect_column);
                if (d.first_role_index("inspected") >= 0) {
                    c.selection.inspected_count_column = static_cast<std::size_t>(
                        d.first_role_index("inspected"));
                }
                if (d.line_int("inspected_constant").has_value()) {
                    c.inspected_constant = static_cast<std::size_t>(
                        *d.line_int("inspected_constant"));
                }
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::np_chart,
            QStringLiteral("计数图")},
        {
            QStringLiteral("c_chart"),
            QStringLiteral("C 图"),
            QStringLiteral("C 图"),
            QStringLiteral("控制图"),
            QStringLiteral("c_chart"),
            false, true,
            {{QStringLiteral("defects"), QStringLiteral("缺陷数"), false, false}},
            {{QStringLiteral("units"), QStringLiteral("每个子组单位数"), QStringLiteral("1")},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), QString()},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("attribute"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.chart_type = "c_chart";
                const int defect_column = d.first_role_index("defects");
                if (defect_column < 0) {
                    return apply_silent();
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defect_column));
                c.selection.defect_count_column = static_cast<std::size_t>(defect_column);
                c.inspected_constant = static_cast<std::size_t>(
                    d.line_int("units").value_or(1));
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::c_chart,
            QStringLiteral("计数图")},
        {
            QStringLiteral("u_chart"),
            QStringLiteral("U 图"),
            QStringLiteral("U 图"),
            QStringLiteral("控制图"),
            QStringLiteral("u_chart"),
            false, true,
            {{QStringLiteral("defects"), QStringLiteral("缺陷数"), false, false},
             {QStringLiteral("units"), QStringLiteral("单位数列"), false, false},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("attribute")),
             {QStringLiteral("estimation_count"), QStringLiteral("用前 k 个子组估计"),
              QStringLiteral("可选，其余只监控")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                if (auto ec = apply_estimation_count(c, d); !ec.valid) {
                    return ec;
                }
                c.chart_type = "u_chart";
                const int defect_column = d.first_role_index("defects");
                const int units_column = d.first_role_index("units");
                if (defect_column < 0 || units_column < 0) {
                    return apply_silent();
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defect_column));
                c.selection.defect_count_column = static_cast<std::size_t>(defect_column);
                c.selection.inspected_count_column = static_cast<std::size_t>(units_column);
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::u_chart,
            QStringLiteral("计数图")},
        {
            QStringLiteral("laney_p_chart"),
            QStringLiteral("Laney P' 图"),
            QStringLiteral("Laney P' 图"),
            QStringLiteral("控制图"),
            QStringLiteral("laney_p_chart"),
            true, true,
            {{QStringLiteral("defectives"), QStringLiteral("不合格品数"), false, false},
             {QStringLiteral("inspected"), QStringLiteral("检验数列"), false, true},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {{QStringLiteral("inspected_constant"), QStringLiteral("检验数常数"),
              QStringLiteral("可选")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("laney")),
             {QStringLiteral("historical_center"), QStringLiteral("历史中心线"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma_z"), QStringLiteral("历史 Sigma Z"),
              QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Laney P' 图";
                c.chart_type = "laney_p_chart";
                const int defect_column = d.first_role_index("defectives");
                if (defect_column < 0) {
                    return apply_silent();
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defect_column));
                c.selection.defect_count_column = static_cast<std::size_t>(defect_column);
                if (d.first_role_index("inspected") >= 0) {
                    c.selection.inspected_count_column = static_cast<std::size_t>(
                        d.first_role_index("inspected"));
                }
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                if (d.line_int("inspected_constant").has_value()) {
                    c.inspected_constant = static_cast<std::size_t>(
                        *d.line_int("inspected_constant"));
                }
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                c.control.historical_center = d.line_number("historical_center");
                c.control.historical_sigma_z = d.line_number("historical_sigma_z");
                return {};
            },
            AnalysisService::laney_p_chart,
            QStringLiteral("计数图")},
        {
            QStringLiteral("laney_u_chart"),
            QStringLiteral("Laney U' 图"),
            QStringLiteral("Laney U' 图"),
            QStringLiteral("控制图"),
            QStringLiteral("laney_u_chart"),
            false, true,
            {{QStringLiteral("defects"), QStringLiteral("缺陷数"), false, false},
             {QStringLiteral("units"), QStringLiteral("单位数列"), false, false},
             {QStringLiteral("stage"), QStringLiteral("阶段列"), false, true}},
            {special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("laney")),
             {QStringLiteral("historical_center"), QStringLiteral("历史中心线"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma_z"), QStringLiteral("历史 Sigma Z"),
              QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Laney U' 图";
                c.chart_type = "laney_u_chart";
                const int defect_column = d.first_role_index("defects");
                const int units_column = d.first_role_index("units");
                if (defect_column < 0 || units_column < 0) {
                    return apply_silent();
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defect_column));
                c.selection.defect_count_column = static_cast<std::size_t>(defect_column);
                c.selection.inspected_count_column = static_cast<std::size_t>(units_column);
                if (d.first_role_index("stage") >= 0) {
                    c.control.stage_column = static_cast<std::size_t>(
                        d.first_role_index("stage"));
                }
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                c.control.historical_center = d.line_number("historical_center");
                c.control.historical_sigma_z = d.line_number("historical_sigma_z");
                return {};
            },
            AnalysisService::laney_u_chart,
            QStringLiteral("计数图")},
        {
            QStringLiteral("ewma"),
            QStringLiteral("EWMA 控制图"),
            QStringLiteral("EWMA 控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("ewma"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("lambda"), QStringLiteral("Lambda"), QStringLiteral("0.2")},
             {QStringLiteral("limit"), QStringLiteral("控制限倍数"), QStringLiteral("3")},
             {QStringLiteral("subgroup_size"), QStringLiteral("子组大小（1 = 单值）"),
              QStringLiteral("1")},
             {QStringLiteral("historical_mean"), QStringLiteral("历史均值（可选）"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma"), QStringLiteral("历史 Sigma（可选）"),
              QStringLiteral("可选")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("ewma"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_silent();
                }
                c.analysis_name = "EWMA 控制图";
                c.chart_type = "ewma";
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.control.subgroup_size = d.line_int("subgroup_size").value_or(1);
                c.control.ewma_lambda = d.line_number("lambda").value_or(0.2);
                c.control.ewma_limit_sigma = d.line_number("limit").value_or(3.0);
                c.control.historical_center = d.line_number("historical_mean");
                c.control.historical_sigma = d.line_number("historical_sigma");
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::ewma,
            QStringLiteral("时间加权")},
        {
            QStringLiteral("hotelling_t2"),
            QStringLiteral("Hotelling T²"),
            QStringLiteral("Hotelling T² 多元控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("imr"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（多列）"), true, false}},
            {catalog_input(QStringLiteral("phase"), QStringLiteral("控制阶段"),
                           QStringLiteral("hotelling_control_phase")),
             {QStringLiteral("alpha"), QStringLiteral("α"), QStringLiteral("0.05")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const auto columns = d.role_indices("variables");
                if (columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请至少选择两个数值变量。"));
                }
                c.analysis_name = "Hotelling T²";
                c.chart_type = "hotelling_t2";
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (auto err = assign_catalog_enum(
                        c.control.sigma_method,
                        QStringLiteral("hotelling_control_phase"),
                        d.line_text("phase"),
                        QStringLiteral("phase"),
                        QStringLiteral("控制阶段"),
                        true)) {
                    return *err;
                }
                const double alpha = d.line_number("alpha").value_or(0.05);
                if (alpha > 0.0 && alpha < 1.0) {
                    c.inference.confidence_level = 1.0 - alpha;
                }
                return {};
            },
            AnalysisService::hotelling_t2,
            QStringLiteral("多元 / 稀有事件")},
        historical_t2_command(),
        {
            QStringLiteral("mewma"),
            QStringLiteral("MEWMA"),
            QStringLiteral("多元 EWMA"),
            QStringLiteral("控制图"),
            QStringLiteral("ewma"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（多列）"), true, false}},
            {{QStringLiteral("lambda"), QStringLiteral("Lambda"), QStringLiteral("0.1")},
             {QStringLiteral("ucl"), QStringLiteral("UCL（可选）"), QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const auto columns = d.role_indices("variables");
                if (columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请至少选择两个数值变量。"));
                }
                c.analysis_name = "MEWMA";
                c.chart_type = "mewma";
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.control.ewma_lambda = d.line_number("lambda").value_or(0.1);
                c.control.historical_sigma = d.line_number("ucl");
                return {};
            },
            AnalysisService::mewma,
            QStringLiteral("多元 / 稀有事件")},
        {
            QStringLiteral("generalized_variance"),
            QStringLiteral("广义方差图"),
            QStringLiteral("广义方差 |S| 多元控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("hotelling_t2"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量（多列）"), true, false}},
            {{QStringLiteral("subgroup_size"), QStringLiteral("子组大小 n"), QStringLiteral("5")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const auto columns = d.role_indices("variables");
                if (columns.size() < 2) {
                    return apply_error(QStringLiteral("变量不足"),
                                       QStringLiteral("请至少选择两个数值变量。"));
                }
                const int n = static_cast<int>(d.line_number("subgroup_size").value_or(5.0));
                if (n <= static_cast<int>(columns.size())) {
                    return apply_error(QStringLiteral("子组过小"),
                                       QStringLiteral("子组大小 n 必须大于变量数 p。"));
                }
                c.analysis_name = "广义方差图";
                c.chart_type = "generalized_variance";
                c.variable_columns.clear();
                for (const int column : columns) {
                    c.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                c.control.subgroup_size = n;
                return {};
            },
            AnalysisService::generalized_variance,
            QStringLiteral("多元 / 稀有事件")},
        {
            QStringLiteral("cusum"),
            QStringLiteral("CUSUM 控制图"),
            QStringLiteral("CUSUM 控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("cusum"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("target"), QStringLiteral("目标值"), QStringLiteral("0")},
             {QStringLiteral("sigma"), QStringLiteral("过程 Sigma"), QStringLiteral("1")},
             {QStringLiteral("k"), QStringLiteral("参考值 k"), QStringLiteral("0.5")},
             {QStringLiteral("h"), QStringLiteral("决策间隔 h"), QStringLiteral("4")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("cusum"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_silent();
                }
                c.analysis_name = "CUSUM 控制图";
                c.chart_type = "cusum";
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.control.cusum_target = d.line_number("target").value_or(0.0);
                c.control.cusum_sigma = d.line_number("sigma").value_or(1.0);
                c.control.cusum_k = d.line_number("k").value_or(0.5);
                c.control.cusum_h = d.line_number("h").value_or(4.0);
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::cusum,
            QStringLiteral("时间加权")},
        {
            QStringLiteral("zone_chart"),
            QStringLiteral("区域图"),
            QStringLiteral("区域图"),
            QStringLiteral("控制图"),
            QStringLiteral("imr"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("mr_length"), QStringLiteral("移动极差长度"), QStringLiteral("2")},
             {QStringLiteral("historical_center"), QStringLiteral("历史均值（可选）"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma"), QStringLiteral("历史 Sigma（可选）"),
              QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_silent();
                }
                c.analysis_name = "区域图";
                c.chart_type = "zone_chart";
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.control.moving_range_length = d.line_int("mr_length").value_or(2);
                c.control.historical_center = d.line_number("historical_center");
                c.control.historical_sigma = d.line_number("historical_sigma");
                return {};
            },
            AnalysisService::zone_chart,
            QStringLiteral("计量图")},
        {
            QStringLiteral("z_mr"),
            QStringLiteral("Z-MR 控制图"),
            QStringLiteral("Z-MR 控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("imr_rs"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("group"), QStringLiteral("分组列（可选）"), false, true}},
            {{QStringLiteral("mr_length"), QStringLiteral("移动极差长度"), QStringLiteral("2")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("z_mr"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_silent();
                }
                c.analysis_name = "Z-MR 控制图";
                c.chart_type = "z_mr";
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.control.moving_range_length = d.line_int("mr_length").value_or(2);
                if (d.first_role_index("group") >= 0) {
                    c.by_column = static_cast<std::size_t>(d.first_role_index("group"));
                }
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::z_mr,
            QStringLiteral("计量图")},
        {
            QStringLiteral("moving_average"),
            QStringLiteral("移动平均控制图"),
            QStringLiteral("移动平均控制图"),
            QStringLiteral("控制图"),
            QStringLiteral("ewma"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("ma_window"), QStringLiteral("窗宽 w"), QStringLiteral("3")},
             {QStringLiteral("mr_length"), QStringLiteral("移动极差长度"), QStringLiteral("2")},
             {QStringLiteral("limit"), QStringLiteral("控制限倍数"), QStringLiteral("3")},
             {QStringLiteral("historical_center"), QStringLiteral("历史均值（可选）"),
              QStringLiteral("可选")},
             {QStringLiteral("historical_sigma"), QStringLiteral("历史 Sigma（可选）"),
              QStringLiteral("可选")},
             special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("moving_average"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_silent();
                }
                c.analysis_name = "移动平均控制图";
                c.chart_type = "moving_average";
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.control.ma_window = d.line_int("ma_window").value_or(3);
                c.control.moving_range_length = d.line_int("mr_length").value_or(2);
                c.control.ewma_limit_sigma = d.line_number("limit").value_or(3.0);
                c.control.historical_center = d.line_number("historical_center");
                c.control.historical_sigma = d.line_number("historical_sigma");
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::moving_average,
            QStringLiteral("时间加权")},
        {
            QStringLiteral("g_chart"),
            QStringLiteral("G 图"),
            QStringLiteral("G 图（稀有事件间隔）"),
            QStringLiteral("控制图"),
            QStringLiteral("ewma"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("间隔列"), false, false}},
            {special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("g"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择数值间隔列。"));
                }
                c.analysis_name = "G 图";
                c.chart_type = "g_chart";
                c.variable_columns = {static_cast<std::size_t>(column)};
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::g_chart,
            QStringLiteral("多元 / 稀有事件")},
        {
            QStringLiteral("t_chart"),
            QStringLiteral("T 图"),
            QStringLiteral("T 图（稀有事件间隔）"),
            QStringLiteral("控制图"),
            QStringLiteral("ewma"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("间隔列"), false, false}},
            {special_cause_policy_input(),
             special_cause_tests_input(QStringLiteral("t"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择数值间隔列。"));
                }
                c.analysis_name = "T 图";
                c.chart_type = "t_chart";
                c.variable_columns = {static_cast<std::size_t>(column)};
                if (auto sc = apply_special_cause_selection(c, d); !sc.valid) {
                    return sc;
                }
                return {};
            },
            AnalysisService::t_chart,
            QStringLiteral("多元 / 稀有事件")},
        // ------------------------------------------------------------ 质量工具
        {
            QStringLiteral("capability"),
            QStringLiteral("正态过程能力"),
            QStringLiteral("正态过程能力分析"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false}},
            {{QStringLiteral("subgroup_size"), QStringLiteral("子组大小"), QStringLiteral("1")},
             {QStringLiteral("lsl"), QStringLiteral("LSL"), QStringLiteral("例如 73.95")},
             {QStringLiteral("usl"), QStringLiteral("USL"), QStringLiteral("例如 74.05")},
             {QStringLiteral("target"), QStringLiteral("Target"), QStringLiteral("可选")},
             catalog_input(QStringLiteral("transform"), QStringLiteral("变换"),
                           QStringLiteral("capability_transform"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "正态过程能力";
                c.chart_type = "capability";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                c.control.subgroup_size = d.line_int("subgroup_size").value_or(1);
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                c.specifications.target = d.line_number("target");
                if (auto err = assign_catalog_enum(
                        c.capability_method,
                        QStringLiteral("capability_transform"),
                        d.line_text("transform"),
                        QStringLiteral("transform"),
                        QStringLiteral("变换"))) {
                    return *err;
                }
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::capability(table, configuration);
            },
            QStringLiteral("过程能力")},
        {
            QStringLiteral("multi_vari"),
            QStringLiteral("Multi-Vari 图"),
            QStringLiteral("Multi-Vari 图"),
            QStringLiteral("质量工具"),
            QStringLiteral("interval"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("factors"), QStringLiteral("因子（2～4 列）"), true, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "Multi-Vari 图";
                c.chart_type = "multi_vari";
                c.graph.graph_kind = "multi_vari";
                const int measurement = d.first_role_index("measurement");
                if (measurement < 0) {
                    return apply_error(QStringLiteral("未选择测量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.selection.measurement_column = static_cast<std::size_t>(measurement);
                c.graph.variable_columns.clear();
                for (const int column : d.role_indices("factors")) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (c.graph.variable_columns.size() < 2
                    || c.graph.variable_columns.size() > 4) {
                    return apply_error(QStringLiteral("因子数量无效"),
                                       QStringLiteral("请选择 2～4 个因子列。"));
                }
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::multi_vari(table, configuration);
            },
            QStringLiteral("质量图 / 规划")},
        {
            QStringLiteral("variability_chart"),
            QStringLiteral("变异性图"),
            QStringLiteral("变异性图"),
            QStringLiteral("质量工具"),
            QStringLiteral("interval"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("factors"), QStringLiteral("因子（1～2 列）"), true, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "变异性图";
                c.chart_type = "variability_chart";
                c.graph.graph_kind = "variability_chart";
                const int measurement = d.first_role_index("measurement");
                if (measurement < 0) {
                    return apply_error(QStringLiteral("未选择测量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.selection.measurement_column = static_cast<std::size_t>(measurement);
                c.graph.variable_columns.clear();
                for (const int column : d.role_indices("factors")) {
                    c.graph.variable_columns.push_back(static_cast<std::size_t>(column));
                }
                if (c.graph.variable_columns.empty()
                    || c.graph.variable_columns.size() > 2) {
                    return apply_error(QStringLiteral("因子数量无效"),
                                       QStringLiteral("请选择 1～2 个因子列。"));
                }
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::variability_chart(table, configuration);
            },
            QStringLiteral("质量图 / 规划")},
        {
            QStringLiteral("acceptance_sampling"),
            QStringLiteral("属性一次抽样"),
            QStringLiteral("属性一次抽样"),
            QStringLiteral("质量工具"),
            QStringLiteral("interval"),
            false, false,
            {},
            {{QStringLiteral("sample_size"), QStringLiteral("样本量 n"),
              QStringLiteral("例如 20；n、c 都留空则按 AQL、RQL 设计")},
             {QStringLiteral("acceptance_number"), QStringLiteral("接收数 c"), QStringLiteral("例如 1")},
             {QStringLiteral("aql"), QStringLiteral("AQL（可选）"), QString()},
             {QStringLiteral("rql"), QStringLiteral("RQL（可选）"), QString()},
             {QStringLiteral("lot_size"), QStringLiteral("批大小 N（可选，信息）"), QString()},
             {QStringLiteral("producer_risk"), QStringLiteral("生产方风险 α（设计方案用）"),
              QStringLiteral("可选，默认 0.05")},
             {QStringLiteral("consumer_risk"), QStringLiteral("使用方风险 β（设计方案用）"),
              QStringLiteral("可选，默认 0.10")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "属性一次抽样";
                c.chart_type = "acceptance_sampling";
                const bool design_plan =
                    QString::fromStdString(d.line_text("sample_size")).trimmed().isEmpty()
                    && QString::fromStdString(d.line_text("acceptance_number")).trimmed().isEmpty();
                if (design_plan) {
                    const std::optional<double> design_aql = d.line_number("aql");
                    const std::optional<double> design_rql = d.line_number("rql");
                    if (!design_aql.has_value() || !design_rql.has_value()) {
                        return apply_error(
                            QStringLiteral("参数无效"),
                            QStringLiteral("请填写样本量 n 和接收数 c；或者把两者都留空，并同时填写 AQL 和 RQL，由程序设计方案。"));
                    }
                    if (!(*design_aql > 0.0) || !(*design_rql < 1.0) || !(*design_aql < *design_rql)) {
                        return apply_error(QStringLiteral("参数无效"),
                                           QStringLiteral("设计抽样方案需要 0 < AQL < RQL < 1。"));
                    }
                    const double alpha = d.line_number("producer_risk").value_or(0.05);
                    const double beta = d.line_number("consumer_risk").value_or(0.10);
                    if (!(alpha > 0.0) || !(beta > 0.0) || !(alpha + beta < 1.0)) {
                        return apply_error(
                            QStringLiteral("参数无效"),
                            QStringLiteral("生产方风险 α 和使用方风险 β 必须大于 0，且 α + β < 1。"));
                    }
                    c.inference.acceptance_alpha = alpha;
                    c.inference.acceptance_beta = beta;
                }
                const int sample_size = d.line_int("sample_size").value_or(0);
                const int acceptance_number = d.line_int("acceptance_number").value_or(0);
                if (!design_plan && sample_size <= 0) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("样本量 n 必须 ≥ 1。"));
                }
                if (!design_plan && (acceptance_number < 0 || acceptance_number > sample_size)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("接收数 c 必须在 0…n 内。"));
                }
                c.inference.acceptance_sample_size = static_cast<std::size_t>(sample_size);
                c.inference.acceptance_number = static_cast<std::size_t>(acceptance_number);
                const std::optional<double> aql = d.line_number("aql");
                if (aql.has_value()) {
                    if (*aql < 0.0 || *aql > 1.0) {
                        return apply_error(QStringLiteral("AQL 无效"),
                                           QStringLiteral("AQL 必须在 [0, 1] 内。"));
                    }
                    c.inference.acceptance_aql = aql;
                }
                const std::optional<double> rql = d.line_number("rql");
                if (rql.has_value()) {
                    if (*rql < 0.0 || *rql > 1.0) {
                        return apply_error(QStringLiteral("RQL 无效"),
                                           QStringLiteral("RQL 必须在 [0, 1] 内。"));
                    }
                    c.inference.acceptance_rql = rql;
                }
                const int lot_size = d.line_int("lot_size").value_or(0);
                if (lot_size > 0) {
                    c.inference.acceptance_lot_size = static_cast<std::size_t>(lot_size);
                }
                return {};
            },
            AnalysisService::acceptance_sampling,
            QStringLiteral("容差 / 抽样")},
        {
            QStringLiteral("control_chart_oc"),
            QStringLiteral("控制图 OC / ARL 曲线"),
            QStringLiteral("控制图 OC / ARL 曲线"),
            QStringLiteral("质量工具"),
            QStringLiteral("interval"),
            false, false,
            {},
            {local_choice_input(
                 QStringLiteral("oc_chart"), QStringLiteral("图类型"), QStringLiteral("xbar"),
                 {{QStringLiteral("xbar"), QStringLiteral("Xbar 图（均值偏移）")},
                  {QStringLiteral("p"), QStringLiteral("P 图（不合格品率）")},
                  {QStringLiteral("c"), QStringLiteral("C 图（缺陷数）")}}),
             {QStringLiteral("subgroup_sizes"), QStringLiteral("子组大小 n（可填多个作比较）"),
              QStringLiteral("例如 1, 5, 10；C 图留空")},
             {QStringLiteral("in_control_value"), QStringLiteral("受控时的 p0 或 c0"),
              QStringLiteral("P 图填不合格品率，C 图填缺陷数均值；Xbar 图留空")},
             {QStringLiteral("sigma_multiplier"), QStringLiteral("控制限的 Sigma 倍数"),
              QStringLiteral("可选，默认 3")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "控制图 OC / ARL 曲线";
                c.chart_type = "control_chart_oc";
                const QString kind =
                    QString::fromStdString(d.line_text("oc_chart")).trimmed().toLower();
                if (kind != QStringLiteral("xbar") && kind != QStringLiteral("p")
                    && kind != QStringLiteral("c")) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("图类型必须是 Xbar 图、P 图或 C 图。"));
                }
                c.inference.oc_chart_kind = kind.toStdString();
                if (kind != QStringLiteral("c")) {
                    static const QRegularExpression separator(QStringLiteral("[\\s,，;；、]+"));
                    const QStringList parts = QString::fromStdString(d.line_text("subgroup_sizes"))
                        .split(separator, Qt::SkipEmptyParts);
                    if (parts.isEmpty()) {
                        return apply_error(QStringLiteral("参数无效"),
                                           QStringLiteral("请填写子组大小，例如 5；要比较多个时用逗号分开。"));
                    }
                    if (parts.size() > 6) {
                        return apply_error(QStringLiteral("参数无效"),
                                           QStringLiteral("一次最多比较 6 个子组大小。"));
                    }
                    for (const QString& part : parts) {
                        bool ok = false;
                        const int size = part.toInt(&ok);
                        if (!ok || size < 1 || size > 100000) {
                            return apply_error(
                                QStringLiteral("参数无效"),
                                QStringLiteral("子组大小“%1”不是 1 到 100000 之间的整数。").arg(part));
                        }
                        c.inference.oc_subgroup_sizes.push_back(static_cast<std::size_t>(size));
                    }
                }
                const std::optional<double> in_control = d.line_number("in_control_value");
                if (kind == QStringLiteral("p")
                    && (!in_control.has_value() || !(*in_control > 0.0) || !(*in_control < 1.0))) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("P 图需要受控时的不合格品率 p0，在 0 和 1 之间。"));
                }
                if (kind == QStringLiteral("c")
                    && (!in_control.has_value() || !(*in_control > 0.0) || *in_control > 1.0e6)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("C 图需要受控时的缺陷数均值 c0，必须大于 0。"));
                }
                if (kind != QStringLiteral("xbar")) {
                    c.inference.oc_in_control_value = in_control;
                }
                const bool multiplier_given =
                    !QString::fromStdString(d.line_text("sigma_multiplier")).trimmed().isEmpty();
                const std::optional<double> multiplier = d.line_number("sigma_multiplier");
                if (multiplier_given && (!multiplier.has_value() || !(*multiplier > 0.0)
                                         || *multiplier > 10.0)) {
                    return apply_error(QStringLiteral("参数无效"),
                                       QStringLiteral("控制限的 Sigma 倍数必须大于 0 且不超过 10。"));
                }
                c.inference.oc_sigma_multiplier = multiplier.value_or(3.0);
                return {};
            },
            AnalysisService::control_chart_oc,
            QStringLiteral("质量图 / 规划")},
        {
            QStringLiteral("tolerance_intervals"),
            QStringLiteral("容差区间"),
            QStringLiteral("容差区间"),
            QStringLiteral("质量工具"),
            QStringLiteral("interval"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false}},
            {catalog_input(QStringLiteral("method"), QStringLiteral("方法"),
                           QStringLiteral("tolerance_method")),
             {QStringLiteral("coverage"), QStringLiteral("覆盖率 (%)"), QStringLiteral("95")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平 (%)"), QStringLiteral("95")},
             catalog_input(QStringLiteral("alternative"), QStringLiteral("区间方向"),
                           QStringLiteral("tolerance_interval_alternative"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const int column = d.first_role_index("measurement");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择测量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                if (auto err = assign_catalog_enum(
                        c.inference.tolerance_method,
                        QStringLiteral("tolerance_method"),
                        d.line_text("method"),
                        QStringLiteral("method"),
                        QStringLiteral("方法"), true)) {
                    return *err;
                }
                // Dual-write for older configs that only read variance_method.
                if (c.inference.tolerance_method == "nonparametric") {
                    c.inference.variance_method = "nonparametric";
                }
                c.analysis_name = c.inference.tolerance_method == "nonparametric"
                    ? "非参数容差区间" : "正态容差区间";
                c.chart_type = "tolerance_intervals";
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.selection.measurement_column = static_cast<std::size_t>(column);
                const double coverage = d.line_number("coverage").value_or(95.0);
                c.inference.coverage_proportion =
                    coverage > 1.0 ? coverage / 100.0 : coverage;
                const double confidence = d.line_number("confidence").value_or(95.0);
                c.inference.confidence_level =
                    confidence > 1.0 ? confidence / 100.0 : confidence;
                if (auto err = assign_catalog_enum(
                        c.inference.alternative,
                        QStringLiteral("tolerance_interval_alternative"),
                        d.line_text("alternative"),
                        QStringLiteral("alternative"),
                        QStringLiteral("区间方向"),
                        true)) {
                    return *err;
                }
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::tolerance_intervals(table, configuration);
            },
            QStringLiteral("容差 / 抽样")},
        {
            QStringLiteral("distribution_identification"),
            QStringLiteral("个体分布识别"),
            QStringLiteral("个体分布识别"),
            QStringLiteral("质量工具"),
            QStringLiteral("normality_test"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "个体分布识别";
                c.chart_type = "distribution_identification";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.selection.measurement_column = static_cast<std::size_t>(column);
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::distribution_identification(table, configuration);
            },
            QStringLiteral("变换 / 分布")},
        {
            QStringLiteral("between_within_capability"),
            QStringLiteral("组间/组内过程能力"),
            QStringLiteral("组间/组内过程能力分析"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("subgroup"), QStringLiteral("子组"), false, false}},
            {{QStringLiteral("lsl"), QStringLiteral("LSL"), QStringLiteral("例如 73.95")},
             {QStringLiteral("usl"), QStringLiteral("USL"), QStringLiteral("例如 74.05")},
             {QStringLiteral("target"), QStringLiteral("Target"), QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "组间/组内过程能力";
                c.chart_type = "between_within_capability";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                const int subgroup = d.first_role_index("subgroup");
                if (subgroup < 0) {
                    return apply_error(QStringLiteral("未选择子组"),
                                       QStringLiteral("组间/组内能力需要子组标识列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                c.selection.subgroup_column = static_cast<std::size_t>(subgroup);
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                c.specifications.target = d.line_number("target");
                c.capability_method = "between_within";
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::between_within_capability(table, configuration);
            },
            QStringLiteral("过程能力")},
        {
            QStringLiteral("batch_capability"),
            QStringLiteral("批次过程能力"),
            QStringLiteral("Batch Capability Analysis"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("batch"), QStringLiteral("批次"), false, false}},
            {{QStringLiteral("lsl"), QStringLiteral("LSL"), QStringLiteral("例如 73.95")},
             {QStringLiteral("usl"), QStringLiteral("USL"), QStringLiteral("例如 74.05")},
             {QStringLiteral("min_batch_size"), QStringLiteral("最小批次 N"), QStringLiteral("2")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int measurement = d.first_role_index("measurement");
                const int batch = d.first_role_index("batch");
                if (measurement < 0 || batch < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量列与批次列。"));
                }
                c.analysis_name = "批次过程能力";
                c.chart_type = "batch_capability";
                c.batch_capability.measurement_column = static_cast<std::size_t>(measurement);
                c.batch_capability.batch_column = static_cast<std::size_t>(batch);
                c.variable_columns = {static_cast<std::size_t>(measurement)};
                c.selection.measurement_column = static_cast<std::size_t>(measurement);
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                c.batch_capability.min_batch_size = static_cast<std::size_t>(
                    std::max(2.0, d.line_number("min_batch_size").value_or(2.0)));
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::batch_capability(table, configuration);
            },
            QStringLiteral("过程能力")},
        {
            QStringLiteral("nonparametric_capability"),
            QStringLiteral("非参数过程能力"),
            QStringLiteral("Nonparametric Capability Analysis"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false}},
            {{QStringLiteral("lsl"), QStringLiteral("LSL"), QStringLiteral("必填")},
             {QStringLiteral("usl"), QStringLiteral("USL"), QStringLiteral("必填")},
             {QStringLiteral("tolerance_k"), QStringLiteral("容差 K"), QStringLiteral("6")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int measurement = d.first_role_index("measurement");
                if (measurement < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量列。"));
                }
                c.analysis_name = "非参数过程能力";
                c.chart_type = "nonparametric_capability";
                c.nonparametric_capability.measurement_column = static_cast<std::size_t>(measurement);
                c.variable_columns = {static_cast<std::size_t>(measurement)};
                c.selection.measurement_column = static_cast<std::size_t>(measurement);
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                if (!c.specifications.lower.has_value() || !c.specifications.upper.has_value()) {
                    return apply_error(QStringLiteral("规格不足"),
                                       QStringLiteral("非参数 Cnp 需要 LSL 与 USL。"));
                }
                c.nonparametric_capability.tolerance_k =
                    d.line_number("tolerance_k").value_or(6.0);
                return {};
            },
            AnalysisService::nonparametric_capability,
            QStringLiteral("过程能力")},
        {
            QStringLiteral("cox_regression"),
            QStringLiteral("Cox 回归"),
            QStringLiteral("Cox Regression"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("时间"), false, false},
             {QStringLiteral("event"), QStringLiteral("事件/删失"), false, false},
             {QStringLiteral("covariates"), QStringLiteral("协变量"), true, false}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")},
             catalog_input(QStringLiteral("ties"), QStringLiteral("Ties 方法"),
                           QStringLiteral("cox_ties_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int time = d.first_role_index("time");
                const int event = d.first_role_index("event");
                const std::vector<int> covariates = d.role_indices("covariates");
                if (time < 0 || event < 0 || covariates.empty()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择时间列、事件列与至少一个协变量。"));
                }
                c.analysis_name = "Cox 回归";
                c.chart_type = "cox_regression";
                c.cox_regression.time_column = static_cast<std::size_t>(time);
                c.cox_regression.event_column = static_cast<std::size_t>(event);
                for (const int column : covariates) {
                    c.cox_regression.covariate_columns.push_back(static_cast<std::size_t>(column));
                }
                c.cox_regression.confidence_level =
                    d.line_number("confidence").value_or(c.inference.confidence_level);
                if (auto err = assign_catalog_enum(
                        c.cox_regression.ties_method,
                        QStringLiteral("cox_ties_method"),
                        d.line_text("ties"),
                        QStringLiteral("ties"),
                        QStringLiteral("Ties 方法"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::cox_regression,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("cox_counting_process"),
            QStringLiteral("Cox 计数过程"),
            QStringLiteral("Cox Counting Process"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("start"), QStringLiteral("Start"), false, false},
             {QStringLiteral("end"), QStringLiteral("End"), false, false},
             {QStringLiteral("event"), QStringLiteral("Event"), false, false},
             {QStringLiteral("case_id"), QStringLiteral("Case ID"), false, false},
             {QStringLiteral("covariates"), QStringLiteral("协变量"), true, false}},
            {{QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")},
             {QStringLiteral("ties"), QStringLiteral("Ties"), QStringLiteral("efron")},
             {QStringLiteral("robust"), QStringLiteral("稳健 VC"), QStringLiteral("yes")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int start = d.first_role_index("start");
                const int end = d.first_role_index("end");
                const int event = d.first_role_index("event");
                const int case_id = d.first_role_index("case_id");
                const std::vector<int> covariates = d.role_indices("covariates");
                if (start < 0 || end < 0 || event < 0 || case_id < 0 || covariates.empty()) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择 Start、End、Event、Case ID 与协变量。"));
                }
                c.analysis_name = "Cox 计数过程";
                c.chart_type = "cox_counting_process";
                c.cox_counting_process.start_column = static_cast<std::size_t>(start);
                c.cox_counting_process.end_column = static_cast<std::size_t>(end);
                c.cox_counting_process.event_column = static_cast<std::size_t>(event);
                c.cox_counting_process.case_id_column = static_cast<std::size_t>(case_id);
                for (const int column : covariates) {
                    c.cox_counting_process.covariate_columns.push_back(static_cast<std::size_t>(column));
                }
                c.cox_counting_process.confidence_level =
                    d.line_number("confidence").value_or(c.inference.confidence_level);
                const std::string ties = normalize(d.line_text("ties"));
                if (!ties.empty()) {
                    c.cox_counting_process.ties_method = ties;
                }
                const std::string robust = normalize(d.line_text("robust"));
                c.cox_counting_process.robust_variance = robust.empty() || robust == "yes" || robust == "1";
                return {};
            },
            AnalysisService::cox_counting_process,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("fine_gray_regression"),
            QStringLiteral("Fine-Gray 竞争风险回归"),
            QStringLiteral("Fine-Gray Regression"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("时间"), false, false},
             {QStringLiteral("event"), QStringLiteral("事件/删失"), false, false},
             {QStringLiteral("failure_mode"), QStringLiteral("失效原因"), false, false},
             {QStringLiteral("group"), QStringLiteral("分组列"), false, true},
             {QStringLiteral("covariate"), QStringLiteral("协变量列"), false, true},
             {QStringLiteral("covariates"), QStringLiteral("多协变量列"), true, true}},
            {{QStringLiteral("target_mode"), QStringLiteral("目标失效原因"), QStringLiteral("")},
             catalog_input(QStringLiteral("covariate_mode"), QStringLiteral("协变量模式"),
                           QStringLiteral("fine_gray_covariate_mode"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int time = d.first_role_index("time");
                const int event = d.first_role_index("event");
                const int failure_mode = d.first_role_index("failure_mode");
                if (time < 0 || event < 0 || failure_mode < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择时间、事件与失效原因列。"));
                }
                c.analysis_name = "Fine-Gray 竞争风险回归";
                c.chart_type = "fine_gray_regression";
                c.fine_gray_regression = {};
                c.fine_gray_regression.time_column = static_cast<std::size_t>(time);
                c.fine_gray_regression.event_column = static_cast<std::size_t>(event);
                c.fine_gray_regression.failure_mode_column =
                    static_cast<std::size_t>(failure_mode);
                c.fine_gray_regression.target_failure_mode =
                    QString::fromStdString(d.line_text("target_mode")).trimmed().toStdString();
                if (auto err = assign_catalog_enum(
                        c.fine_gray_regression.covariate_mode,
                        QStringLiteral("fine_gray_covariate_mode"), d.line_text("covariate_mode"),
                        QStringLiteral("covariate_mode"), QStringLiteral("协变量模式"), true)) {
                    return *err;
                }
                const int group = d.first_role_index("group");
                const int covariate = d.first_role_index("covariate");
                const std::vector<int> covariates = d.role_indices("covariates");
                if (c.fine_gray_regression.covariate_mode == "multi") {
                    if (covariates.size() < 2 || covariates.size() > 5
                        || std::any_of(covariates.begin(), covariates.end(), [](int column) {
                            return column < 0;
                        })) {
                        return apply_error(QStringLiteral("参数无效"),
                                           QStringLiteral("多协变量模式需要 2 至 5 个有效列。"));
                    }
                    for (const int column : covariates) {
                        c.fine_gray_regression.covariate_columns.push_back(
                            static_cast<std::size_t>(column));
                    }
                } else if (c.fine_gray_regression.covariate_mode == "continuous") {
                    if (covariate < 0) {
                        return apply_error(QStringLiteral("参数不足"),
                                           QStringLiteral("连续模式需要协变量列。"));
                    }
                    c.fine_gray_regression.covariate_column =
                        static_cast<std::size_t>(covariate);
                } else {
                    if (group < 0) {
                        return apply_error(QStringLiteral("参数不足"),
                                           QStringLiteral("二分类模式需要分组列。"));
                    }
                    c.fine_gray_regression.group_column = static_cast<std::size_t>(group);
                }
                return {};
            },
            AnalysisService::fine_gray_regression,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("weibayes"),
            QStringLiteral("Weibayes"),
            QStringLiteral("Weibayes"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("时间"), false, false},
             {QStringLiteral("event"), QStringLiteral("事件/删失"), false, false}},
            {{QStringLiteral("shape_prior"), QStringLiteral("形状先验 β"), QStringLiteral("2")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int time = d.first_role_index("time");
                const int event = d.first_role_index("event");
                if (time < 0 || event < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择时间列与事件列。"));
                }
                c.analysis_name = "Weibayes";
                c.chart_type = "weibayes";
                c.weibayes.time_column = static_cast<std::size_t>(time);
                c.weibayes.event_column = static_cast<std::size_t>(event);
                c.weibayes.shape_prior =
                    d.line_number("shape_prior").value_or(2.0);
                return {};
            },
            AnalysisService::weibayes,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("nhpp_repairable"),
            QStringLiteral("可修复系统 NHPP"),
            QStringLiteral("NHPP Crow-AMSAA"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, true,
            {{QStringLiteral("time"), QStringLiteral("累积失效时间"), false, false}},
            {{QStringLiteral("truncation"), QStringLiteral("截尾 T（可空=max ti）"), QStringLiteral("")},
             catalog_input(QStringLiteral("duane"), QStringLiteral("Duane 图"),
                           QStringLiteral("true_false_flag"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                const int time = d.first_role_index("time");
                if (time < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择累积失效时间列。"));
                }
                c.analysis_name = "可修复系统 NHPP";
                c.chart_type = "nhpp_repairable";
                c.nhpp_repairable.time_column = static_cast<std::size_t>(time);
                const auto truncation = d.line_number("truncation");
                if (truncation.has_value() && *truncation > 0.0) {
                    c.nhpp_repairable.truncation_time = *truncation;
                }
                std::string duane_flag;
                if (auto err = assign_catalog_enum(
                        duane_flag,
                        QStringLiteral("true_false_flag"),
                        d.line_text("duane"),
                        QStringLiteral("duane"),
                        QStringLiteral("Duane 图"),
                        true)) {
                    return *err;
                }
                c.nhpp_repairable.include_duane_plot = duane_flag == "true";
                return {};
            },
            AnalysisService::nhpp_repairable,
            QStringLiteral("可靠性")},
        {
            QStringLiteral("reliability_test_plan"),
            QStringLiteral("可靠性试验计划"),
            QStringLiteral("Reliability Demonstration Test Plan"),
            QStringLiteral("统计"),
            QStringLiteral("report"),
            false, false,
            {},
            {{QStringLiteral("beta"), QStringLiteral("形状 β"), QStringLiteral("1")},
             {QStringLiteral("R"), QStringLiteral("目标可靠度 R"), QStringLiteral("0.9")},
             {QStringLiteral("CL"), QStringLiteral("置信水平 CL"), QStringLiteral("0.9")},
             {QStringLiteral("T0"), QStringLiteral("试验时长 T0"), QStringLiteral("1")},
             {QStringLiteral("tm"), QStringLiteral("任务时长 tm"), QStringLiteral("1")},
             {QStringLiteral("r"), QStringLiteral("允许失效数"), QStringLiteral("0")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "可靠性试验计划";
                c.chart_type = "reliability_test_plan";
                c.reliability_test_plan.shape_beta =
                    d.line_number("beta").value_or(1.0);
                c.reliability_test_plan.target_reliability =
                    d.line_number("R").value_or(0.9);
                c.reliability_test_plan.confidence_level =
                    d.line_number("CL").value_or(0.9);
                c.reliability_test_plan.test_time =
                    d.line_number("T0").value_or(1.0);
                c.reliability_test_plan.mission_time =
                    d.line_number("tm").value_or(1.0);
                c.reliability_test_plan.allowed_failures = static_cast<std::size_t>(
                    std::max(0, d.line_int("r").value_or(0)));
                return {};
            },
            AnalysisService::reliability_test_plan,
            QStringLiteral("功效与样本量")},
        {
            QStringLiteral("binomial_capability"),
            QStringLiteral("二项过程能力"),
            QStringLiteral("二项过程能力分析"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability"),
            false, true,
            {{QStringLiteral("defectives"), QStringLiteral("不合格品数"), false, false},
             {QStringLiteral("inspected"), QStringLiteral("检验数（列）"), false, true}},
            {{QStringLiteral("inspected_constant"), QStringLiteral("检验数（常数）"), QString()},
             {QStringLiteral("target"), QStringLiteral("目标不合格品率"),
              QStringLiteral("0–1 或百分数")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "二项过程能力";
                c.chart_type = "binomial_capability";
                c.capability_method = "binomial";
                const int defectives = d.first_role_index("defectives");
                if (defectives < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择不合格品数列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defectives));
                c.selection.defect_count_column = static_cast<std::size_t>(defectives);
                if (d.first_role_index("inspected") >= 0) {
                    c.selection.inspected_count_column = static_cast<std::size_t>(
                        d.first_role_index("inspected"));
                }
                if (d.line_int("inspected_constant").has_value()) {
                    c.inspected_constant = static_cast<std::size_t>(
                        *d.line_int("inspected_constant"));
                }
                if (!c.selection.inspected_count_column.has_value()
                    && !c.inspected_constant.has_value()) {
                    return apply_error(QStringLiteral("未指定检验数"),
                                       QStringLiteral("请选择检验数列或输入检验数常数。"));
                }
                c.specifications.target = d.line_number("target");
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::binomial_capability(table, configuration);
            },
            QStringLiteral("过程能力")},
        {
            QStringLiteral("poisson_capability"),
            QStringLiteral("泊松过程能力"),
            QStringLiteral("泊松过程能力分析"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability"),
            false, true,
            {{QStringLiteral("defects"), QStringLiteral("缺陷数"), false, false},
             {QStringLiteral("units"), QStringLiteral("单位数（列）"), false, true}},
            {{QStringLiteral("inspected_constant"), QStringLiteral("单位数（常数）"), QString()},
             {QStringLiteral("target"), QStringLiteral("目标 DPU"), QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d)
                -> AnalysisApplyResult {
                c.analysis_name = "泊松过程能力";
                c.chart_type = "poisson_capability";
                c.capability_method = "poisson";
                const int defects = d.first_role_index("defects");
                if (defects < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择缺陷数列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(defects));
                c.selection.defect_count_column = static_cast<std::size_t>(defects);
                if (d.first_role_index("units") >= 0) {
                    c.selection.inspected_count_column = static_cast<std::size_t>(
                        d.first_role_index("units"));
                }
                if (d.line_int("inspected_constant").has_value()) {
                    c.inspected_constant = static_cast<std::size_t>(
                        *d.line_int("inspected_constant"));
                }
                if (!c.selection.inspected_count_column.has_value()
                    && !c.inspected_constant.has_value()) {
                    return apply_error(QStringLiteral("未指定单位数"),
                                       QStringLiteral("请选择单位数列或输入单位数常数。"));
                }
                c.specifications.target = d.line_number("target");
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::poisson_capability(table, configuration);
            },
            QStringLiteral("过程能力")},
        {
            QStringLiteral("nonnormal_capability"),
            QStringLiteral("非正态过程能力"),
            QStringLiteral("非正态过程能力分析"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false}},
            {{QStringLiteral("lsl"), QStringLiteral("LSL"), QStringLiteral("例如 73.95")},
             {QStringLiteral("usl"), QStringLiteral("USL"), QStringLiteral("例如 74.05")},
             {QStringLiteral("target"), QStringLiteral("Target"), QStringLiteral("可选")},
             catalog_input(QStringLiteral("distribution"), QStringLiteral("分布"),
                           QStringLiteral("nonnormal_capability_distribution"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "非正态过程能力";
                c.chart_type = "capability";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                c.specifications.target = d.line_number("target");
                c.capability_method = "non_normal";
                if (auto err = assign_catalog_enum(
                        c.nonnormal_distribution,
                        QStringLiteral("nonnormal_capability_distribution"),
                        d.line_text("distribution"),
                        QStringLiteral("distribution"),
                        QStringLiteral("分布"))) {
                    return *err;
                }
                return {};
            },
            [](const DataTable& table, const AnalysisConfiguration& configuration) {
                return AnalysisService::capability(table, configuration);
            },
            QStringLiteral("过程能力")},
        {
            QStringLiteral("capability_sixpack"),
            QStringLiteral("过程能力 Sixpack"),
            QStringLiteral("过程能力 Sixpack"),
            QStringLiteral("质量工具"),
            QStringLiteral("capability_sixpack"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("变量"), false, false}},
            {{QStringLiteral("subgroup_size"), QStringLiteral("子组大小"), QStringLiteral("1")},
             {QStringLiteral("lsl"), QStringLiteral("LSL"), QStringLiteral("例如 73.95")},
             {QStringLiteral("usl"), QStringLiteral("USL"), QStringLiteral("例如 74.05")},
             {QStringLiteral("target"), QStringLiteral("Target"), QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "过程能力 Sixpack";
                c.chart_type = "capability_sixpack";
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("未选择变量"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.variable_columns.push_back(static_cast<std::size_t>(column));
                c.selection.measurement_column = static_cast<std::size_t>(column);
                c.control.subgroup_size = d.line_int("subgroup_size").value_or(1);
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                c.specifications.target = d.line_number("target");
                return {};
            },
            AnalysisService::capability_sixpack,
            QStringLiteral("过程能力")},
        {
            QStringLiteral("box_cox"),
            QStringLiteral("Box-Cox 变换"),
            QStringLiteral("Box-Cox 变换"),
            QStringLiteral("质量工具"),
            QStringLiteral("box_cox"),
            false, true,
            {{QStringLiteral("variables"), QStringLiteral("正值变量"), false, false}},
            {{QStringLiteral("lambda"), QStringLiteral("Lambda（可选）"),
              QStringLiteral("留空自动搜索 -5 到 5")},
             {QStringLiteral("lsl"), QStringLiteral("LSL（可选）"), QStringLiteral("规格下限")},
             {QStringLiteral("usl"), QStringLiteral("USL（可选）"), QStringLiteral("规格上限")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int column = d.first_role_index("variables");
                if (column < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择一个正值变量。"));
                }
                c.analysis_name = "Box-Cox 变换";
                c.chart_type = "box_cox";
                c.variable_columns = {static_cast<std::size_t>(column)};
                c.inference.hypothesis_mean = d.line_number("lambda");
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                return {};
            },
            AnalysisService::box_cox,
            QStringLiteral("变换 / 分布")},
        {
            QStringLiteral("gage_rr"),
            QStringLiteral("Crossed Gage R&R"),
            QStringLiteral("Crossed Gage R&R"),
            QStringLiteral("质量工具"),
            QStringLiteral("gage_rr"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("part"), QStringLiteral("零件"), false, false},
             {QStringLiteral("operator"), QStringLiteral("操作员"), false, false}},
            {{QStringLiteral("lsl"), QStringLiteral("LSL（可选）"), QStringLiteral("规格下限")},
             {QStringLiteral("usl"), QStringLiteral("USL（可选）"), QStringLiteral("规格上限")},
             gage_interaction_input()},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int measurement = d.first_role_index("measurement");
                const int part = d.first_role_index("part");
                const int oper = d.first_role_index("operator");
                if (measurement < 0 || part < 0 || oper < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量值、零件和操作员列。"));
                }
                c.analysis_name = "Crossed Gage R&R";
                const auto policy = normalize(d.line_text("gage_interaction"));
                if (!policy.empty() && policy != "auto" && policy != "keep") {
                    return apply_error(QStringLiteral("交互项处理无效"),
                                       QStringLiteral("请选择自动合并或始终保留交互项。"),
                                       QStringLiteral("gage_interaction"));
                }
                c.msa.gage_keep_interaction = policy == "keep";
                c.chart_type = "gage_rr";
                c.msa.gage_measurement_column = static_cast<std::size_t>(measurement);
                c.msa.gage_part_column = static_cast<std::size_t>(part);
                c.msa.gage_operator_column = static_cast<std::size_t>(oper);
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                return {};
            },
            AnalysisService::gage_rr,
            QStringLiteral("MSA")},
        {
            QStringLiteral("emp_crossed"),
            QStringLiteral("EMP Crossed"),
            QStringLiteral("EMP Crossed（Wheeler）"),
            QStringLiteral("质量工具"),
            QStringLiteral("gage_rr"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("part"), QStringLiteral("零件"), false, false},
             {QStringLiteral("operator"), QStringLiteral("操作员"), false, false}},
            {},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int measurement = d.first_role_index("measurement");
                const int part = d.first_role_index("part");
                const int oper = d.first_role_index("operator");
                if (measurement < 0 || part < 0 || oper < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量值、零件和操作员列。"));
                }
                c.analysis_name = "EMP Crossed";
                c.chart_type = "emp_crossed";
                c.msa.gage_measurement_column = static_cast<std::size_t>(measurement);
                c.msa.gage_part_column = static_cast<std::size_t>(part);
                c.msa.gage_operator_column = static_cast<std::size_t>(oper);
                return {};
            },
            AnalysisService::emp_crossed,
            QStringLiteral("MSA")},
        {
            QStringLiteral("expanded_gage_rr"),
            QStringLiteral("Expanded Gage R&R"),
            QStringLiteral("Expanded Gage R&R（三因子平衡）"),
            QStringLiteral("质量工具"),
            QStringLiteral("gage_rr"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("part"), QStringLiteral("零件"), false, false},
             {QStringLiteral("operator"), QStringLiteral("操作员"), false, false},
             {QStringLiteral("additional"), QStringLiteral("附加因子"), false, false}},
            {{QStringLiteral("tolerance"), QStringLiteral("公差（可选）"), QString()}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int measurement = d.first_role_index("measurement");
                const int part = d.first_role_index("part");
                const int oper = d.first_role_index("operator");
                const int additional = d.first_role_index("additional");
                if (measurement < 0 || part < 0 || oper < 0 || additional < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量值、零件、操作员与附加因子列。"));
                }
                c.analysis_name = "Expanded Gage R&R";
                c.chart_type = "expanded_gage_rr";
                c.msa.gage_measurement_column = static_cast<std::size_t>(measurement);
                c.msa.gage_part_column = static_cast<std::size_t>(part);
                c.msa.gage_operator_column = static_cast<std::size_t>(oper);
                c.msa.gage_additional_column = static_cast<std::size_t>(additional);
                c.msa.gage_tolerance = d.line_number("tolerance").value_or(0.0);
                return {};
            },
            AnalysisService::expanded_gage_rr,
            QStringLiteral("MSA")},
        {
            QStringLiteral("msa_type1"),
            QStringLiteral("MSA Type 1 / Bias / Stability"),
            QStringLiteral("MSA Type 1 / Bias / Stability"),
            QStringLiteral("质量工具"),
            QStringLiteral("gage_rr"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("reference"), QStringLiteral("参考值列（Linearity）"), false, true}},
            {catalog_input(QStringLiteral("mode"), QStringLiteral("模式"),
                           QStringLiteral("msa_type1_mode")),
             {QStringLiteral("reference_value"), QStringLiteral("参考值（Type 1）"), QString()},
             {QStringLiteral("tolerance"), QStringLiteral("公差宽度（可选）"), QString()},
             {QStringLiteral("lsl"), QStringLiteral("LSL（可选）"), QStringLiteral("规格下限")},
             {QStringLiteral("usl"), QStringLiteral("USL（可选）"), QStringLiteral("规格上限")},
             {QStringLiteral("process_variation"), QStringLiteral("过程变差 6σ（Linearity 可选）"),
              QStringLiteral("来自 Gage R&R Total Study Var 或历史 6σ")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                const int measurement = d.first_role_index("measurement");
                if (measurement < 0) {
                    return apply_error(QStringLiteral("参数不足"),
                                       QStringLiteral("请选择测量值列。"));
                }
                c.analysis_name = "MSA Type 1 / Bias / Stability";
                c.chart_type = "msa_type1";
                c.msa.gage_measurement_column = static_cast<std::size_t>(measurement);
                if (auto err = assign_catalog_enum(
                        c.msa.mode,
                        QStringLiteral("msa_type1_mode"),
                        d.line_text("mode"),
                        QStringLiteral("mode"),
                        QStringLiteral("模式"))) {
                    return *err;
                }
                if (d.first_role_index("reference") >= 0) {
                    c.msa.reference_column = static_cast<std::size_t>(
                        d.first_role_index("reference"));
                }
                c.msa.reference_value = d.line_number("reference_value");
                c.msa.gage_tolerance = d.line_number("tolerance").value_or(0.0);
                c.msa.process_variation = d.line_number("process_variation");
                c.specifications.lower = d.line_number("lsl");
                c.specifications.upper = d.line_number("usl");
                return {};
            },
            AnalysisService::msa_type1,
            QStringLiteral("MSA")},
        {
            QStringLiteral("nested_gage_rr"),
            QStringLiteral("Nested Gage R&R"),
            QStringLiteral("Nested Gage R&R"),
            QStringLiteral("质量工具"),
            QStringLiteral("nested_gage_rr"),
            false, true,
            {{QStringLiteral("measurement"), QStringLiteral("测量值"), false, false},
             {QStringLiteral("part"), QStringLiteral("部件"), false, false},
             {QStringLiteral("operator"), QStringLiteral("操作者"), false, false}},
            {{QStringLiteral("tolerance"), QStringLiteral("公差"), QStringLiteral("可选")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "Nested Gage R&R";
                c.chart_type = "nested_gage_rr";
                c.msa.nested_measurement_column = static_cast<std::size_t>(
                    d.first_role_index("measurement"));
                c.msa.nested_part_column = static_cast<std::size_t>(
                    d.first_role_index("part"));
                c.msa.nested_operator_column = static_cast<std::size_t>(
                    d.first_role_index("operator"));
                c.msa.gage_tolerance = d.line_number("tolerance").value_or(0.0);
                return {};
            },
            AnalysisService::nested_gage_rr,
            QStringLiteral("MSA")},
        {
            QStringLiteral("attribute_agreement"),
            QStringLiteral("属性一致性分析"),
            QStringLiteral("属性一致性分析"),
            QStringLiteral("质量工具"),
            QStringLiteral("attribute_agreement"),
            false, true,
            {{QStringLiteral("rating"), QStringLiteral("评级"), false, false},
             {QStringLiteral("part"), QStringLiteral("部件"), false, false},
             {QStringLiteral("appraiser"), QStringLiteral("评估者"), false, false},
             {QStringLiteral("standard"), QStringLiteral("标准（可选）"), false, true}},
            {{QStringLiteral("ordinal"), QStringLiteral("有序评级（true 时计算 Kendall W/τ）"),
              QStringLiteral("false")},
             catalog_input(QStringLiteral("kappa_weight"), QStringLiteral("Kappa 权重"),
                           QStringLiteral("kappa_weight_method"))},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "属性一致性分析";
                c.chart_type = "attribute_agreement";
                c.msa.attribute_rating_column = static_cast<std::size_t>(
                    d.first_role_index("rating"));
                c.msa.attribute_part_column = static_cast<std::size_t>(
                    d.first_role_index("part"));
                c.msa.attribute_appraiser_column = static_cast<std::size_t>(
                    d.first_role_index("appraiser"));
                const int standard = d.first_role_index("standard");
                if (standard >= 0) {
                    c.msa.attribute_standard_column = static_cast<std::size_t>(standard);
                }
                const std::string ordinal = normalize(d.line_text("ordinal"));
                c.msa.ratings_are_ordinal = ordinal == "true" || ordinal == "1"
                    || ordinal == "yes";
                if (auto err = assign_catalog_enum(
                        c.msa.kappa_weight_scheme,
                        QStringLiteral("kappa_weight_method"),
                        d.line_text("kappa_weight"),
                        QStringLiteral("kappa_weight"),
                        QStringLiteral("Kappa 权重"),
                        true)) {
                    return *err;
                }
                return {};
            },
            AnalysisService::attribute_agreement,
            QStringLiteral("MSA")},
        {
            QStringLiteral("doe_factorial"),
            QStringLiteral("2 水平析因设计生成"),
            QStringLiteral("2 水平全因子 / 部分析因设计"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, false,
            {{QStringLiteral("response"), QStringLiteral("响应列（选择后进行响应分析）"),
              false, true},
             {QStringLiteral("factor_columns"), QStringLiteral("已导入因子列（多选）"),
              true, true}},
            {{QStringLiteral("factors"), QStringLiteral("因子名（逗号分隔）"),
              QStringLiteral("A,B,C,D")},
             {QStringLiteral("low"), QStringLiteral("低水平（逗号分隔）"), QStringLiteral("-1,-1,-1,-1")},
             {QStringLiteral("high"), QStringLiteral("高水平（逗号分隔）"), QStringLiteral("1,1,1,1")},
             {QStringLiteral("fraction_p"), QStringLiteral("部分析因 p（0=全因子）"),
              QStringLiteral("0")},
             {QStringLiteral("generators"), QStringLiteral("生成器（可空=默认；如 D=ABC）"),
              QStringLiteral("")},
             {QStringLiteral("centers"), QStringLiteral("中心点数"), QStringLiteral("0")},
             {QStringLiteral("blocks"), QStringLiteral("区组数"), QStringLiteral("1")},
             {QStringLiteral("seed"), QStringLiteral("随机种子"), QStringLiteral("0")},
             {QStringLiteral("x_factor"), QStringLiteral("等值线 X 因子（可空=第1个）"),
              QStringLiteral("")},
             {QStringLiteral("y_factor"), QStringLiteral("等值线 Y 因子（可空=第2个）"),
              QStringLiteral("")},
             {QStringLiteral("hold"), QStringLiteral("非轴因子实际 hold（名=值;…，可空=编码0）"),
              QStringLiteral("")}},
            doe_apply,
            doe_run,
            QStringLiteral("DOE")},
        {
            QStringLiteral("doe_response"),
            QStringLiteral("DOE 响应分析"),
            QStringLiteral("2 水平析因响应分析"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应列"), false, false},
             {QStringLiteral("factor_columns"), QStringLiteral("已导入因子列"), true, false}},
            {{QStringLiteral("low"), QStringLiteral("低水平（按因子列顺序）"), QStringLiteral("两栏留空用 −1 和 +1，示例 180,20")},
             {QStringLiteral("high"), QStringLiteral("高水平（按因子列顺序）"), QStringLiteral("两栏留空用 −1 和 +1，示例 220,40")},
             {QStringLiteral("x_factor"), QStringLiteral("等值线 X 因子（可空=第1个）"),
              QStringLiteral("")},
             {QStringLiteral("y_factor"), QStringLiteral("等值线 Y 因子（可空=第2个）"),
              QStringLiteral("")},
             {QStringLiteral("hold"), QStringLiteral("非轴因子实际 hold（名=值;…，可空=编码0）"),
              QStringLiteral("")}},
            doe_response_apply,
            doe_run,
            QStringLiteral("DOE")},
        {
            QStringLiteral("rsm_response"),
            QStringLiteral("响应曲面分析"),
            QStringLiteral("响应曲面分析（RSM）"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应"), false, false},
             {QStringLiteral("factors"), QStringLiteral("因子（≥2）"), true, false}},
            {{QStringLiteral("design_source_id"), QStringLiteral("设计来源 ID（可选）"), QStringLiteral("")},
             {QStringLiteral("design_kind"), QStringLiteral("设计族 ccd/bbd（可选）"), QStringLiteral("")},
             {QStringLiteral("coding_low"), QStringLiteral("设计低水平（逗号，可选）"), QStringLiteral("")},
             {QStringLiteral("coding_high"), QStringLiteral("设计高水平（逗号，可选）"), QStringLiteral("")},
             {QStringLiteral("coding_center"), QStringLiteral("设计中心（逗号，可选）"), QStringLiteral("")}},
            [](AnalysisConfiguration& c, const datalab::application::AnalysisIntent& d) -> AnalysisApplyResult {
                c.analysis_name = "响应曲面分析";
                c.chart_type = "rsm_response";
                const int response = d.first_role_index("response");
                if (response < 0) {
                    return apply_error(QStringLiteral("未选择响应"),
                                       QStringLiteral("请选择响应列。"));
                }
                c.variable_columns.clear();
                c.variable_columns.push_back(static_cast<std::size_t>(response));
                for (const int index : d.role_indices("factors")) {
                    c.variable_columns.push_back(static_cast<std::size_t>(index));
                }
                if (c.variable_columns.size() < 3) {
                    return apply_error(QStringLiteral("因子不足"),
                                       QStringLiteral("RSM 至少需要两个连续因子。"));
                }
                auto& design = c.response_surface_design;
                design.design_source_id = normalize(d.line_text("design_source_id"));
                const std::string kind = normalize(d.line_text("design_kind"));
                if (kind == "ccd" || kind == "bbd") {
                    design.design_kind = kind;
                }
                const QString lows_text =
                    QString::fromStdString(normalize(d.line_text("coding_low"))).trimmed();
                const QString highs_text =
                    QString::fromStdString(normalize(d.line_text("coding_high"))).trimmed();
                const QString centers_text =
                    QString::fromStdString(normalize(d.line_text("coding_center"))).trimmed();
                design.low_levels.clear();
                design.high_levels.clear();
                design.centers.clear();
                if (!lows_text.isEmpty() && !highs_text.isEmpty()) {
                    const QStringList lows = lows_text.split(QLatin1Char(','), Qt::SkipEmptyParts);
                    const QStringList highs = highs_text.split(QLatin1Char(','), Qt::SkipEmptyParts);
                    const QStringList centers = centers_text.isEmpty()
                        ? QStringList{}
                        : centers_text.split(QLatin1Char(','), Qt::KeepEmptyParts);
                    if (lows.size() != highs.size()) {
                        return apply_error(QStringLiteral("编码边界不匹配"),
                                           QStringLiteral("coding_low 与 coding_high 数量须一致。"));
                    }
                    for (int i = 0; i < lows.size(); ++i) {
                        bool ok_l = false;
                        bool ok_h = false;
                        design.low_levels.push_back(lows[i].trimmed().toDouble(&ok_l));
                        design.high_levels.push_back(highs[i].trimmed().toDouble(&ok_h));
                        if (!ok_l || !ok_h) {
                            return apply_error(QStringLiteral("编码边界无效"),
                                               QStringLiteral("设计低/高水平必须为数值。"));
                        }
                        if (!centers_text.isEmpty()) {
                            if (i < centers.size() && !centers[i].trimmed().isEmpty()) {
                                bool ok_c = false;
                                design.centers.push_back(centers[i].trimmed().toDouble(&ok_c));
                                if (!ok_c) {
                                    return apply_error(QStringLiteral("编码中心无效"),
                                                       QStringLiteral("设计中心必须为数值。"));
                                }
                            } else {
                                design.centers.push_back(
                                    0.5 * (design.low_levels.back() + design.high_levels.back()));
                            }
                        }
                    }
                }
                return {};
            },
            AnalysisService::rsm_response,
            QStringLiteral("DOE")},
        {
            QStringLiteral("response_optimization"),
            QStringLiteral("DOE 响应优化"),
            QStringLiteral("DOE 响应优化"),
            QStringLiteral("统计"),
            QStringLiteral("doe_factorial"),
            false, true,
            {{QStringLiteral("response"), QStringLiteral("响应列（可多选）"), true, false},
             {QStringLiteral("factor_columns"), QStringLiteral("已导入因子列（多选）"),
              true, false}},
            {catalog_input(QStringLiteral("goal"), QStringLiteral("优化目标"),
                           QStringLiteral("doe_optimization_goal")),
             {QStringLiteral("lower"), QStringLiteral("下限（可空，默认观测最小）"), QStringLiteral("")},
             {QStringLiteral("upper"), QStringLiteral("上限（可空，默认观测最大）"), QStringLiteral("")},
             {QStringLiteral("target"), QStringLiteral("目标值（目标优化时使用）"), QStringLiteral("")},
             {QStringLiteral("weight"), QStringLiteral("权重"), QStringLiteral("1")},
             {QStringLiteral("objectives"), QStringLiteral("各响应独立目标"), QStringLiteral("")},
             {QStringLiteral("confidence"), QStringLiteral("置信水平"), QStringLiteral("0.95")},
             {QStringLiteral("low"), QStringLiteral("低水平（逗号分隔，可选）"), QStringLiteral("-1,-1")},
             {QStringLiteral("high"), QStringLiteral("高水平（逗号分隔，可选）"), QStringLiteral("1,1")}},
            response_optimization_apply,
            AnalysisService::response_optimization,
            QStringLiteral("DOE")},
    };
    return commands;
}

const AnalysisCommand* find(const QString& id)
{
    const auto& commands = all();
    for (const auto& command : commands) {
        if (command.id == id) {
            return &command;
        }
    }
    return nullptr;
}

}  // namespace analysis_commands
