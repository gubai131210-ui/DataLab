#include "ui/expression_assist.h"

#include "domain/data_ops/expression.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QLineEdit>
#include <QMenu>
#include <QStandardItem>
#include <QStandardItemModel>

#include <algorithm>
#include <map>

namespace expression_assist {
namespace {

bool is_text_quote(const QChar character)
{
    return character == QLatin1Char('"') || character == QChar(0x201C) || character == QChar(0x201D);
}

bool is_name_quote(const QChar character)
{
    return character == QLatin1Char('\'') || character == QChar(0x2018)
        || character == QChar(0x2019);
}

bool is_name_character(const QChar character)
{
    return character.isLetterOrNumber() || character == QLatin1Char('_');
}

QString column_name_of(const QString& reference)
{
    if (reference.size() >= 2 && reference.startsWith(QLatin1Char('\''))
        && reference.endsWith(QLatin1Char('\''))) {
        return reference.mid(1, reference.size() - 2);
    }
    return reference;
}

Candidate candidate_for(const datalab::domain::data_ops::ExpressionFunctionInfo& info)
{
    Candidate candidate;
    candidate.label = QString::fromStdString(info.signature);
    candidate.detail = QString::fromStdString(info.description);
    candidate.insert_text = QString::fromStdString(info.name) + QStringLiteral("()");
    candidate.cursor_back = info.maximum_arguments == 0 ? 0 : 1;
    candidate.is_function = true;
    return candidate;
}

}  // namespace

Prefix prefix_at(const QString& text, int cursor)
{
    Prefix prefix;
    cursor = std::clamp(cursor, 0, static_cast<int>(text.size()));
    // 先看光标是不是落在引号里：双引号里是文本常量，不补全；单引号里是列名。
    int open_name_quote = -1;
    bool in_text = false;
    for (int index = 0; index < cursor; ++index) {
        const QChar character = text[index];
        if (in_text) {
            in_text = !is_text_quote(character);
        } else if (open_name_quote >= 0) {
            if (is_name_quote(character)) {
                open_name_quote = -1;
            }
        } else if (is_text_quote(character)) {
            in_text = true;
        } else if (is_name_quote(character)) {
            open_name_quote = index;
        }
    }
    if (in_text) {
        return prefix;
    }
    if (open_name_quote >= 0) {
        prefix.usable = true;
        prefix.quoted = true;
        prefix.start = open_name_quote;
        prefix.text = text.mid(open_name_quote + 1, cursor - open_name_quote - 1);
        return prefix;
    }
    int start = cursor;
    while (start > 0 && is_name_character(text[start - 1])) {
        --start;
    }
    if (start == cursor || text[start].isDigit()) {
        return prefix;
    }
    prefix.usable = true;
    prefix.start = start;
    prefix.text = text.mid(start, cursor - start);
    return prefix;
}

std::vector<Candidate> candidates(const Prefix& prefix, const QStringList& column_references)
{
    std::vector<Candidate> result;
    if (!prefix.usable || (prefix.text.isEmpty() && !prefix.quoted)) {
        return result;
    }
    std::vector<Candidate> containing;
    for (const QString& reference : column_references) {
        if (reference.isEmpty()) {
            continue;
        }
        const QString name = column_name_of(reference);
        Candidate candidate;
        candidate.label = name;
        candidate.detail = QStringLiteral("列");
        candidate.insert_text = reference;
        if (name.startsWith(prefix.text, Qt::CaseInsensitive)) {
            result.push_back(std::move(candidate));
        } else if (name.contains(prefix.text, Qt::CaseInsensitive)) {
            containing.push_back(std::move(candidate));
        }
    }
    if (!prefix.quoted) {
        for (const auto& info : datalab::domain::data_ops::expression_functions()) {
            if (QString::fromStdString(info.name).startsWith(prefix.text, Qt::CaseInsensitive)) {
                result.push_back(candidate_for(info));
            }
        }
    }
    result.insert(result.end(), containing.begin(), containing.end());
    // 已经完整写出唯一匹配的列名时不再提示。
    if (result.size() == 1 && !result.front().is_function && !prefix.quoted
        && result.front().insert_text == prefix.text) {
        result.clear();
    }
    return result;
}

Edit apply_candidate(const QString& text, int cursor, const Prefix& prefix,
                     const Candidate& candidate)
{
    cursor = std::clamp(cursor, 0, static_cast<int>(text.size()));
    const int start = std::clamp(prefix.start, 0, cursor);
    int end = cursor;
    // 光标后面紧跟着同一个名字的剩余部分（在名字中间补全）时一并替换。
    if (!prefix.quoted) {
        while (end < text.size() && is_name_character(text[end])) {
            ++end;
        }
    } else if (end < text.size() && is_name_quote(text[end])) {
        ++end;
    }
    QString inserted = candidate.insert_text;
    int cursor_back = candidate.cursor_back;
    // 后面已经有左括号时只补函数名。
    if (candidate.is_function && end < text.size() && text[end] == QLatin1Char('(')) {
        inserted.chop(2);
        cursor_back = 0;
    }
    Edit edit;
    edit.text = text.left(start) + inserted + text.mid(end);
    edit.cursor = start + static_cast<int>(inserted.size()) - cursor_back;
    edit.start = start;
    edit.removed = end - start;
    edit.inserted = inserted;
    return edit;
}

Candidate function_candidate(const QString& name)
{
    for (const auto& info : datalab::domain::data_ops::expression_functions()) {
        if (QString::fromStdString(info.name) == name) {
            return candidate_for(info);
        }
    }
    return {};
}

}  // namespace expression_assist

ExpressionAssist::ExpressionAssist(QLineEdit* editor, QStringList column_references)
    : QObject(editor)
    , editor_(editor)
    , column_references_(std::move(column_references))
    , completer_(new QCompleter(this))
    , model_(new QStandardItemModel(this))
{
    completer_->setModel(model_);
    completer_->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    completer_->setWidget(editor_);
    completer_->popup()->setObjectName(QStringLiteral("expression_completion_popup"));
    connect(editor_, &QLineEdit::textEdited, this, [this] { refresh(); });
    connect(completer_, qOverload<const QModelIndex&>(&QCompleter::activated), this,
            [this](const QModelIndex& index) { accept_candidate(index.row()); });
}

const std::vector<expression_assist::Candidate>& ExpressionAssist::current_candidates() const
{
    return candidates_;
}

bool ExpressionAssist::popup_visible() const
{
    return completer_->popup()->isVisible();
}

void ExpressionAssist::hide_popup()
{
    candidates_.clear();
    model_->clear();
    completer_->popup()->hide();
}

void ExpressionAssist::refresh()
{
    if (applying_) {
        return;
    }
    prefix_ = expression_assist::prefix_at(editor_->text(), editor_->cursorPosition());
    std::vector<expression_assist::Candidate> found =
        expression_assist::candidates(prefix_, column_references_);
    if (found.empty()) {
        hide_popup();
        return;
    }
    candidates_ = std::move(found);
    model_->clear();
    for (const expression_assist::Candidate& candidate : candidates_) {
        auto* item = new QStandardItem(candidate.label + QStringLiteral("    ") + candidate.detail);
        item->setEditable(false);
        model_->appendRow(item);
    }
    QRect area = editor_->rect();
    area.setWidth(std::max(area.width(), 360));
    completer_->complete(area);
    completer_->popup()->setCurrentIndex(model_->index(0, 0));
}

void ExpressionAssist::accept_candidate(int row)
{
    if (row < 0 || row >= static_cast<int>(candidates_.size())) {
        return;
    }
    const expression_assist::Candidate candidate = candidates_[static_cast<std::size_t>(row)];
    const expression_assist::Edit edit = expression_assist::apply_candidate(
        editor_->text(), editor_->cursorPosition(), prefix_, candidate);
    applying_ = true;
    // 选中要替换的部分再插入，这样输入框自己的撤销还能用。
    editor_->setSelection(edit.start, edit.removed);
    editor_->insert(edit.inserted);
    editor_->setCursorPosition(edit.cursor);
    applying_ = false;
    hide_popup();
    editor_->setFocus();
}

void ExpressionAssist::insert_function(const QString& name)
{
    const expression_assist::Candidate candidate = expression_assist::function_candidate(name);
    if (candidate.insert_text.isEmpty()) {
        return;
    }
    applying_ = true;
    editor_->insert(candidate.insert_text);
    editor_->setCursorPosition(editor_->cursorPosition() - candidate.cursor_back);
    applying_ = false;
    hide_popup();
    editor_->setFocus();
}

QMenu* ExpressionAssist::create_function_menu(QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("expression_function_menu"));
    std::map<QString, QMenu*> groups;
    for (const auto& info : datalab::domain::data_ops::expression_functions()) {
        const QString category = QString::fromStdString(info.category);
        if (groups.find(category) == groups.end()) {
            groups[category] = menu->addMenu(category);
        }
        const QString name = QString::fromStdString(info.name);
        QAction* action = groups[category]->addAction(
            QString::fromStdString(info.signature) + QStringLiteral("    ")
                + QString::fromStdString(info.description));
        action->setObjectName(QStringLiteral("expression_function_") + name);
        connect(action, &QAction::triggered, this, [this, name] { insert_function(name); });
    }
    return menu;
}
