#include "reference_check.h"

#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>

#include "domain/column_extract.h"
#include "domain/statistics/classification_cv.h"
#include "domain/statistics/control_charts.h"
#include "domain/statistics/gage_rr.h"
#include "domain/statistics/hypothesis_tests.h"
#include "domain/statistics/process_capability.h"
#include "domain/statistics/regression.h"
#include "infrastructure/data_import_service.h"

namespace datalab::acceptance {
namespace {

namespace stats = domain::statistics;
using Table = domain::DataTable;

void require(bool ok, const char* message)
{
    if (!ok) {
        throw std::runtime_error(message);
    }
}

double number(const QJsonValue& value)
{
    require(value.isDouble() && std::isfinite(value.toDouble()), "对照参数或数值不可用。");
    return value.toDouble();
}

double available(const std::optional<double>& value)
{
    require(value && std::isfinite(*value), "当前样本无法估计要求的全部指标。");
    return *value;
}

QString fingerprint(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(file.open(QIODevice::ReadOnly), "无法读取对照样本。");
    // LF cannot occur inside a UTF-8 code point. Validate each physical
    // line before either importer can replace invalid bytes in batch IDs.
    while (!file.atEnd()) {
        const QByteArray bytes = file.readLine();
        require(!bytes.isEmpty() && file.error() == QFileDevice::NoError,
                "无法完整读取对照样本。");
        require(bytes.isValidUtf8() && !bytes.contains('\0') && !bytes.contains("\xef\xbf\xbd"),
                "对照样本必须是无替换字符的 UTF-8 文本。");
        hash.addData(bytes);
    }
    require(file.error() == QFileDevice::NoError, "读取对照样本失败。");
    return QString::fromLatin1(hash.result().toHex());
}

void check_columns(const Table& table, const std::vector<std::string>& names)
{
    require(table.columns == names, "对照样本列名或顺序不匹配。");
    for (const auto& row : table.rows) {
        for (const auto& cell : row) {
            require(!domain::is_missing_cell(cell), "对照样本含缺失值，请先统一有效样本。");
        }
    }
}

std::vector<double> numeric(const Table& table, std::size_t column)
{
    auto parsed = domain::extract_numeric_column(table, column, {});
    require(parsed.column_valid && parsed.values.size() == table.rows.size(),
            "对照列含无效数值。");
    return std::move(parsed.values);
}

QJsonObject classifier_metrics(const Table& table, const QString& method, const QJsonObject& params)
{
    check_columns(table, {"value", "actual", "batch"});
    const auto feature = numeric(table, 0);
    domain::DiscriminantConfiguration options;
    options.method = method.toStdString();
    const int folds = params["folds"].toInt();
    const bool knn = method == "knn";
    const int neighbors = params["neighbors"].toInt();
    require(folds >= 2 && folds <= 20 && params.size() == (knn ? 2 : 1)
                && (!knn || neighbors > 0), "请指定有效的折数和 KNN 邻居数。");
    options.folds = static_cast<std::size_t>(folds);
    if (knn) {
        options.neighbors = static_cast<std::size_t>(neighbors);
    }
    std::vector<std::vector<double>> x;
    std::vector<std::size_t> actual, batches;
    std::map<std::string, std::size_t> ids;
    for (std::size_t i = 0; i < feature.size(); ++i) {
        const auto& row = table.rows[i];
        require(row[1] == "0" || row[1] == "1", "分类对照需要 0 和 1 两个类别。");
        actual.push_back(row[1] == "1" ? 1 : 0);
        batches.push_back(ids.emplace(row[2], ids.size()).first->second);
        x.push_back({feature[i]});
    }
    const auto fit = stats::validate_classifiers(x, actual, batches, options);
    require(fit.models.size() == 1 && fit.fold.size() == x.size(), "无法完成按批次分折的分类验证。");
    const auto& model = fit.models.front();
    require(model.predictions.size() == x.size(), "分类预测数与行数不一致。");
    std::map<std::size_t, std::size_t> batch_fold;
    QCryptographicHash assignments(QCryptographicHash::Sha256);
    double counts[2][2]{};
    for (std::size_t i = 0; i < x.size(); ++i) {
        require(fit.fold[i] < options.folds && model.predictions[i] < 2
                    && batch_fold.emplace(batches[i], fit.fold[i]).first->second == fit.fold[i],
                "分折、预测类别或批次隔离检查失败。");
        assignments.addData(QByteArray::number(static_cast<qulonglong>(fit.fold[i])) + '\n');
        ++counts[actual[i]][model.predictions[i]];
    }
    return {{"accuracy", model.score.accuracy}, {"macro_f1", model.score.macro_f1},
            {"tn", counts[0][0]}, {"fp", counts[0][1]}, {"fn", counts[1][0]},
            {"tp", counts[1][1]}, {"fold_sha256", QString::fromLatin1(assignments.result().toHex())}};
}

QJsonObject metrics(const Table& table, const QString& method, const QJsonObject& params)
{
    if (method == "knn" || method == "gaussian_nb") {
        return classifier_metrics(table, method, params);
    }
    require(params.size() == (method == "capability" ? 2 : 0), "存在缺失或多余的方法参数。");
    const auto y = numeric(table, 0);
    if (method == "imr" || method == "capability") {
        check_columns(table, {"value"});
        const auto fit = stats::ControlCharts::individuals_moving_range_dual(y);
        const auto& chart = fit.primary;
        require(fit.sigma > 0 && !chart.center_line.empty() && !chart.lower_control_limit.empty()
                    && !chart.upper_control_limit.empty(), "无法估计 I-MR 控制限。");
        if (method == "imr") {
            return {{"mean", chart.center_line.front()}, {"mrbar", fit.average_moving_range},
                    {"lcl", chart.lower_control_limit.front()}, {"ucl", chart.upper_control_limit.front()}};
        }
        domain::SpecificationLimits spec;
        spec.lower = number(params["lsl"]);
        spec.upper = number(params["usl"]);
        require(*spec.lower < *spec.upper, "规格限顺序无效。");
        const auto cap = stats::ProcessCapability::calculate(y, fit.sigma, spec);
        return {{"cp", available(cap.cp)}, {"cpk", available(cap.cpk)},
                {"pp", available(cap.pp)}, {"ppk", available(cap.ppk)}};
    }
    if (method == "anova") {
        check_columns(table, {"value", "group"});
        std::map<std::string, std::size_t> groups;
        std::vector<std::vector<double>> samples;
        for (std::size_t i = 0; i < y.size(); ++i) {
            const auto entry = groups.emplace(table.rows[i][1], groups.size());
            if (entry.second) {
                samples.emplace_back();
            }
            samples[entry.first->second].push_back(y[i]);
        }
        const auto fit = stats::one_way_anova(samples);
        return {{"df_between", static_cast<qint64>(fit.between_degrees_of_freedom)},
                {"df_error", static_cast<qint64>(fit.error_degrees_of_freedom)},
                {"f", fit.f_statistic}, {"p", available(fit.p_value)}, {"sse", fit.error_sum_of_squares}};
    }
    if (method == "regression") {
        check_columns(table, {"value", "predictor"});
        std::vector<std::vector<double>> x;
        for (double v : numeric(table, 1)) {
            x.push_back({v});
        }
        const auto fit = stats::fit_linear_regression(y, x);
        require(fit.coefficients.size() == 2 && fit.observation_count == y.size()
                    && fit.total_sum_of_squares > 0 && y.size() > 2, "线性回归不可估计。");
        return {{"intercept", fit.coefficients[0].coefficient}, {"slope", fit.coefficients[1].coefficient},
                {"r_squared", fit.r_squared}, {"sse", fit.error_sum_of_squares}};
    }
    require(method == "grr_auto" || method == "grr_full", "未知的批次对照方法。");
    check_columns(table, {"value", "part", "operator"});
    const auto fit = stats::crossed_gage_rr(y, domain::extract_text_column(table, 1),
        domain::extract_text_column(table, 2), 0.0, method == "grr_full" ? 1.0 : 0.25);
    require(fit.design_balanced && fit.ndc_available, "GR&R 需要平衡设计且 ndc 可估计。");
    for (const auto& component : fit.variance_components) {
        if (component.source == "Total Gage R&R") {
            return {{"interaction_p", available(fit.interaction_p_value)},
                    {"retained", fit.interaction_retained ? 1 : 0}, {"ndc", fit.ndc},
                    {"study_pct", component.percent_study_variation},
                    {"contribution_pct", component.percent_contribution}};
        }
    }
    throw std::runtime_error("无法计算完整的 GR&R 方差分量。");
}

QJsonObject compare(const QJsonObject& actual, const QJsonObject& expected)
{
    require(!actual.isEmpty() && actual.keys() == expected.keys(), "对照指标缺失或存在多余项。");
    const QStringList discrete{"tn", "fp", "fn", "tp", "df_between", "df_error", "ndc", "retained"};
    bool passed = true;
    QJsonObject details;
    for (auto it = actual.begin(); it != actual.end(); ++it) {
        const auto reference = expected.value(it.key());
        const auto measured = it.value();
        QJsonObject item{{"actual", measured}, {"expected", reference}};
        bool match = false;
        if (it.key() == "fold_sha256") {
            require(reference.isString() && reference.toString().size() == 64,
                    "分类对照需要分折指纹。");
            match = measured.toString() == reference.toString().toLower();
        } else {
            const double delta = std::abs(number(measured) - number(reference));
            const double allowed = discrete.contains(it.key())
                ? 0.0 : 1e-10 + 1e-8 * std::abs(number(reference));
            require(std::isfinite(delta), "指标偏差超出可表示的范围。");
            item.insert("absolute_error", delta);
            item.insert("allowed_error", allowed);
            match = delta <= allowed;
            if (it.key() == "p") {
                // Numeric tolerance must never conceal a different ANOVA decision.
                const bool same = (number(measured) <= 0.05) == (number(reference) <= 0.05);
                item.insert("same_decision", same);
                match = match && same;
            }
        }
        item.insert("passed", match);
        details.insert(it.key(), item);
        passed = passed && match;
    }
    return {{"passed", passed}, {"metrics", details}};
}

}  // namespace

QJsonObject compare_reference(const QString& csv_path, const QString& reference_path)
{
    QFile file(reference_path);
    require(file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= 1024 * 1024,
            "无法读取对照清单或清单超过 1 MiB。");
    const QByteArray bytes = file.readAll();
    const auto spec = QJsonDocument::fromJson(bytes).object();
    const auto source = spec.value("source").toString();
    require((source == "minitab" || source == "independent" || source == "synthetic")
                && !spec.value("version").toString().trimmed().isEmpty()
                && !spec.value("unit").toString().trimmed().isEmpty()
                && spec.value("parameters").isObject() && spec.value("expected").isObject()
                && spec.size() == 8, "对照清单格式不完整，请检查来源、版本、单位和参数。");
    const auto digest = fingerprint(csv_path);
    require(digest == spec.value("sha256").toString().toLower()
                && csv_path.endsWith(".csv", Qt::CaseInsensitive), "样本文件或 SHA256 不匹配。");
    const auto table = infrastructure::DataImportService::import_file(csv_path);
    require(table && table->import_warnings.empty() && !table->rows.empty()
                && static_cast<qint64>(table->rows.size()) == spec.value("rows").toInteger(-1)
                && fingerprint(csv_path) == digest, "样本导入失败、存在警告、文件变化或行数不匹配。");
    const auto method = spec.value("method").toString();
    const auto values = metrics(*table, method, spec.value("parameters").toObject());
    auto result = compare(values, spec.value("expected").toObject());
    for (const auto key : {"method", "rows", "unit", "source", "version", "parameters"}) {
        result.insert(key, spec.value(key));
    }
    result.insert("sha256", digest);
    result.insert("reference_sha256",
        QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
    return result;
}

}  // namespace datalab::acceptance
