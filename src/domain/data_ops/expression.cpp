#include "domain/data_ops/expression.h"

#include "domain/column_extract.h"
#include "domain/data_ops/decimal_arithmetic.h"
#include "domain/data_ops/rolling_median.h"
#include "domain/statistics/centered_scale.h"
#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace datalab::domain::data_ops {
namespace {

constexpr int kMaxNestingDepth = 200;
constexpr double kPi = 3.14159265358979323846;

enum class ValueKind : unsigned char { missing, number, text };

struct Value {
    ValueKind kind = ValueKind::missing;
    double number = 0.0;
    std::string text;

    // 非有限的结果（除以 0、负数开方、溢出）一律当作缺失。
    static Value of_number(double value)
    {
        Value result;
        if (std::isfinite(value)) {
            result.kind = ValueKind::number;
            result.number = value;
        }
        return result;
    }

    static Value of_text(std::string value)
    {
        Value result;
        result.kind = ValueKind::text;
        result.text = std::move(value);
        return result;
    }

    static Value of_bool(bool value) { return of_number(value ? 1.0 : 0.0); }
};

using Column = std::vector<Value>;

struct SyntaxError {
    std::string message;
    std::size_t offset = 0;
};

std::string trim(const std::string& text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string ascii_lower(std::string text)
{
    for (char& character : text) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return text;
}

std::string ascii_upper(std::string text)
{
    for (char& character : text) {
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    }
    return text;
}

std::size_t utf8_char_length(unsigned char lead)
{
    if (lead < 0x80) {
        return 1;
    }
    if ((lead & 0xE0) == 0xC0) {
        return 2;
    }
    if ((lead & 0xF0) == 0xE0) {
        return 3;
    }
    if ((lead & 0xF8) == 0xF0) {
        return 4;
    }
    return 1;
}

// 把字节偏移拆成字符边界，供 len/left/right 和报错位置使用。
std::vector<std::size_t> utf8_boundaries(const std::string& text)
{
    std::vector<std::size_t> boundaries;
    std::size_t position = 0;
    while (position < text.size()) {
        boundaries.push_back(position);
        position += utf8_char_length(static_cast<unsigned char>(text[position]));
    }
    boundaries.push_back(text.size());
    return boundaries;
}

std::size_t character_index(const std::string& text, std::size_t offset)
{
    std::size_t count = 0;
    std::size_t position = 0;
    while (position < offset && position < text.size()) {
        position += utf8_char_length(static_cast<unsigned char>(text[position]));
        ++count;
    }
    return count + 1;
}

bool starts_with_at(const std::string& text, std::size_t position, const char* literal)
{
    std::size_t index = 0;
    while (literal[index] != '\0') {
        if (position + index >= text.size() || text[position + index] != literal[index]) {
            return false;
        }
        ++index;
    }
    return true;
}

enum class TokenKind {
    number, text, name, quoted_name, op, left_paren, right_paren, comma, end
};

struct Token {
    TokenKind kind = TokenKind::end;
    std::string text;
    double number = 0.0;
    std::size_t offset = 0;
};

// 中文输入法下常见的全角符号，按对应的半角符号处理，免得用户切换输入法。
struct WideSymbol {
    const char* bytes;
    TokenKind kind;
    const char* text;
};

const WideSymbol kWideSymbols[] = {
    {"（", TokenKind::left_paren, "("},
    {"）", TokenKind::right_paren, ")"},
    {"，", TokenKind::comma, ","},
    {"≤", TokenKind::op, "<="},
    {"≥", TokenKind::op, ">="},
    {"≠", TokenKind::op, "<>"},
    {"＝", TokenKind::op, "="},
    {"＞", TokenKind::op, ">"},
    {"＜", TokenKind::op, "<"},
    {"＋", TokenKind::op, "+"},
    {"－", TokenKind::op, "-"},
    {"×", TokenKind::op, "*"},
    {"÷", TokenKind::op, "/"},
};

const char* const kWideSpace = "　";
const char* const kTextQuotes[] = {"\"", "“", "”"};
const char* const kNameQuotes[] = {"'", "‘", "’"};

std::size_t quote_length_at(
    const std::string& text, std::size_t position, const char* const* quotes, std::size_t count)
{
    for (std::size_t index = 0; index < count; ++index) {
        if (starts_with_at(text, position, quotes[index])) {
            return std::char_traits<char>::length(quotes[index]);
        }
    }
    return 0;
}

bool is_wide_special_at(const std::string& text, std::size_t position)
{
    for (const WideSymbol& symbol : kWideSymbols) {
        if (starts_with_at(text, position, symbol.bytes)) {
            return true;
        }
    }
    return starts_with_at(text, position, kWideSpace)
        || quote_length_at(text, position, kTextQuotes, 3) > 0
        || quote_length_at(text, position, kNameQuotes, 3) > 0;
}

bool is_name_start(unsigned char character)
{
    return std::isalpha(character) != 0 || character == '_' || character >= 0x80;
}

class Tokenizer {
public:
    explicit Tokenizer(const std::string& source)
        : source_(source)
    {
    }

    std::vector<Token> run()
    {
        std::vector<Token> tokens;
        while (true) {
            skip_spaces();
            if (position_ >= source_.size()) {
                break;
            }
            tokens.push_back(next());
        }
        Token end;
        end.offset = source_.size();
        tokens.push_back(end);
        return tokens;
    }

private:
    void skip_spaces()
    {
        while (position_ < source_.size()) {
            if (std::isspace(static_cast<unsigned char>(source_[position_])) != 0) {
                ++position_;
            } else if (starts_with_at(source_, position_, kWideSpace)) {
                position_ += std::char_traits<char>::length(kWideSpace);
            } else {
                break;
            }
        }
    }

    Token make(TokenKind kind, std::string text, std::size_t offset) const
    {
        Token token;
        token.kind = kind;
        token.text = std::move(text);
        token.offset = offset;
        return token;
    }

    Token next()
    {
        const std::size_t offset = position_;
        const unsigned char character = static_cast<unsigned char>(source_[position_]);
        const bool digit_follows = position_ + 1 < source_.size()
            && std::isdigit(static_cast<unsigned char>(source_[position_ + 1])) != 0;
        if (std::isdigit(character) != 0 || (character == '.' && digit_follows)) {
            return read_number();
        }
        if (const std::size_t quote = quote_length_at(source_, position_, kTextQuotes, 3)) {
            position_ += quote;
            return make(TokenKind::text, read_until_quote(kTextQuotes, offset), offset);
        }
        if (const std::size_t quote = quote_length_at(source_, position_, kNameQuotes, 3)) {
            position_ += quote;
            return make(TokenKind::quoted_name, read_until_quote(kNameQuotes, offset), offset);
        }
        for (const WideSymbol& symbol : kWideSymbols) {
            if (starts_with_at(source_, position_, symbol.bytes)) {
                position_ += std::char_traits<char>::length(symbol.bytes);
                return make(symbol.kind, symbol.text, offset);
            }
        }
        static const std::pair<const char*, const char*> two_char_ops[] = {
            {"==", "="}, {"<>", "<>"}, {"!=", "<>"}, {"<=", "<="}, {">=", ">="},
            {"&&", "and"}, {"||", "or"}, {"**", "^"},
        };
        for (const auto& [literal, canonical] : two_char_ops) {
            if (starts_with_at(source_, position_, literal)) {
                position_ += 2;
                return make(TokenKind::op, canonical, offset);
            }
        }
        ++position_;
        switch (character) {
        case '(':
            return make(TokenKind::left_paren, "(", offset);
        case ')':
            return make(TokenKind::right_paren, ")", offset);
        case ',':
            return make(TokenKind::comma, ",", offset);
        case '+': case '-': case '*': case '/': case '^': case '=': case '<': case '>':
            return make(TokenKind::op, std::string(1, static_cast<char>(character)), offset);
        case '!':
            return make(TokenKind::op, "not", offset);
        default:
            break;
        }
        position_ = offset;
        if (is_name_start(character)) {
            return read_name();
        }
        const std::size_t length = utf8_char_length(character);
        throw SyntaxError{"不能识别的字符“" + source_.substr(offset, length) + "”。", offset};
    }

    Token read_number()
    {
        const std::size_t offset = position_;
        const auto skip_digits = [this] {
            while (position_ < source_.size()
                   && std::isdigit(static_cast<unsigned char>(source_[position_])) != 0) {
                ++position_;
            }
        };
        skip_digits();
        if (position_ < source_.size() && source_[position_] == '.') {
            ++position_;
            skip_digits();
        }
        // 只有后面确实跟着数字时才把 e 当成指数，否则它是下一个名字的开头。
        if (position_ < source_.size() && (source_[position_] == 'e' || source_[position_] == 'E')) {
            std::size_t probe = position_ + 1;
            if (probe < source_.size() && (source_[probe] == '+' || source_[probe] == '-')) {
                ++probe;
            }
            if (probe < source_.size()
                && std::isdigit(static_cast<unsigned char>(source_[probe])) != 0) {
                position_ = probe;
                skip_digits();
            }
        }
        Token token = make(TokenKind::number, source_.substr(offset, position_ - offset), offset);
        if (!parse_finite_number(token.text, token.number)) {
            throw SyntaxError{"数值“" + token.text + "”超出了可表示的范围。", offset};
        }
        return token;
    }

    std::string read_until_quote(const char* const* quotes, std::size_t opening_offset)
    {
        const std::size_t begin = position_;
        while (position_ < source_.size()) {
            if (const std::size_t quote = quote_length_at(source_, position_, quotes, 3)) {
                std::string content = source_.substr(begin, position_ - begin);
                position_ += quote;
                return content;
            }
            position_ += utf8_char_length(static_cast<unsigned char>(source_[position_]));
        }
        throw SyntaxError{"引号没有配对，缺少结尾的引号。", opening_offset};
    }

    Token read_name()
    {
        const std::size_t offset = position_;
        while (position_ < source_.size()) {
            const unsigned char character = static_cast<unsigned char>(source_[position_]);
            if (std::isalnum(character) != 0 || character == '_') {
                ++position_;
            } else if (character >= 0x80 && !is_wide_special_at(source_, position_)) {
                position_ += utf8_char_length(character);
            } else {
                break;
            }
        }
        std::string name = source_.substr(offset, position_ - offset);
        const std::string lower = ascii_lower(name);
        if (lower == "and" || lower == "or" || lower == "not") {
            return make(TokenKind::op, lower, offset);
        }
        return make(TokenKind::name, std::move(name), offset);
    }

    const std::string& source_;
    std::size_t position_ = 0;
};

enum class NodeKind { number, text, missing, column, unary, binary, call };

struct Node {
    NodeKind kind = NodeKind::missing;
    int height = 0;
    double number = 0.0;
    std::string text;  // 文本常量、运算符或函数名
    std::size_t column = 0;
    std::vector<std::unique_ptr<Node>> children;
};

using NodePtr = std::unique_ptr<Node>;

struct FunctionSpec {
    const char* name;
    int minimum_arguments;
    int maximum_arguments;  // -1 表示不限
};

const FunctionSpec kFunctions[] = {
    {"abs", 1, 1}, {"sqrt", 1, 1}, {"exp", 1, 1}, {"ln", 1, 1}, {"log10", 1, 1},
    {"sign", 1, 1}, {"floor", 1, 1}, {"ceil", 1, 1}, {"round", 1, 2},
    {"power", 2, 2}, {"mod", 2, 2},
    {"sin", 1, 1}, {"cos", 1, 1}, {"tan", 1, 1}, {"asin", 1, 1}, {"acos", 1, 1},
    {"atan", 1, 1}, {"pi", 0, 0},
    {"if", 3, 3}, {"ismissing", 1, 1},
    {"min", 1, -1}, {"max", 1, -1},
    {"normcdf", 1, 1}, {"norminv", 1, 1},
    {"lag", 1, 2}, {"rownum", 0, 0},
    {"movmedian", 1, 2}, {"hampel", 1, 3}, {"hampelfilter", 1, 3},
    {"concat", 1, -1}, {"upper", 1, 1}, {"lower", 1, 1}, {"trim", 1, 1},
    {"len", 1, 1}, {"left", 2, 2}, {"right", 2, 2}, {"text", 1, 1}, {"value", 1, 1},
    {"mean", 1, 1}, {"median", 1, 1}, {"stdev", 1, 1}, {"var", 1, 1}, {"sum", 1, 1},
    {"count", 1, 1}, {"range", 1, 1},
};

struct FunctionDoc {
    const char* name;
    const char* category;
    const char* signature;
    const char* description;
};

// 给界面的函数面板和自动补全用；kFunctions 里的每个函数都要在这里有一项。
const FunctionDoc kFunctionDocs[] = {
    {"abs", "数学", "abs(x)", "绝对值"},
    {"sqrt", "数学", "sqrt(x)", "平方根；x 为负时结果缺失"},
    {"exp", "数学", "exp(x)", "e 的 x 次方"},
    {"ln", "数学", "ln(x)", "自然对数；x 不大于 0 时结果缺失"},
    {"log10", "数学", "log10(x)", "以 10 为底的对数；x 不大于 0 时结果缺失"},
    {"sign", "数学", "sign(x)", "符号：正数得 1，负数得 -1，0 得 0"},
    {"floor", "数学", "floor(x)", "向下取整"},
    {"ceil", "数学", "ceil(x)", "向上取整"},
    {"round", "数学", "round(x, 位数)", "四舍五入；位数可省略，省略时取整"},
    {"power", "数学", "power(x, y)", "x 的 y 次方，也可以写 x ^ y"},
    {"mod", "数学", "mod(x, y)", "x 除以 y 的余数"},
    {"sin", "三角", "sin(x)", "正弦，x 用弧度"},
    {"cos", "三角", "cos(x)", "余弦，x 用弧度"},
    {"tan", "三角", "tan(x)", "正切，x 用弧度"},
    {"asin", "三角", "asin(x)", "反正弦，结果是弧度"},
    {"acos", "三角", "acos(x)", "反余弦，结果是弧度"},
    {"atan", "三角", "atan(x)", "反正切，结果是弧度"},
    {"pi", "三角", "pi()", "圆周率"},
    {"if", "逻辑", "if(条件, 真值, 假值)", "条件成立取真值，否则取假值"},
    {"ismissing", "逻辑", "ismissing(x)", "x 缺失得 1，否则得 0"},
    {"min", "统计", "min(x, …)", "一个参数：整列最小值；多个参数：每行取其中最小的"},
    {"max", "统计", "max(x, …)", "一个参数：整列最大值；多个参数：每行取其中最大的"},
    {"normcdf", "分布", "normcdf(z)", "标准正态分布的累积概率"},
    {"norminv", "分布", "norminv(p)", "标准正态分布的分位数，p 在 0 和 1 之间"},
    {"lag", "行", "lag(x, k)", "前面第 k 行的值；k 可省略，省略时取上一行"},
    {"rownum", "行", "rownum()", "行号，从 1 开始"},
    {"movmedian", "行", "movmedian(x, k)", "按当前行序取左右各 k 行的中位数，含本行，k 默认 3。缺测保留为空"},
    {"hampel", "行", "hampel(x, k, t)", "局部异常记 1，正常记 0。半径 k 和阈值倍数 t 默认 3，有效值少于 3 个留空"},
    {"hampelfilter", "行", "hampelfilter(x, k, t)", "用局部中位数替换 Hampel 异常值。k 和 t 默认 3，无法判定时留空"},
    {"concat", "文本", "concat(a, b, …)", "把各项连成一段文本"},
    {"upper", "文本", "upper(s)", "英文字母转大写"},
    {"lower", "文本", "lower(s)", "英文字母转小写"},
    {"trim", "文本", "trim(s)", "去掉首尾空白"},
    {"len", "文本", "len(s)", "字符数"},
    {"left", "文本", "left(s, n)", "左边 n 个字符"},
    {"right", "文本", "right(s, n)", "右边 n 个字符"},
    {"text", "文本", "text(x)", "把数值转成文本"},
    {"value", "文本", "value(s)", "把文本转成数值；转不了时结果缺失"},
    {"mean", "统计", "mean(x)", "整列均值（结果对每行相同）"},
    {"median", "统计", "median(x)", "整列中位数"},
    {"stdev", "统计", "stdev(x)", "整列样本标准差"},
    {"var", "统计", "var(x)", "整列样本方差"},
    {"sum", "统计", "sum(x)", "整列求和"},
    {"count", "统计", "count(x)", "整列非缺失值个数"},
    {"range", "统计", "range(x)", "整列极差（最大值减最小值）"},
};

const FunctionSpec* find_function(const std::string& name)
{
    for (const FunctionSpec& spec : kFunctions) {
        if (name == spec.name) {
            return &spec;
        }
    }
    return nullptr;
}

std::string canonical_function_name(const std::string& lower)
{
    if (lower == "sd" || lower == "stdev_s" || lower == "std") {
        return "stdev";
    }
    if (lower == "n") {
        return "count";
    }
    if (lower == "average" || lower == "avg") {
        return "mean";
    }
    if (lower == "ceiling") {
        return "ceil";
    }
    if (lower == "pow") {
        return "power";
    }
    return lower;
}

bool is_window_function(const std::string& name)
{
    return name == "movmedian" || name == "hampel" || name == "hampelfilter";
}

class Parser {
public:
    Parser(const DataTable& table, std::vector<Token> tokens)
        : table_(table)
        , tokens_(std::move(tokens))
    {
    }

    NodePtr run()
    {
        if (peek().kind == TokenKind::end) {
            throw SyntaxError{"请输入表达式。", 0};
        }
        NodePtr root = parse_or();
        if (peek().kind != TokenKind::end) {
            throw SyntaxError{"这里多出了内容“" + peek().text + "”，可能少了运算符。",
                              peek().offset};
        }
        return root;
    }

    bool retain_precision() const { return retain_precision_; }

private:
    const Token& peek() const { return tokens_[index_]; }
    Token take() { return tokens_[index_++]; }

    bool peek_op(const char* op) const
    {
        return peek().kind == TokenKind::op && peek().text == op;
    }

    void add_operand(Node& parent, NodePtr child) const
    {
        // 左结合的 x+x+… 没有括号，解析深度很浅，但求值和销毁仍会递归走完整棵树。
        if (child->height >= kMaxNestingDepth)
            throw SyntaxError{"表达式嵌套太深，请拆分为多个计算列。", peek().offset};
        parent.height = std::max(parent.height, child->height + 1);
        parent.children.push_back(std::move(child));
    }

    NodePtr make_binary(const std::string& op, NodePtr left, NodePtr right) const
    {
        auto node = std::make_unique<Node>();
        node->kind = NodeKind::binary;
        node->text = op;
        add_operand(*node, std::move(left));
        add_operand(*node, std::move(right));
        return node;
    }

    NodePtr make_unary(const std::string& op, NodePtr operand) const
    {
        auto node = std::make_unique<Node>();
        node->kind = NodeKind::unary;
        node->text = op;
        add_operand(*node, std::move(operand));
        return node;
    }

    NodePtr parse_or()
    {
        NodePtr left = parse_and();
        while (peek_op("or")) {
            take();
            left = make_binary("or", std::move(left), parse_and());
        }
        return left;
    }

    NodePtr parse_and()
    {
        NodePtr left = parse_not();
        while (peek_op("and")) {
            take();
            left = make_binary("and", std::move(left), parse_not());
        }
        return left;
    }

    NodePtr parse_not()
    {
        if (peek_op("not")) {
            const Token token = take();
            enter(token.offset);
            NodePtr node = make_unary("not", parse_not());
            --depth_;
            return node;
        }
        return parse_comparison();
    }

    NodePtr parse_comparison()
    {
        NodePtr left = parse_additive();
        static const char* const comparison_ops[] = {"=", "<>", "<", "<=", ">", ">="};
        for (const char* op : comparison_ops) {
            if (peek_op(op)) {
                take();
                return make_binary(op, std::move(left), parse_additive());
            }
        }
        return left;
    }

    NodePtr parse_additive()
    {
        NodePtr left = parse_multiplicative();
        while (peek_op("+") || peek_op("-")) {
            const std::string op = take().text;
            left = make_binary(op, std::move(left), parse_multiplicative());
        }
        return left;
    }

    NodePtr parse_multiplicative()
    {
        NodePtr left = parse_unary();
        while (peek_op("*") || peek_op("/")) {
            const std::string op = take().text;
            left = make_binary(op, std::move(left), parse_unary());
        }
        return left;
    }

    NodePtr parse_unary()
    {
        if (peek_op("-") || peek_op("+")) {
            const Token token = take();
            enter(token.offset);
            NodePtr operand = parse_unary();
            --depth_;
            return token.text == "-" ? make_unary("-", std::move(operand)) : std::move(operand);
        }
        return parse_power();
    }

    // 乘方右结合，且比取负优先：-2^2 = -4，2^-1 = 0.5。
    NodePtr parse_power()
    {
        NodePtr base = parse_primary();
        if (peek_op("^")) {
            const Token token = take();
            enter(token.offset);
            NodePtr exponent = parse_unary();
            --depth_;
            return make_binary("^", std::move(base), std::move(exponent));
        }
        return base;
    }

    NodePtr parse_primary()
    {
        const Token token = take();
        switch (token.kind) {
        case TokenKind::number: {
            auto node = std::make_unique<Node>();
            node->kind = NodeKind::number;
            node->number = token.number;
            return node;
        }
        case TokenKind::text: {
            auto node = std::make_unique<Node>();
            node->kind = NodeKind::text;
            node->text = token.text;
            return node;
        }
        case TokenKind::left_paren: {
            enter(token.offset);
            NodePtr inner = parse_or();
            --depth_;
            expect_right_paren(token.offset);
            return inner;
        }
        case TokenKind::quoted_name:
            return column_node(require_column(token));
        case TokenKind::name:
            if (peek().kind == TokenKind::left_paren) {
                return parse_call(token);
            }
            return parse_bare_name(token);
        case TokenKind::end:
            throw SyntaxError{"表达式不完整，后面还缺内容。", token.offset};
        default:
            throw SyntaxError{"这里不应该出现“" + token.text + "”。", token.offset};
        }
    }

    void enter(std::size_t offset)
    {
        if (++depth_ > kMaxNestingDepth) {
            throw SyntaxError{"表达式嵌套太深。", offset};
        }
    }

    void expect_right_paren(std::size_t opening_offset)
    {
        if (peek().kind != TokenKind::right_paren) {
            throw SyntaxError{"括号没有配对，缺少右括号。", opening_offset};
        }
        take();
    }

    NodePtr column_node(std::size_t column) const
    {
        auto node = std::make_unique<Node>();
        node->kind = NodeKind::column;
        node->column = column;
        return node;
    }

    std::optional<std::size_t> find_column(const std::string& name) const
    {
        const std::string wanted = trim(name);
        for (std::size_t column = 0; column < table_.columns.size(); ++column) {
            if (trim(table_.columns[column]) == wanted) {
                return column;
            }
        }
        const std::string wanted_lower = ascii_lower(wanted);
        for (std::size_t column = 0; column < table_.columns.size(); ++column) {
            if (ascii_lower(trim(table_.columns[column])) == wanted_lower) {
                return column;
            }
        }
        return std::nullopt;
    }

    std::size_t require_column(const Token& token) const
    {
        if (const auto column = find_column(token.text)) {
            return *column;
        }
        throw SyntaxError{"找不到名为“" + token.text + "”的列。", token.offset};
    }

    // C 后面跟列号，例如 C3 是第 3 列；真有一列叫 C3 时列名优先（find_column 先查）。
    std::optional<std::size_t> positional_column(const std::string& name) const
    {
        if (name.size() < 2 || (name[0] != 'C' && name[0] != 'c')) {
            return std::nullopt;
        }
        std::size_t number = 0;
        for (std::size_t index = 1; index < name.size(); ++index) {
            if (std::isdigit(static_cast<unsigned char>(name[index])) == 0 || number > 100000) {
                return std::nullopt;
            }
            number = number * 10 + static_cast<std::size_t>(name[index] - '0');
        }
        if (number == 0 || number > table_.columns.size()) {
            return std::nullopt;
        }
        return number - 1;
    }

    NodePtr parse_bare_name(const Token& token) const
    {
        if (const auto column = find_column(token.text)) {
            return column_node(*column);
        }
        if (const auto column = positional_column(token.text)) {
            return column_node(*column);
        }
        const std::string lower = ascii_lower(token.text);
        if (lower == "missing") {
            return std::make_unique<Node>();
        }
        if (lower == "true" || lower == "false") {
            auto node = std::make_unique<Node>();
            node->kind = NodeKind::number;
            node->number = lower == "true" ? 1.0 : 0.0;
            return node;
        }
        std::string message = "找不到名为“" + token.text + "”的列。";
        if (find_function(canonical_function_name(lower)) != nullptr) {
            message += "如果想用函数 " + lower + "，后面要跟括号。";
        } else {
            message += "文本要用双引号括起来，例如 \"A线\"；"
                       "含空格或符号的列名要用单引号括起来，例如 '外径 (mm)'。";
        }
        throw SyntaxError{message, token.offset};
    }

    NodePtr parse_call(const Token& name_token)
    {
        const std::string lower = ascii_lower(name_token.text);
        if (lower == "log") {
            throw SyntaxError{
                "没有 log 函数：自然对数请写 ln(x)，以 10 为底请写 log10(x)。",
                name_token.offset};
        }
        const std::string name = canonical_function_name(lower);
        const FunctionSpec* spec = find_function(name);
        if (spec == nullptr) {
            throw SyntaxError{"不认识函数“" + name_token.text + "”。", name_token.offset};
        }
        const Token opening = take();
        enter(opening.offset);
        auto node = std::make_unique<Node>();
        node->kind = NodeKind::call;
        node->text = name;
        if (peek().kind != TokenKind::right_paren) {
            add_operand(*node, parse_or());
            while (peek().kind == TokenKind::comma) {
                take();
                add_operand(*node, parse_or());
            }
        }
        --depth_;
        expect_right_paren(opening.offset);
        check_argument_count(*spec, node->children.size(), name_token.offset);
        if (is_window_function(name) || name == "round" || name == "mod")
            retain_precision_ = true;
        if (is_window_function(name)) {
            check_window_arguments(*node, name_token.offset);
        }
        if (name == "lag" && node->children.size() == 2) {
            const Node& shift = *node->children[1];
            if (shift.kind != NodeKind::number || shift.number < 0.0
                || shift.number != std::floor(shift.number)) {
                throw SyntaxError{"lag 的第二个参数必须是不小于 0 的整数，例如 lag(x, 2)。",
                                  name_token.offset};
            }
        }
        return node;
    }

    static void check_window_arguments(const Node& node, std::size_t offset)
    {
        if (node.children.size() > 1) {
            const auto& radius = *node.children[1];
            if (radius.kind != NodeKind::number || radius.number < 1.0
                || radius.number > detail::kMaxWindowRadius || radius.number != std::floor(radius.number)) {
                throw SyntaxError{node.text + " 的窗口半径须为 1 到 "
                                      + std::to_string(detail::kMaxWindowRadius) + " 的整数常量。",
                                  offset};
            }
        }
        if (node.children.size() > 2) {
            const auto& threshold = *node.children[2];
            if (threshold.kind != NodeKind::number || !(threshold.number > 0.0)
                || !std::isfinite(threshold.number)) {
                throw SyntaxError{node.text + " 的阈值倍数须为正数常量。", offset};
            }
        }
    }

    void check_argument_count(
        const FunctionSpec& spec, std::size_t given, std::size_t offset) const
    {
        const int count = static_cast<int>(given);
        const bool too_few = count < spec.minimum_arguments;
        const bool too_many = spec.maximum_arguments >= 0 && count > spec.maximum_arguments;
        if (!too_few && !too_many) {
            return;
        }
        std::string expected;
        if (spec.maximum_arguments < 0) {
            expected = "至少 " + std::to_string(spec.minimum_arguments) + " 个";
        } else if (spec.minimum_arguments == spec.maximum_arguments) {
            expected = std::to_string(spec.minimum_arguments) + " 个";
        } else {
            expected = std::to_string(spec.minimum_arguments) + " 到 "
                + std::to_string(spec.maximum_arguments) + " 个";
        }
        throw SyntaxError{
            std::string("函数 ") + spec.name + " 需要 " + expected + "参数，这里给了 "
                + std::to_string(count) + " 个。",
            offset};
    }

    const DataTable& table_;
    std::vector<Token> tokens_;
    std::size_t index_ = 0;
    int depth_ = 0;
    bool retain_precision_ = false;
};

enum class Truth { no, yes, unknown };

std::string roundtrip_number(double value);

class Evaluator {
public:
    Evaluator(const DataTable& table, const std::vector<std::size_t>& excluded_rows, bool precise)
        : retain_precision_(precise)
        , table_(table)
        , row_count_(table.rows.size())
        , included_(table.rows.size(), true)
    {
        for (const std::size_t row : excluded_rows) {
            if (row < row_count_) {
                included_[row] = false;
            }
        }
    }

    Column evaluate(const Node& node)
    {
        switch (node.kind) {
        case NodeKind::number:
            return Column(row_count_, Value::of_number(node.number));
        case NodeKind::text:
            return Column(row_count_, Value::of_text(node.text));
        case NodeKind::missing:
            return Column(row_count_);
        case NodeKind::column:
            return read_column(node.column);
        case NodeKind::unary:
            return evaluate_unary(node);
        case NodeKind::binary:
            return evaluate_binary(node);
        case NodeKind::call:
            return evaluate_call(node);
        }
        return Column(row_count_);
    }

    std::size_t text_operand_count() const { return text_operand_count_; }

private:
    const bool retain_precision_;

    Column read_column(std::size_t column) const
    {
        Column values(row_count_);
        for (std::size_t row = 0; row < row_count_; ++row) {
            const auto& cells = table_.rows[row];
            if (column >= cells.size() || is_missing_cell(cells[column])) {
                continue;
            }
            double number = 0.0;
            values[row] = parse_finite_number(cells[column], number)
                ? Value::of_number(number)
                : Value::of_text(trim(cells[column]));
        }
        return values;
    }

    bool number_of(const Value& value, double& number)
    {
        if (value.kind == ValueKind::number) {
            number = value.number;
            return true;
        }
        if (value.kind == ValueKind::text) {
            ++text_operand_count_;
        }
        return false;
    }

    Truth truth_of(const Value& value)
    {
        double number = 0.0;
        if (!number_of(value, number)) {
            return Truth::unknown;
        }
        return number != 0.0 ? Truth::yes : Truth::no;
    }

    static Value from_truth(Truth truth)
    {
        return truth == Truth::unknown ? Value{} : Value::of_bool(truth == Truth::yes);
    }

    template <typename Function>
    Column map_numbers(Column values, Function function)
    {
        for (Value& value : values) {
            double number = 0.0;
            value = number_of(value, number) ? Value::of_number(function(number)) : Value{};
        }
        return values;
    }

    template <typename Function>
    Column zip_numbers(Column left, const Column& right, Function function)
    {
        for (std::size_t row = 0; row < row_count_; ++row) {
            double first = 0.0;
            double second = 0.0;
            // 两个操作数都要检查，文本操作数才能都计数。
            const bool first_ok = number_of(left[row], first);
            const bool second_ok = number_of(right[row], second);
            left[row] = first_ok && second_ok ? Value::of_number(function(first, second)) : Value{};
        }
        return left;
    }

    Column evaluate_unary(const Node& node)
    {
        Column operand = evaluate(*node.children[0]);
        if (node.text == "-") {
            return map_numbers(std::move(operand), [](double value) { return -value; });
        }
        for (Value& value : operand) {
            const Truth truth = truth_of(value);
            value = truth == Truth::unknown ? Value{} : Value::of_bool(truth == Truth::no);
        }
        return operand;
    }

    Column evaluate_binary(const Node& node)
    {
        Column left = evaluate(*node.children[0]);
        const Column right = evaluate(*node.children[1]);
        const std::string& op = node.text;
        if (op == "and" || op == "or") {
            const bool is_and = op == "and";
            for (std::size_t row = 0; row < row_count_; ++row) {
                left[row] = from_truth(combine(is_and, truth_of(left[row]), truth_of(right[row])));
            }
            return left;
        }
        if (op == "+") {
            for (std::size_t row = 0; row < row_count_; ++row) {
                left[row] = add(left[row], right[row]);
            }
            return left;
        }
        if (op == "-") {
            return zip_numbers(std::move(left), right, [](double a, double b) { return a - b; });
        }
        if (op == "*") {
            return zip_numbers(std::move(left), right, [](double a, double b) { return a * b; });
        }
        if (op == "/") {
            return zip_numbers(std::move(left), right, [](double a, double b) { return a / b; });
        }
        if (op == "^") {
            return zip_numbers(std::move(left), right,
                               [](double a, double b) { return std::pow(a, b); });
        }
        for (std::size_t row = 0; row < row_count_; ++row) {
            left[row] = compare(op, left[row], right[row]);
        }
        return left;
    }

    // 三值逻辑：一边已经能决定结果时，另一边缺失不影响（假 and 缺失 = 假）。
    static Truth combine(bool is_and, Truth left, Truth right)
    {
        const Truth decisive = is_and ? Truth::no : Truth::yes;
        if (left == decisive || right == decisive) {
            return decisive;
        }
        if (left == Truth::unknown || right == Truth::unknown) {
            return Truth::unknown;
        }
        return is_and ? Truth::yes : Truth::no;
    }

    Value add(const Value& left, const Value& right)
    {
        if (left.kind == ValueKind::text && right.kind == ValueKind::text) {
            return Value::of_text(left.text + right.text);
        }
        double first = 0.0;
        double second = 0.0;
        const bool first_ok = number_of(left, first);
        const bool second_ok = number_of(right, second);
        return first_ok && second_ok ? Value::of_number(first + second) : Value{};
    }

    static bool ordered(const std::string& op, int sign)
    {
        if (op == "=") {
            return sign == 0;
        }
        if (op == "<>") {
            return sign != 0;
        }
        if (op == "<") {
            return sign < 0;
        }
        if (op == "<=") {
            return sign <= 0;
        }
        if (op == ">") {
            return sign > 0;
        }
        return sign >= 0;
    }

    static Value compare(const std::string& op, const Value& left, const Value& right)
    {
        if (left.kind == ValueKind::missing || right.kind == ValueKind::missing) {
            return {};
        }
        if (left.kind == ValueKind::number && right.kind == ValueKind::number) {
            const int sign = left.number < right.number ? -1 : (left.number > right.number ? 1 : 0);
            return Value::of_bool(ordered(op, sign));
        }
        if (left.kind == ValueKind::text && right.kind == ValueKind::text) {
            const int raw = trim(left.text).compare(trim(right.text));
            return Value::of_bool(ordered(op, raw < 0 ? -1 : (raw > 0 ? 1 : 0)));
        }
        // 一边是数值、一边是文本：文本能读成数值就按数值比（例如 班次 = "1"），
        // 否则只有“等于 / 不等于”有意义。
        const Value& number_side = left.kind == ValueKind::number ? left : right;
        const Value& text_side = left.kind == ValueKind::number ? right : left;
        double parsed = 0.0;
        if (parse_finite_number(text_side.text, parsed)) {
            const double first = left.kind == ValueKind::number ? number_side.number : parsed;
            const double second = left.kind == ValueKind::number ? parsed : number_side.number;
            const int sign = first < second ? -1 : (first > second ? 1 : 0);
            return Value::of_bool(ordered(op, sign));
        }
        if (op == "=") {
            return Value::of_bool(false);
        }
        if (op == "<>") {
            return Value::of_bool(true);
        }
        return {};
    }

    std::string text_of(const Value& value) const
    {
        if (value.kind != ValueKind::number)
            return value.text;
        return retain_precision_ ? roundtrip_number(value.number) : format_number(value.number);
    }

    std::vector<double> included_numbers(const Column& values) const
    {
        std::vector<double> numbers;
        numbers.reserve(row_count_);
        for (std::size_t row = 0; row < row_count_; ++row) {
            if (included_[row] && values[row].kind == ValueKind::number) {
                numbers.push_back(values[row].number);
            }
        }
        return numbers;
    }

    static Value sample_spread(const std::vector<double>& numbers,
                               const statistics::detail::CenteredScale& scale, bool variance)
    {
        if (numbers.size() < 2) {
            return {};
        }
        statistics::detail::CompensatedSum squares;
        for (const double number : numbers) {
            const auto difference = scale.deviation(number);
            squares.add(difference * difference);
        }
        const auto scaled_variance = squares.value() / (numbers.size() - 1);
        // 先开方再还原量纲，标准差可能有限而方差已经超出 double 的范围。
        return Value::of_number(statistics::detail::restore_moment(
            variance ? scaled_variance : std::sqrt(scaled_variance),
            variance ? 2 * scale.exponent() : scale.exponent()));
    }

    static Value aggregate(const std::string& name, std::vector<double> numbers)
    {
        if (name == "count") {
            return Value::of_number(static_cast<double>(numbers.size()));
        }
        if (numbers.empty()) {
            return {};
        }
        if (name == "median") {
            return Value::of_number(detail::sample_median(numbers));
        }
        const auto [smallest, largest] = std::minmax_element(numbers.begin(), numbers.end());
        if (name == "min" || name == "max") {
            return Value::of_number(name == "min" ? *smallest : *largest);
        }
        if (name == "range") {
            return Value::of_number(*largest - *smallest);
        }
        const statistics::detail::CenteredScale scale(numbers, *smallest, *largest);
        if (name == "mean" || name == "sum") {
            return Value::of_number(name == "mean" ? scale.mean() : scale.sum());
        }
        return sample_spread(numbers, scale, name == "var");
    }

    Column evaluate_window(const Node& node, const Column& values) const
    {
        const auto radius = node.children.size() > 1
            ? static_cast<std::size_t>(node.children[1]->number) : 3;
        const auto threshold = node.children.size() > 2 ? node.children[2]->number : 3.0;
        const bool median_only = node.text == "movmedian";
        const bool flags = node.text == "hampel";
        auto reference = [&](std::size_t row) {
            return included_[row] && values[row].kind == ValueKind::number;
        };
        Column result(row_count_);
        detail::RollingMedian window(radius);
        std::size_t next = 0;
        for (std::size_t row = 0; row < row_count_; ++row) {
            if (row > radius && reference(row - radius - 1)) {
                window.remove(values[row - radius - 1].number);
            }
            while (next < row_count_ && next <= row + radius) {
                if (reference(next)) {
                    window.add(values[next].number);
                }
                ++next;
            }
            // 保留采样的行位置，缺测不插值。少于三个参考值不作异常判定。
            if (values[row].kind != ValueKind::number || window.size() < (median_only ? 1u : 3u)) {
                continue;
            }
            if (median_only) {
                result[row] = Value::of_number(window.median());
                continue;
            }
            const double value = values[row].number;
            const bool spike = window.is_spike(value, threshold);
            result[row] = flags ? Value::of_bool(spike)
                                : Value::of_number(spike ? window.median() : value);
        }
        return result;
    }

    Column evaluate_call(const Node& node)
    {
        const std::string& name = node.text;
        const std::size_t argument_count = node.children.size();
        if (name == "pi") {
            return Column(row_count_, Value::of_number(kPi));
        }
        if (name == "rownum") {
            Column rows(row_count_);
            for (std::size_t row = 0; row < row_count_; ++row) {
                rows[row] = Value::of_number(static_cast<double>(row + 1));
            }
            return rows;
        }
        if (name == "if") {
            return evaluate_if(node);
        }
        if (name == "concat") {
            return evaluate_concat(node);
        }
        if ((name == "min" || name == "max") && argument_count >= 2) {
            return evaluate_row_extreme(node, name == "min");
        }

        Column first = evaluate(*node.children[0]);
        if (is_window_function(name)) {
            return evaluate_window(node, first);
        }
        if (name == "mean" || name == "median" || name == "stdev" || name == "var"
            || name == "sum" || name == "count" || name == "range"
            || name == "min" || name == "max") {
            return Column(row_count_, aggregate(name, included_numbers(first)));
        }
        if (name == "ismissing") {
            for (Value& value : first) {
                value = Value::of_bool(value.kind == ValueKind::missing);
            }
            return first;
        }
        if (name == "lag") {
            const double count = argument_count == 2 ? node.children[1]->number : 1.0;
            Column shifted(row_count_);
            if (count >= static_cast<double>(row_count_)) {
                return shifted;
            }
            const auto shift = static_cast<std::size_t>(count);
            for (std::size_t row = shift; row < row_count_; ++row) {
                shifted[row] = first[row - shift];
            }
            return shifted;
        }
        if (name == "upper" || name == "lower" || name == "trim" || name == "len"
            || name == "text" || name == "value") {
            return evaluate_text_function(name, std::move(first));
        }
        if (name == "left" || name == "right") {
            return evaluate_substring(name == "left", std::move(first),
                                      evaluate(*node.children[1]));
        }
        if (name == "round") {
            if (argument_count == 1) {
                return map_numbers(std::move(first), [](double x) { return std::round(x); });
            }
            return zip_numbers(std::move(first), evaluate(*node.children[1]), detail::round_decimal);
        }
        if (name == "power") {
            return zip_numbers(std::move(first), evaluate(*node.children[1]),
                               [](double x, double y) { return std::pow(x, y); });
        }
        if (name == "mod") {
            return zip_numbers(std::move(first), evaluate(*node.children[1]), detail::worksheet_mod);
        }
        return map_numbers(std::move(first), unary_function(name));
    }

    static double (*unary_function(const std::string& name))(double)
    {
        if (name == "abs") {
            return [](double x) { return std::fabs(x); };
        }
        if (name == "sqrt") {
            return [](double x) { return std::sqrt(x); };
        }
        if (name == "exp") {
            return [](double x) { return std::exp(x); };
        }
        if (name == "ln") {
            return [](double x) { return std::log(x); };
        }
        if (name == "log10") {
            return [](double x) { return std::log10(x); };
        }
        if (name == "sign") {
            return [](double x) { return x > 0.0 ? 1.0 : (x < 0.0 ? -1.0 : 0.0); };
        }
        if (name == "floor") {
            return [](double x) { return std::floor(x); };
        }
        if (name == "ceil") {
            return [](double x) { return std::ceil(x); };
        }
        if (name == "sin") {
            return [](double x) { return std::sin(x); };
        }
        if (name == "cos") {
            return [](double x) { return std::cos(x); };
        }
        if (name == "tan") {
            return [](double x) { return std::tan(x); };
        }
        if (name == "asin") {
            return [](double x) { return std::asin(x); };
        }
        if (name == "acos") {
            return [](double x) { return std::acos(x); };
        }
        if (name == "atan") {
            return [](double x) { return std::atan(x); };
        }
        if (name == "normcdf") {
            return [](double x) { return statistics::standard_normal_cdf(x); };
        }
        // norminv：概率必须严格在 0 和 1 之间，否则缺失。
        return [](double p) {
            return p > 0.0 && p < 1.0 ? statistics::standard_normal_quantile(p)
                                      : std::nan("");
        };
    }

    Column evaluate_if(const Node& node)
    {
        Column condition = evaluate(*node.children[0]);
        const Column when_true = evaluate(*node.children[1]);
        const Column when_false = evaluate(*node.children[2]);
        for (std::size_t row = 0; row < row_count_; ++row) {
            const Truth truth = truth_of(condition[row]);
            condition[row] = truth == Truth::unknown
                ? Value{}
                : (truth == Truth::yes ? when_true[row] : when_false[row]);
        }
        return condition;
    }

    // 缺失值当作空文本参与连接；全部缺失时结果缺失。
    Column evaluate_concat(const Node& node)
    {
        std::vector<std::string> joined(row_count_);
        std::vector<bool> any(row_count_, false);
        for (const NodePtr& child : node.children) {
            const Column part = evaluate(*child);
            for (std::size_t row = 0; row < row_count_; ++row) {
                if (part[row].kind != ValueKind::missing) {
                    joined[row] += text_of(part[row]);
                    any[row] = true;
                }
            }
        }
        Column result(row_count_);
        for (std::size_t row = 0; row < row_count_; ++row) {
            if (any[row]) {
                result[row] = Value::of_text(std::move(joined[row]));
            }
        }
        return result;
    }

    Column evaluate_row_extreme(const Node& node, bool smallest)
    {
        Column result = evaluate(*node.children[0]);
        for (std::size_t index = 1; index < node.children.size(); ++index) {
            result = zip_numbers(std::move(result), evaluate(*node.children[index]),
                                 [smallest](double a, double b) {
                                     return smallest ? std::min(a, b) : std::max(a, b);
                                 });
        }
        return result;
    }

    Column evaluate_text_function(const std::string& name, Column values) const
    {
        for (Value& value : values) {
            if (value.kind == ValueKind::missing) {
                continue;
            }
            const std::string text = text_of(value);
            if (name == "upper") {
                value = Value::of_text(ascii_upper(text));
            } else if (name == "lower") {
                value = Value::of_text(ascii_lower(text));
            } else if (name == "trim") {
                value = Value::of_text(trim(text));
            } else if (name == "text") {
                value = Value::of_text(text);
            } else if (name == "len") {
                value = Value::of_number(static_cast<double>(utf8_boundaries(text).size() - 1));
            } else {
                double number = 0.0;
                value = parse_finite_number(text, number) ? Value::of_number(number) : Value{};
            }
        }
        return values;
    }

    Column evaluate_substring(bool from_left, Column values, const Column& lengths)
    {
        for (std::size_t row = 0; row < row_count_; ++row) {
            double wanted = 0.0;
            if (values[row].kind == ValueKind::missing || !number_of(lengths[row], wanted)) {
                values[row] = Value{};
                continue;
            }
            const std::string text = text_of(values[row]);
            const std::vector<std::size_t> boundaries = utf8_boundaries(text);
            const std::size_t length = boundaries.size() - 1;
            const auto take = static_cast<std::size_t>(
                std::clamp(wanted, 0.0, static_cast<double>(length)));
            values[row] = Value::of_text(
                from_left ? text.substr(0, boundaries[take])
                          : text.substr(boundaries[length - take]));
        }
        return values;
    }

    const DataTable& table_;
    std::size_t row_count_ = 0;
    std::vector<bool> included_;
    std::size_t text_operand_count_ = 0;
};

struct Evaluation {
    bool ok = false;
    bool retain_precision = false;
    std::string error;
    Column values;
    std::size_t text_operand_count = 0;
};

Evaluation evaluate_all(
    const DataTable& table,
    const std::string& expression,
    const std::vector<std::size_t>& excluded_rows)
{
    Evaluation evaluation;
    try {
        Parser parser(table, Tokenizer(expression).run());
        const NodePtr root = parser.run();
        evaluation.retain_precision = parser.retain_precision();
        Evaluator evaluator(table, excluded_rows, evaluation.retain_precision);
        evaluation.values = evaluator.evaluate(*root);
        evaluation.text_operand_count = evaluator.text_operand_count();
        evaluation.ok = true;
    } catch (const SyntaxError& error) {
        evaluation.error = error.message;
        if (!trim(expression).empty()) {
            evaluation.error += "（第 "
                + std::to_string(character_index(expression, error.offset)) + " 个字符附近）";
        }
    }
    return evaluation;
}

// A filtered series may become the next analysis input. Do not round distinct
// sensor readings to a common 12-digit display value when writing it back.
std::string roundtrip_number(double value)
{
    if (value == 0.0) {
        return "0";
    }
    char buffer[40];
    const auto result = value == std::trunc(value) && std::abs(value) < 1.0e15
        ? std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, 0)
        : std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

}  // namespace

std::string format_number(double value)
{
    if (!std::isfinite(value)) {
        return {};
    }
    char buffer[40];
    // 整数原样写出（序列号、时间戳这类长整数不能变成科学计数法）；
    // 其余取 12 位有效数字，这样 10.2 - 10 写出来是 0.2 而不是 0.199999999999999。
    if (value == std::trunc(value) || std::abs(value) >= 1.0e12)
        return roundtrip_number(value);
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general, 12);
    return std::string(buffer, result.ptr);
}

ExpressionResult evaluate_expression(
    const DataTable& table,
    const std::string& expression,
    const std::vector<std::size_t>& excluded_rows)
{
    ExpressionResult result;
    Evaluation evaluation = evaluate_all(table, expression, excluded_rows);
    if (!evaluation.ok) {
        result.error = std::move(evaluation.error);
        return result;
    }
    result.ok = true;
    result.text_operand_count = evaluation.text_operand_count;
    result.cells.reserve(evaluation.values.size());
    for (Value& value : evaluation.values) {
        switch (value.kind) {
        case ValueKind::missing:
            ++result.missing_count;
            result.cells.emplace_back();
            break;
        case ValueKind::number:
            result.cells.push_back(evaluation.retain_precision
                ? roundtrip_number(value.number) : format_number(value.number));
            break;
        case ValueKind::text:
            result.numeric = false;
            result.cells.push_back(std::move(value.text));
            break;
        }
    }
    return result;
}

ConditionResult evaluate_condition(
    const DataTable& table,
    const std::string& expression,
    const std::vector<std::size_t>& excluded_rows)
{
    ConditionResult result;
    const Evaluation evaluation = evaluate_all(table, expression, excluded_rows);
    if (!evaluation.ok) {
        result.error = evaluation.error;
        return result;
    }
    for (std::size_t row = 0; row < evaluation.values.size(); ++row) {
        const Value& value = evaluation.values[row];
        if (value.kind == ValueKind::text) {
            result.error = "条件的结果必须是真或假，例如 直径 > 10；"
                           "当前表达式得到的是文本“" + value.text + "”。";
            return result;
        }
        if (value.kind == ValueKind::missing) {
            ++result.undetermined_count;
        } else if (value.number != 0.0) {
            result.matching_rows.push_back(row);
        }
    }
    result.ok = true;
    return result;
}

const std::vector<ExpressionFunctionInfo>& expression_functions()
{
    static const std::vector<ExpressionFunctionInfo> functions = [] {
        std::vector<ExpressionFunctionInfo> list;
        for (const FunctionSpec& spec : kFunctions) {
            ExpressionFunctionInfo info;
            info.name = spec.name;
            info.minimum_arguments = spec.minimum_arguments;
            info.maximum_arguments = spec.maximum_arguments;
            for (const FunctionDoc& doc : kFunctionDocs) {
                if (info.name == doc.name) {
                    info.category = doc.category;
                    info.signature = doc.signature;
                    info.description = doc.description;
                    break;
                }
            }
            list.push_back(std::move(info));
        }
        return list;
    }();
    return functions;
}

}  // namespace datalab::domain::data_ops
