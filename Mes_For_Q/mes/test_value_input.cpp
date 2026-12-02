#include "test_value_input.h"

#include <QFileInfo>
#include <QSet>

#include <xlsxdocument.h>

namespace {

QString normalize_cell(const QString& raw) {
    QString value = raw;
    value.remove(QChar(0xFEFF));
    value.remove(QChar(0x200B));
    value.remove(QLatin1Char('\r'));
    value.remove(QLatin1Char('\n'));
    value.remove(QLatin1Char('\t'));
    return value.trimmed();
}

bool is_test_item_header(const QString& value) {
    const QString normalized = value.toCaseFolded();
    return normalized == QStringLiteral("testitem")
        || normalized == QStringLiteral("test item")
        || normalized == QStringLiteral("testspec")
        || normalized == QStringLiteral("test spec")
        || normalized == QStringLiteral("测试项目")
        || normalized == QStringLiteral("测试项")
        || normalized == QStringLiteral("测试规格");
}

}  // namespace

QVector<TestValueInput> read_test_value_inputs(const QString& file_path, QString* error) {
    QXlsx::Document document(file_path);
    const QXlsx::CellRange range = document.dimension();
    if (!range.isValid() || range.rowCount() == 0) {
        if (error != nullptr) {
            *error = QStringLiteral("XLSX 中没有可读取的数据。");
        }
        return {};
    }
    if (range.columnCount() < 2) {
        if (error != nullptr) {
            *error = QStringLiteral("两列模式要求第一列为 TestItem，第二列为 TestSpec。");
        }
        return {};
    }

    QVector<TestValueInput> inputs;
    QSet<QString> seen;
    for (int row = range.firstRow(); row <= range.lastRow(); ++row) {
        const QString item = normalize_cell(
            document.read(row, range.firstColumn()).toString());
        if (is_test_item_header(item)) {
            continue;
        }
        const QString spec = normalize_cell(
            document.read(row, range.firstColumn() + 1).toString());
        if (item.isEmpty()) {
            if (!spec.isEmpty()) {
                if (error != nullptr) {
                    *error = QStringLiteral("第 %1 行 TestItem 为空。").arg(row);
                }
                return {};
            }
            continue;
        }
        if (spec.isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 行 TestSpec 为空。").arg(row);
            }
            return {};
        }
        const QString key = item + QLatin1Char('\x1F') + spec;
        if (seen.contains(key)) {
            continue;
        }
        seen.insert(key);
        inputs.append({item, spec});
    }
    if (inputs.isEmpty() && error != nullptr) {
        *error = QStringLiteral("XLSX 没有有效的 TestItem/TestSpec 数据。");
    }
    return inputs;
}
