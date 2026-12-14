#include "ui/clipboard_table_parser.h"

namespace datalab::ui {
namespace {

bool is_line_break(QChar ch)
{
    return ch == QLatin1Char('\n') || ch == QLatin1Char('\r');
}

// start 指向开引号之后的第一个字符。返回闭引号的位置；
// 闭引号后面必须紧跟分隔符、换行或文本结尾，否则认为这不是引号字段。
qsizetype find_closing_quote(const QString& text, qsizetype start, QChar delimiter)
{
    for (qsizetype i = start; i < text.size(); ++i) {
        if (text[i] != QLatin1Char('"')) {
            continue;
        }
        if (i + 1 < text.size() && text[i + 1] == QLatin1Char('"')) {
            ++i;
            continue;
        }
        const bool at_field_end = i + 1 == text.size()
            || text[i + 1] == delimiter || is_line_break(text[i + 1]);
        return at_field_end ? i : -1;
    }
    return -1;
}

}  // namespace

std::vector<QStringList> parse_clipboard_table(const QString& source)
{
    QString text = source;
    while (!text.isEmpty() && is_line_break(text.back())) {
        text.chop(1);
    }
    std::vector<QStringList> rows;
    if (text.isEmpty()) {
        return rows;
    }
    const QChar delimiter = text.contains(QLatin1Char('\t'))
        ? QLatin1Char('\t') : QLatin1Char(',');

    QStringList row;
    QString field;
    qsizetype i = 0;
    bool at_field_start = true;
    while (i < text.size()) {
        const QChar ch = text[i];
        if (at_field_start && ch == QLatin1Char('"')) {
            const qsizetype closing = find_closing_quote(text, i + 1, delimiter);
            if (closing >= 0) {
                field = text.mid(i + 1, closing - i - 1);
                field.replace(QStringLiteral("\"\""), QStringLiteral("\""));
                i = closing + 1;
                at_field_start = false;
                continue;
            }
        }
        at_field_start = false;
        if (ch == delimiter) {
            row.push_back(field);
            field.clear();
            at_field_start = true;
            ++i;
            continue;
        }
        if (is_line_break(ch)) {
            row.push_back(field);
            field.clear();
            rows.push_back(row);
            row.clear();
            at_field_start = true;
            i += (ch == QLatin1Char('\r') && i + 1 < text.size()
                  && text[i + 1] == QLatin1Char('\n')) ? 2 : 1;
            continue;
        }
        field.append(ch);
        ++i;
    }
    row.push_back(field);
    rows.push_back(row);
    return rows;
}

}  // namespace datalab::ui
