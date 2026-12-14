#pragma once

#include <QString>
#include <QStringList>

#include <vector>

namespace datalab::ui {

// 把剪贴板文本拆成行和单元格，规则与 Excel 复制出来的格式一致：
// - 有制表符时按制表符分列，否则按逗号；
// - 以 " 开头并正确闭合的字段是引号字段，内部可含分隔符和换行，"" 表示一个引号；
// - \r\n、\r、\n 都算换行，文本末尾的换行不产生空行。
// 以 " 开头但没有闭合的字段按普通文本处理，避免吞掉后面的整张表。
std::vector<QStringList> parse_clipboard_table(const QString& text);

}  // namespace datalab::ui
