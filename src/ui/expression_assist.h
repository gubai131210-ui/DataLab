#pragma once

// 表达式输入框的自动补全和函数菜单（计算器、按条件排除行、子集工作表共用）。

#include <QObject>
#include <QString>
#include <QStringList>

#include <vector>

class QCompleter;
class QLineEdit;
class QMenu;
class QStandardItemModel;

namespace expression_assist {

// 光标前正在输入的那个名字。
struct Prefix {
    bool usable = false;
    int start = 0;      // 名字在文本里的起始位置；在单引号里时指向开头的引号
    QString text;       // 已输入的部分（不含引号）
    bool quoted = false;
};

struct Candidate {
    QString label;        // 列名，或函数的写法（例如 round(x, 位数)）
    QString detail;       // “列”，或函数说明
    QString insert_text;  // 替换已输入部分的文本
    int cursor_back = 0;  // 插入后光标往回退几个字符（函数停在括号里）
    bool is_function = false;
};

struct Edit {
    QString text;         // 替换后的整段文本
    int cursor = 0;       // 替换后的光标位置
    int start = 0;        // 被替换部分的起始位置
    int removed = 0;      // 被替换部分的长度
    QString inserted;     // 换上去的文本
};

Prefix prefix_at(const QString& text, int cursor);

// column_references：每列在表达式里的写法（data_commands::column_reference 的结果）。
std::vector<Candidate> candidates(const Prefix& prefix, const QStringList& column_references);

Edit apply_candidate(const QString& text, int cursor, const Prefix& prefix,
                     const Candidate& candidate);

// 函数菜单插入的文本：有参数时是“名字()”，光标停在括号里。
Candidate function_candidate(const QString& name);

}  // namespace expression_assist

class ExpressionAssist final : public QObject {
    Q_OBJECT

public:
    ExpressionAssist(QLineEdit* editor, QStringList column_references);

    // 当前弹出列表里的候选项（没有弹出时为空）。
    const std::vector<expression_assist::Candidate>& current_candidates() const;
    bool popup_visible() const;
    // 选用第 row 个候选项，相当于在弹出列表里点它。
    void accept_candidate(int row);
    // 按函数分类建好的菜单；点某一项把函数插入到光标处。归 parent 所有。
    QMenu* create_function_menu(QWidget* parent);
    void insert_function(const QString& name);

private:
    void refresh();
    void hide_popup();

    QLineEdit* editor_ = nullptr;
    QStringList column_references_;
    QCompleter* completer_ = nullptr;
    QStandardItemModel* model_ = nullptr;
    expression_assist::Prefix prefix_;
    std::vector<expression_assist::Candidate> candidates_;
    bool applying_ = false;
};
