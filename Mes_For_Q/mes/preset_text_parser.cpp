#include "preset_text_parser.h"

#include <QRegularExpression>
#include <QSet>

namespace {

QString normalize_cell(const QString& raw) {
    QString value = raw;
    value.remove(QChar(0xFEFF));
    value.remove(QChar(0x200B));
    value.remove(QChar(0x00A0));
    value.remove(QLatin1Char('\r'));
    value.remove(QLatin1Char('\n'));
    value.remove(QLatin1Char('\t'));
    if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"'))) {
        value = value.mid(1, value.size() - 2);
    }
    return value.trimmed();
}

QStringList non_empty_columns(const QStringList& raw_columns) {
    QStringList columns;
    for (const QString& part : raw_columns) {
        const QString cell = normalize_cell(part);
        if (!cell.isEmpty()) {
            columns.append(cell);
        }
    }
    return columns;
}

bool split_dual_columns(const QString& line, QString* test_item, QString* test_spec) {
    if (test_item == nullptr || test_spec == nullptr) {
        return false;
    }

    const QStringList tab_columns = non_empty_columns(line.split(QLatin1Char('\t')));
    if (tab_columns.size() >= 2) {
        *test_item = tab_columns.at(0);
        *test_spec = tab_columns.at(1);
        return true;
    }

    for (QChar separator : {QLatin1Char(','), QLatin1Char(';')}) {
        if (!line.contains(separator)) {
            continue;
        }
        const QStringList columns = non_empty_columns(line.split(separator));
        if (columns.size() >= 2) {
            *test_item = columns.at(0);
            *test_spec = columns.at(1);
            return true;
        }
    }

    if (tab_columns.size() == 1) {
        *test_item = tab_columns.at(0);
        *test_spec = QString{};
        return false;
    }

    *test_item = QString{};
    *test_spec = QString{};
    return false;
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

bool is_wip_group_header(const QString& value) {
    const QString normalized = value.toCaseFolded();
    return normalized == QStringLiteral("wipgroup")
        || normalized == QStringLiteral("wip group")
        || normalized == QStringLiteral("group")
        || normalized == QStringLiteral("组")
        || normalized == QStringLiteral("工序组");
}

}  // namespace

PresetTextParseResult parse_test_value_text(const QString& text, QString* error) {
    PresetTextParseResult result;
    if (text.trimmed().isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("粘贴内容为空。");
        }
        return result;
    }

    QSet<QString> seen;
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                         Qt::SkipEmptyParts);
    for (int line_no = 0; line_no < lines.size(); ++line_no) {
        QString test_item;
        QString test_spec;
        if (!split_dual_columns(lines.at(line_no), &test_item, &test_spec)) {
            if (test_item.isEmpty()) {
                continue;
            }
            if (is_test_item_header(test_item)) {
                continue;
            }
            if (error != nullptr) {
                if (lines.at(line_no).contains(QLatin1Char('\t'))) {
                    *error = QStringLiteral(
                        "第 %1 行未能解析出 TestSpec：请从 Excel 同时选中 TestItem 与 "
                        "TestSpec 两列后复制。")
                                 .arg(line_no + 1);
                } else {
                    *error = QStringLiteral(
                        "第 %1 行仅检测到一列：请从 Excel 同时选中 TestItem 与 TestSpec "
                        "两列后复制。")
                                 .arg(line_no + 1);
                }
            }
            return {};
        }
        if (is_test_item_header(test_item)) {
            continue;
        }
        if (test_spec.isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("第 %1 行 TestSpec 为空。").arg(line_no + 1);
            }
            return {};
        }
        const QString key = test_item + QLatin1Char('\x1F') + test_spec;
        if (seen.contains(key)) {
            ++result.skipped_duplicates;
            continue;
        }
        seen.insert(key);
        result.items.append({test_item, test_spec});
    }

    if (result.items.isEmpty() && error != nullptr) {
        *error = QStringLiteral("没有有效的 TestItem/TestSpec 数据。");
    }
    return result;
}

QStringList extract_single_column_lines(const QString& text) {
    QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                   Qt::KeepEmptyParts);
    while (!lines.isEmpty() && lines.back().trimmed().isEmpty()) {
        lines.removeLast();
    }
    QStringList values;
    for (const QString& line : lines) {
        values.append(normalize_cell(line.split(QLatin1Char('\t')).value(0)));
    }
    return values;
}

PresetTextParseResult parse_test_value_paired_lines(
    const QString& test_item_text,
    const QString& test_spec_text,
    QString* error)
{
    PresetTextParseResult result;
    QStringList item_lines = extract_single_column_lines(test_item_text);
    QStringList spec_lines = extract_single_column_lines(test_spec_text);
    if (item_lines.isEmpty() && spec_lines.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("TestItem 与 TestSpec 粘贴区均为空。");
        }
        return result;
    }
    if (item_lines.size() != spec_lines.size()) {
        // 允许只粘贴其中一列，另一列整体按空处理。
        // 注意必须填「空串」而不是 QString{}（null）：null 绑定到 SQLite 会变成 NULL，
        // 撞上 test_items 的 NOT NULL 约束。
        if (item_lines.isEmpty()) {
            item_lines = QStringList(spec_lines.size(), QStringLiteral(""));
        } else if (spec_lines.isEmpty()) {
            spec_lines = QStringList(item_lines.size(), QStringLiteral(""));
        } else {
            if (error != nullptr) {
                *error = QStringLiteral(
                    "TestItem 与 TestSpec 行数不一致：TestItem %1 行，TestSpec %2 行。"
                    "请从 Excel 分别复制两列，并确保行数相同。")
                             .arg(item_lines.size())
                             .arg(spec_lines.size());
            }
            return result;
        }
    }

    QSet<QString> seen;
    for (int line_no = 0; line_no < item_lines.size(); ++line_no) {
        const QString test_item = item_lines.at(line_no);
        const QString test_spec = spec_lines.at(line_no);
        if (test_item.isEmpty() && test_spec.isEmpty()) {
            continue;
        }
        if (is_test_item_header(test_item) || is_test_item_header(test_spec)) {
            continue;
        }
        // TestItem / TestSpec 允许只填其中一个。
        const QString key = test_item + QLatin1Char('\x1F') + test_spec;
        if (seen.contains(key)) {
            ++result.skipped_duplicates;
            continue;
        }
        seen.insert(key);
        result.items.append({test_item, test_spec});
    }

    if (result.items.isEmpty() && error != nullptr) {
        *error = QStringLiteral("没有有效的 TestItem/TestSpec 数据。");
    }
    return result;
}

NameListParseResult parse_name_list_text(const QString& text, QString* error) {
    NameListParseResult result;
    if (text.trimmed().isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("粘贴内容为空。");
        }
        return result;
    }

    QSet<QString> seen;
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                         Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const QString name = normalize_cell(line.split(QLatin1Char('\t')).value(0));
        if (name.isEmpty()) {
            continue;
        }
        if (is_wip_group_header(name)) {
            continue;
        }
        const QString key = name.toCaseFolded();
        if (seen.contains(key)) {
            ++result.skipped_duplicates;
            continue;
        }
        seen.insert(key);
        result.names.append(name);
    }

    if (result.names.isEmpty() && error != nullptr) {
        *error = QStringLiteral("没有有效的 WipGroup 名称。");
    }
    return result;
}
