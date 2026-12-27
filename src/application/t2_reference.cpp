#include "application/t2_reference.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <cmath>
#include <set>

namespace datalab::application {
namespace {

using namespace domain::statistics;

bool valid_text(const std::string& text, qsizetype limit)
{
    const QString s = QString::fromStdString(text);
    if (s.trimmed().isEmpty() || s.size() > limit || s.toStdString() != text) return false;
    for (const auto ch : s)
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator
            || ch == QChar::ParagraphSeparator) return false;
    return true;
}

QJsonArray numbers(const std::vector<double>& v)
{
    QJsonArray array;
    for (const double x : v) array.append(x);
    return array;
}

QJsonObject payload(const T2Reference& reference)
{
    QJsonArray columns, correlation;
    for (const auto& name : reference.columns) columns.append(QString::fromStdString(name));
    for (const auto& row : reference.model.correlation) correlation.append(numbers(row));
    return {{"format", "DataLab.T2"}, {"version", 1},
            {"label", QString::fromStdString(reference.label)},
            {"columns", columns}, {"count", static_cast<int>(reference.model.count)},
            {"skipped", static_cast<int>(reference.skipped)},
            {"means", numbers(reference.model.means)},
            {"meanCorrections", numbers(reference.model.mean_corrections)},
            {"sampleSD", numbers(reference.model.scales)}, {"correlation", correlation}};
}

QString checksum(const QJsonObject& data)
{
    const auto raw = QJsonDocument(data).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
}

bool read_vector(const QJsonValue& v, std::size_t p, std::vector<double>& out)
{
    const auto array = v.toArray();
    if (array.size() != static_cast<qsizetype>(p)) return false;
    for (const auto& x : array) {
        if (!x.isDouble() || !std::isfinite(x.toDouble())) return false;
        out.push_back(x.toDouble());
    }
    return true;
}

bool read_model(const QJsonObject& obj, T2Reference& reference)
{
    const auto columns = obj.value("columns").toArray();
    const auto p = static_cast<std::size_t>(columns.size());
    const int count = obj.value("count").toInt(-1);
    const int skipped = obj.value("skipped").toInt(-1);
    if (p < 2 || p > max_baseline_variables || count <= 0 || skipped < 0
        || !obj.value("label").isString()) return false;

    auto& model = reference.model;
    model.count = static_cast<std::size_t>(count);
    reference.skipped = static_cast<std::size_t>(skipped);
    reference.label = obj.value("label").toString().toStdString();
    for (const auto& name : columns) reference.columns.push_back(name.toString().toStdString());
    const auto matrix = obj.value("correlation").toArray();
    if (matrix.size() != columns.size()) return false;
    for (const auto& row : matrix) {
        if (!read_vector(row, p, model.correlation.emplace_back())) return false;
    }
    return read_vector(obj.value("means"), p, model.means)
        && read_vector(obj.value("meanCorrections"), p, model.mean_corrections)
        && read_vector(obj.value("sampleSD"), p, model.scales);
}

T2Reference invalid(const std::string& code = "reference_file")
{
    T2Reference result;
    result.error = code;
    return result;
}

}  // namespace

std::string reference_validation_error(const T2Reference& reference)
{
    if (!reference.error.empty()) return reference.error;
    if (!reference.label.empty() && !valid_text(reference.label, 64)) return "reference_label";
    if (reference.skipped > max_baseline_rows
        || reference.model.count > max_baseline_rows - reference.skipped) return "baseline_count";
    if (reference.columns.size() != reference.model.means.size()) return "baseline_dimensions";
    std::set<std::string> seen;
    for (const auto& name : reference.columns) {
        if (!valid_text(name, 128) || !seen.insert(name).second) return "reference_columns";
    }
    return validate_t2_baseline(reference.model);
}

std::string encode_t2_reference(const T2Reference& reference)
{
    if (!reference_validation_error(reference).empty()) return {};
    auto obj = payload(reference);
    obj.insert("sha256", checksum(obj));
    return QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString();
}

T2Reference decode_t2_reference(const std::string& bytes)
{
    if (bytes.empty() || bytes.size() > reference_byte_limit) return invalid();
    const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(bytes));
    auto obj = doc.object();
    if (obj.value("format").toString() != "DataLab.T2"
        || obj.value("version").toInt() != 1) return invalid();

    const auto supplied = obj.take("sha256").toString();
    T2Reference reference;
    if (!read_model(obj, reference)) return invalid();
    const auto error = reference_validation_error(reference);
    if (!error.empty()) return invalid(error);
    // Re-encode the validated fields: reject extra keys and altered numbers.
    const auto canonical = payload(reference);
    if (obj != canonical || checksum(canonical) != supplied) return invalid("reference_checksum");
    reference.id = supplied.left(16).toStdString();
    return reference;
}

}  // namespace datalab::application
