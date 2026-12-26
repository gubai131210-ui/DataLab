#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>

namespace datalab::domain::data_ops::detail {

// 十进制位运算使用能还原原 double 的最短十进制表示。避免 1.005 * 100
// 的二进制误差跨过舍入边界，也避免大数乘比例因子溢出。
struct DecimalMagnitude {
    std::uint64_t units = 0;
    int exponent = 0;
};

inline DecimalMagnitude decimal_magnitude(double value)
{
    static_assert(std::numeric_limits<double>::max_digits10 <= 17);
    char text[40];
    const auto end = std::to_chars(text, text + sizeof(text), std::abs(value),
                                   std::chars_format::scientific).ptr;
    const auto e = std::find(text, end, 'e');
    DecimalMagnitude number;
    for (auto p = text; p != e; ++p) {
        if (*p != '.')
            number.units = number.units * 10 + (*p - '0');
    }
    const auto sign = e + 1;
    std::from_chars(sign + (*sign == '+'), end, number.exponent);
    if (e - text > 1)
        number.exponent -= static_cast<int>(e - text - 2);
    return number;
}

inline double decimal_digits(char* text, char* p, char* limit, int exponent)
{
    *p++ = 'e';
    const auto end = std::to_chars(p, limit, exponent).ptr;
    double value = 0;
    const auto result = std::from_chars(text, end, value);
    return result.ec == std::errc{} ? value : std::numeric_limits<double>::quiet_NaN();
}

inline double decimal_value(std::uint64_t units, int exponent)
{
    if (!units)
        return 0;
    char text[40];
    const auto p = std::to_chars(text, text + 20, units).ptr;
    return decimal_digits(text, p, text + sizeof(text), exponent);
}

// 异号且相差多个数量级时，直接做 x+y 会把已舍入的除数误差带入结果。
// 此分支满足 b > a，先按十进制借位相减，最后只舍入一次。
inline double decimal_difference(DecimalMagnitude b, DecimalMagnitude a)
{
    // double 最多 17 位有效数字，十进制指数跨越 -324 至 308。
    char text[680];
    auto end = std::to_chars(text, text + 20, b.units).ptr;
    end = std::fill_n(end, b.exponent - a.exponent, '0');
    auto p = end;
    while (a.units) {
        const int digit = *--p - '0' - static_cast<int>(a.units % 10);
        *p = static_cast<char>('0' + (digit < 0 ? digit + 10 : digit));
        a.units = a.units / 10 + (digit < 0);
    }
    return decimal_digits(text, end, text + sizeof(text), a.exponent);
}

inline double round_decimal(double value, double digits)
{
    const int places = static_cast<int>(std::clamp(std::round(digits), -15.0, 15.0));
    if (places == 0)
        return std::round(value);
    if (value == 0.0 || (places > 0 && value == std::trunc(value)))
        return value;
    const auto number = decimal_magnitude(value);
    const int discard = -places - number.exponent;
    if (discard <= 0)
        return value;
    if (discard > 17)
        return 0.0;
    std::uint64_t step = 1;
    for (int i = 0; i < discard; ++i)
        step *= 10;
    const auto rounded = (number.units + step / 2) / step;
    return std::copysign(decimal_value(rounded, -places), value);
}

inline double worksheet_mod(double x, double y)
{
    if (y == 0.0)
        return std::numeric_limits<double>::quiet_NaN();
    if (x == 0.0)
        return 0.0;
    const bool adjust = std::signbit(x) != std::signbit(y);
    if (x == std::trunc(x) && y == std::trunc(y)) {
        // 整数保留实际可表示的值，避免先求商再相减丢掉余数。
        const auto remainder = std::fmod(x, y);
        return adjust && remainder != 0 ? remainder + y : remainder;
    }

    // 对齐小数单位，确保 0.3 除以 0.1 的余数为 0。每次只放大一个十进制位。
    auto a = decimal_magnitude(x);
    auto b = decimal_magnitude(y);
    while (b.exponent > a.exponent) {
        if (b.units > 100000000000000000ULL)
            return adjust ? std::copysign(decimal_difference(b, a), y) : x;
        b.units *= 10;
        --b.exponent;
    }
    auto remainder = a.units % b.units;
    while (remainder && a.exponent > b.exponent) {
        remainder = (remainder * 10) % b.units;
        --a.exponent;
    }
    if (adjust && remainder)
        remainder = b.units - remainder;
    return std::copysign(decimal_value(remainder, b.exponent), y);
}

}  // namespace datalab::domain::data_ops::detail
