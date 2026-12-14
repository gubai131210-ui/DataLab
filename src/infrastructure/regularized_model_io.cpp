#include "infrastructure/regularized_model_io.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <limits>
#include <utility>

namespace datalab::infrastructure {
namespace {

const QString kFormat = QStringLiteral("DataLab.RegularizedRegression");
constexpr double kInvalid = std::numeric_limits<double>::quiet_NaN();

QJsonObject center_json(const domain::RegressionCenter& center)
{
    return {{QStringLiteral("mean"), center.mean}, {QStringLiteral("correction"), center.correction}};
}

domain::RegressionCenter read_center(const QJsonObject& object)
{
    return {object.value(QStringLiteral("mean")).toDouble(kInvalid),
            object.value(QStringLiteral("correction")).toDouble(kInvalid)};
}

}  // namespace

QJsonObject regularized_model_json(const domain::FittedRegularizedModel& model)
{
    if (!model.valid()) {
        return {};
    }
    QJsonArray features;
    for (const auto& feature : model.features) {
        QJsonObject item = center_json(feature.center);
        item.insert(QStringLiteral("name"), QString::fromStdString(feature.name));
        item.insert(QStringLiteral("slope"), feature.slope);
        features.append(item);
    }
    return {{QStringLiteral("format"), kFormat},
            {QStringLiteral("version"), 1},
            {QStringLiteral("method"), QString::fromStdString(model.method)},
            {QStringLiteral("response"), QString::fromStdString(model.response)},
            {QStringLiteral("training_rows"), static_cast<qint64>(model.training_rows)},
            {QStringLiteral("penalty"), model.penalty},
            {QStringLiteral("l1_ratio"), model.l1_ratio},
            {QStringLiteral("response_center"), center_json(model.response_center)},
            {QStringLiteral("features"), features}};
}

std::optional<domain::FittedRegularizedModel> parse_regularized_model(const QJsonObject& object)
{
    const auto n = object.value(QStringLiteral("training_rows")).toInteger(-1);
    if (object.value(QStringLiteral("format")).toString() != kFormat
        || object.value(QStringLiteral("version")).toInteger(-1) != 1
        || n < 3 || static_cast<quint64>(n) > std::numeric_limits<std::size_t>::max()
        || !object.value(QStringLiteral("response")).isString()) {
        return std::nullopt;
    }
    domain::FittedRegularizedModel model;
    model.training_rows = static_cast<std::size_t>(n);
    model.method = object.value(QStringLiteral("method")).toString().toStdString();
    model.response = object.value(QStringLiteral("response")).toString().toStdString();
    model.penalty = object.value(QStringLiteral("penalty")).toDouble(kInvalid);
    model.l1_ratio = object.value(QStringLiteral("l1_ratio")).toDouble(kInvalid);
    model.response_center = read_center(object.value(QStringLiteral("response_center")).toObject());
    const auto features = object.value(QStringLiteral("features")).toArray();
    model.features.reserve(static_cast<std::size_t>(features.size()));
    for (const auto& value : features) {
        const auto item = value.toObject();
        const auto name = item.value(QStringLiteral("name"));
        if (!name.isString()) {
            return std::nullopt;
        }
        model.features.push_back({name.toString().toStdString(), read_center(item),
                                  item.value(QStringLiteral("slope")).toDouble(kInvalid)});
    }
    if (!model.valid()) {
        return std::nullopt;
    }
    return model;
}

bool save_regularized_model(const QString& path, const domain::FittedRegularizedModel& model,
                            QString& error)
{
    error.clear();
    const auto object = regularized_model_json(model);
    if (object.isEmpty()) {
        error = QStringLiteral("模型参数无效，请重新运行正则化回归。");
        return false;
    }
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

std::optional<domain::FittedRegularizedModel> load_regularized_model(const QString& path,
                                                                    QString& error)
{
    error.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return std::nullopt;
    }
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parse);
    if (file.error() != QFileDevice::NoError) {
        error = file.errorString();
        return std::nullopt;
    }
    if (parse.error != QJsonParseError::NoError) {
        error = QStringLiteral("模型文件无法解析，偏移 %1。%2").arg(parse.offset).arg(parse.errorString());
        return std::nullopt;
    }
    auto model = parse_regularized_model(document.object());
    if (!model) {
        error = QStringLiteral("请选择 DataLab 导出的正则化回归模型，检查版本和参数是否完整。");
    }
    return model;
}

bool save_prediction_csv(const QString& path, const std::vector<domain::PredictionRow>& rows,
                         QString& error)
{
    error.clear();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    // No free-form worksheet fields in the CSV. Preserve both position and label.
    QByteArray block("\xEF\xBB\xBF工作表位置,行号,预测值,状态\r\n");
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        block += QByteArray::number(static_cast<qulonglong>(i + 1)) + ',';
        block += QByteArray::number(static_cast<qulonglong>(row.label)) + ',';
        if (row.status == domain::PredictionStatus::predicted) {
            block += QByteArray::number(row.prediction, 'g', 17);
        }
        block += ',';
        block += domain::prediction_status_text(row.status);
        block += "\r\n";
        if (block.size() >= 65536) {
            if (file.write(block) != block.size()) {
                error = file.errorString();
                return false;
            }
            block.clear();
        }
    }
    if ((!block.isEmpty() && file.write(block) != block.size()) || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

}  // namespace datalab::infrastructure
