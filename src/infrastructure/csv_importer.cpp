#include "infrastructure/csv_importer.h"

#include "domain/column_extract.h"

#include <QFile>
#include <QFileInfo>
#include <QStringView>

#include <algorithm>

namespace datalab::infrastructure {
namespace {

std::vector<std::string> split_line(QStringView line, QChar delimiter)
{
    std::vector<std::string> fields;
    QString field;
    bool quoted = false;
    for (int index = 0; index < line.size(); ++index) {
        const QChar character = line.at(index);
        if (character == '"') {
            if (quoted && index + 1 < line.size() && line.at(index + 1) == '"') {
                field += '"';
                ++index;
            } else {
                quoted = !quoted;
            }
        } else if (character == delimiter && !quoted) {
            fields.push_back(field.toStdString());
            field.clear();
        } else {
            field += character;
        }
    }
    fields.push_back(field.toStdString());
    return fields;
}

// The decoded buffer outlives the cursor. Never materialize a QString per record.
class RecordCursor {
public:
    explicit RecordCursor(QStringView text, bool preview = false)
        : text_(text), preview_(preview)
    {
        if (!text_.isEmpty() && text_.front() == QChar(0xFEFF)) {
            ++offset_;
        }
    }

    bool next(QStringView& record)
    {
        if (offset_ >= text_.size()) {
            return false;
        }
        const qsizetype begin = offset_;
        first_line_ = line_;
        bool quoted = false;
        while (offset_ < text_.size()) {
            const QChar ch = text_.at(offset_++);
            if (ch == '"') {
                if (quoted && offset_ < text_.size() && text_.at(offset_) == '"') {
                    ++offset_;
                } else {
                    quoted = !quoted;
                }
            } else if (ch == '\r' || ch == '\n') {
                const qsizetype end = offset_ - 1;
                if (ch == '\r' && offset_ < text_.size() && text_.at(offset_) == '\n') {
                    ++offset_;
                }
                ++line_;
                if (!quoted) {
                    record = text_.sliced(begin, end - begin);
                    return true;
                }
            }
        }
        // A byte-limited preview can end mid-record or mid-character.
        if (preview_ || quoted) {
            incomplete_ = !preview_ && quoted;
            return false;
        }
        record = text_.sliced(begin);
        return true;
    }

    std::size_t first_line() const { return first_line_; }
    bool incomplete() const { return incomplete_; }

private:
    QStringView text_;
    qsizetype offset_ = 0;
    std::size_t line_ = 1;
    std::size_t first_line_ = 1;
    bool preview_ = false;
    bool incomplete_ = false;
};

}  // namespace

std::optional<domain::DataTable> CsvImporter::import_file(
    const QString& file_path,
    QString* error_message)
{
    QFile file(file_path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error_message != nullptr) {
            *error_message = file.errorString();
        }
        return std::nullopt;
    }

    QString content = QString::fromUtf8(file.readAll());
    if (file.error() != QFileDevice::NoError) {
        if (error_message) {
            *error_message = file.errorString();
        }
        return std::nullopt;
    }
    RecordCursor records(content);
    QStringView line;
    if (!records.next(line)) {
        if (error_message) {
            *error_message = records.incomplete()
                ? QStringLiteral("CSV 表头引号未闭合。") : QStringLiteral("CSV 文件为空。");
        }
        return std::nullopt;
    }
    const QString header_line = line.toString();
    const QChar delimiter =
        header_line.count(',') >= header_line.count(';') ? ',' : ';';

    domain::DataTable table;
    table.name = QFileInfo(file_path).completeBaseName().toStdString();
    table.source_path = file_path.toStdString();
    table.columns = split_line(header_line, delimiter);
    for (std::size_t index = 0; index < table.columns.size(); ++index) {
        if (table.columns[index].empty()) {
            table.import_warnings.push_back(
                "第 " + std::to_string(index + 1) + " 列的列名为空。");
        }
        if (std::find(table.columns.begin(), table.columns.begin() + index,
                      table.columns[index]) != table.columns.begin() + index) {
            table.import_warnings.push_back(
                "检测到重复列名：" + table.columns[index]);
        }
    }
    constexpr std::size_t kMaxFieldCountWarnings = 50;
    std::size_t field_count_mismatches = 0;
    while (records.next(line)) {
        if (line.trimmed().isEmpty()) {
            continue;
        }
        auto row = split_line(line, delimiter);
        if (row.size() != table.columns.size()
            && ++field_count_mismatches <= kMaxFieldCountWarnings) {
            table.import_warnings.push_back(
                "第 " + std::to_string(records.first_line()) + " 行包含 "
                + std::to_string(row.size()) + " 个字段，表头包含 "
                + std::to_string(table.columns.size()) + " 个字段。"
                + (row.size() > table.columns.size()
                       ? "多出的字段已丢弃。" : "缺少的字段按缺失值处理。"));
        }
        row.resize(table.columns.size());
        table.rows.push_back(std::move(row));
    }
    if (records.incomplete()) {
        if (error_message) {
            *error_message = QStringLiteral("CSV 第 %1 行起的引号未闭合，导入已停止。")
                .arg(static_cast<qulonglong>(records.first_line()));
        }
        return std::nullopt;
    }
    if (field_count_mismatches > kMaxFieldCountWarnings) {
        table.import_warnings.push_back(
            "另有 " + std::to_string(field_count_mismatches - kMaxFieldCountWarnings)
            + " 行的字段数与表头不一致，处理方式相同，未逐条列出。");
    }
    content.clear();
    domain::populate_data_table_contract(table);
    table.import_metadata.schema_version = 1;
    table.import_metadata.warnings = table.import_warnings;
    return table;
}

}  // namespace datalab::infrastructure
