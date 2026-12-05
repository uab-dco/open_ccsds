// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_WIDE_INT_HPP
#define CCSDS122X1B1_CORE_WIDE_INT_HPP

// Hardware-ready core (C++17). A signed integer of 128 bits, the only arithmetic type beyond 64
// bits. The exact scaled variances and covariance of equation 36
// reach about 2^104 and the sums of equation 86 about 2^79, more than the
// 64-bit helpers of annex G can hold.
//
// Representation: two's complement in two 64-bit words. Arithmetic is modular: a result that does
// not fit 128 bits is reduced modulo 2^128, as in a 128-bit adder or multiplier; the caller proves
// that its own results fit. Nothing here depends on the endianness or on a 128-bit type of the
// compiler. The only contract violations are a zero divisor and a shift count outside 0 to 127.

#include <ccsds122x1b1/core/contracts.hpp>

#include <cassert>
#include <cstdint>

namespace ccsds122x1 {

/// A 128-bit two's complement integer: value = high * 2^64 + low, with high read as signed.
struct Wide {
    std::uint64_t high = 0;
    std::uint64_t low = 0;

    /// Zero.
    constexpr Wide() noexcept = default;

    /// @param[in] high_word the upper 64 bits.
    /// @param[in] low_word the lower 64 bits.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two words of a value
    constexpr Wide(std::uint64_t high_word, std::uint64_t low_word) noexcept
        : high(high_word), low(low_word) {}
};

/// Largest shift count of the shifts of Wide.
inline constexpr unsigned kWideMaxShift = 127U;

namespace internal {

inline constexpr std::uint64_t kAllOnes = ~std::uint64_t{0};
inline constexpr std::uint64_t kLow32 = 0xFFFFFFFFU;
inline constexpr unsigned kHalfBits = 64U;

/// @param[in] a a word.
/// @return whether the sign bit is set.
[[nodiscard]] constexpr bool is_negative_word(std::uint64_t a) noexcept {
    return (a >> (kHalfBits - 1U)) != 0U;
}

/// @param[in] a a word read as signed.
/// @param[in] count 0 to 63.
/// @return the word shifted right by count bits, the sign bit copied in (floor of a / 2^count).
[[nodiscard]] constexpr std::uint64_t arithmetic_shift_word(std::uint64_t a,
                                                            unsigned count) noexcept {
    assert_precondition(count < kHalfBits);
    const std::uint64_t fill = is_negative_word(a) ? ~(kAllOnes >> count) : 0U;
    return (a >> count) | fill;
}

/// Asserts that a divisor of an unsigned division is a magnitude of a signed value.
///
/// @param[in] divisor the divisor; must be 1 to 2^127.
constexpr void assert_magnitude_divisor([[maybe_unused]] const Wide &divisor) noexcept {
    assert(divisor.high != 0U || divisor.low != 0U);
    assert(divisor.high <= (std::uint64_t{1} << (kHalfBits - 1U)));
}

/// Asserts a shift count.
///
/// @param[in] count the count.
/// @param[in] smallest the smallest count allowed.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a count and its smallest value
constexpr void assert_shift_count([[maybe_unused]] unsigned count,
                                  [[maybe_unused]] unsigned smallest) noexcept {
    assert(count >= smallest && count <= kWideMaxShift);
}

/// @param[in] a a value read as unsigned.
/// @param[in] b a value read as unsigned.
/// @return whether a < b.
[[nodiscard]] constexpr bool less_unsigned(const Wide &a, const Wide &b) noexcept {
    return a.high < b.high || (a.high == b.high && a.low < b.low);
}

/// @param[in] a a value.
/// @param[in] b a value.
/// @return a + b modulo 2^128.
[[nodiscard]] constexpr Wide add_modular(const Wide &a, const Wide &b) noexcept {
    const std::uint64_t low = a.low + b.low;
    const std::uint64_t carry = low < a.low ? 1U : 0U;
    return Wide{a.high + b.high + carry, low};
}

/// @param[in] a a value.
/// @param[in] b a value.
/// @return a - b modulo 2^128.
[[nodiscard]] constexpr Wide subtract_modular(const Wide &a, const Wide &b) noexcept {
    const std::uint64_t borrow = a.low < b.low ? 1U : 0U;
    return Wide{a.high - b.high - borrow, a.low - b.low};
}

/// @param[in] a a value read as unsigned.
/// @param[in] count 0 to 127.
/// @return a shifted left, zeros coming in.
[[nodiscard]] constexpr Wide shift_left_unsigned(const Wide &a, unsigned count) noexcept {
    assert_shift_count(count, 0U);
    if (count == 0U) {
        return a;
    }
    if (count < kHalfBits) {
        return Wide{(a.high << count) | (a.low >> (kHalfBits - count)), a.low << count};
    }
    return Wide{a.low << (count - kHalfBits), 0U};
}

/// @param[in] a a value read as unsigned.
/// @param[in] count 0 to 127.
/// @return a shifted right, zeros coming in.
[[nodiscard]] constexpr Wide shift_right_unsigned(const Wide &a, unsigned count) noexcept {
    assert_shift_count(count, 1U);
    if (count < kHalfBits) {
        return Wide{a.high >> count, (a.low >> count) | (a.high << (kHalfBits - count))};
    }
    return Wide{0U, a.high >> (count - kHalfBits)};
}

/// The product of two words as 128 bits, by four products of 32 bits.
///
/// @param[in] a a word read as unsigned.
/// @param[in] b a word read as unsigned.
/// @return a * b, exact.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): both are factors
[[nodiscard]] constexpr Wide multiply_words(std::uint64_t a, std::uint64_t b) noexcept {
    const std::uint64_t a_low = a & kLow32;
    const std::uint64_t a_high = a >> 32U;
    const std::uint64_t b_low = b & kLow32;
    const std::uint64_t b_high = b >> 32U;
    const std::uint64_t low_low = a_low * b_low;
    const std::uint64_t low_high = a_low * b_high;
    const std::uint64_t high_low = a_high * b_low;
    const std::uint64_t high_high = a_high * b_high;
    const std::uint64_t middle = (low_low >> 32U) + (low_high & kLow32) + (high_low & kLow32);
    return Wide{high_high + (low_high >> 32U) + (high_low >> 32U) + (middle >> 32U),
                (low_low & kLow32) | (middle << 32U)};
}

/// Division of unsigned values, one quotient bit per step.
///
/// @param[in] numerator a value read as unsigned.
/// @param[in] divisor a value read as unsigned, 1 to 2^127 (a magnitude of a signed value, so
///            that the remainder, below the divisor, never loses a bit when it is shifted).
/// @param[out] remainder numerator - quotient * divisor, below the divisor.
/// @return floor(numerator / divisor).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): numerator and divisor
[[nodiscard]] constexpr Wide divide_unsigned(const Wide &numerator, const Wide &divisor,
                                             Wide &remainder) noexcept {
    assert_magnitude_divisor(divisor);
    Wide quotient{};
    Wide rest{};
    for (unsigned bit = 128U; bit > 0U; --bit) {
        const unsigned at = bit - 1U;
        const std::uint64_t source = at >= kHalfBits ? numerator.high : numerator.low;
        const std::uint64_t next_bit = (source >> (at % kHalfBits)) & 1U;
        rest = shift_left_unsigned(rest, 1U);
        rest.low |= next_bit;
        if (!less_unsigned(rest, divisor)) { // rest < 2^127 before the shift: nothing is lost
            rest = subtract_modular(rest, divisor);
            quotient = add_modular(quotient, shift_left_unsigned(Wide{0U, 1U}, at));
        }
    }
    remainder = rest;
    return quotient;
}

} // namespace internal

/// @param[in] value a signed 64-bit integer.
/// @return the same value as a Wide.
[[nodiscard]] constexpr Wide wide_from_int64(std::int64_t value) noexcept {
    const auto bits = static_cast<std::uint64_t>(value);
    return Wide{internal::is_negative_word(bits) ? internal::kAllOnes : 0U, bits};
}

/// @param[in] a a value.
/// @return whether a < 0.
[[nodiscard]] constexpr bool wide_is_negative(const Wide &a) noexcept {
    return internal::is_negative_word(a.high);
}

/// @param[in] a a value.
/// @param[in] b a value.
/// @return whether a = b.
[[nodiscard]] constexpr bool wide_equal(const Wide &a, const Wide &b) noexcept {
    return a.high == b.high && a.low == b.low;
}

/// @param[in] a a value.
/// @param[in] b a value.
/// @return whether a < b, both read as signed.
[[nodiscard]] constexpr bool wide_less(const Wide &a, const Wide &b) noexcept {
    if (wide_is_negative(a) != wide_is_negative(b)) {
        return wide_is_negative(a);
    }
    return internal::less_unsigned(a, b);
}

/// @param[in] a a value.
/// @return whether the value fits a signed 64-bit integer.
[[nodiscard]] constexpr bool wide_fits_int64(const Wide &a) noexcept {
    return a.high == (internal::is_negative_word(a.low) ? internal::kAllOnes : 0U);
}

/// @param[in] a a value that fits a signed 64-bit integer (wide_fits_int64).
/// @return the value.
[[nodiscard]] constexpr std::int64_t wide_to_int64(const Wide &a) noexcept {
    internal::assert_precondition(wide_fits_int64(a));
    return static_cast<std::int64_t>(a.low);
}

/// @param[in] a a value.
/// @param[in] b a value.
/// @return a + b modulo 2^128.
[[nodiscard]] constexpr Wide wide_add(const Wide &a, const Wide &b) noexcept {
    return internal::add_modular(a, b);
}

/// @param[in] a a value.
/// @param[in] b a value.
/// @return a - b modulo 2^128.
[[nodiscard]] constexpr Wide wide_sub(const Wide &a, const Wide &b) noexcept {
    return internal::subtract_modular(a, b);
}

/// @param[in] a a value.
/// @return -a modulo 2^128.
[[nodiscard]] constexpr Wide wide_negate(const Wide &a) noexcept {
    return internal::subtract_modular(Wide{}, a);
}

/// @param[in] a a value.
/// @return |a| as an unsigned value (2^127 for the smallest Wide).
[[nodiscard]] constexpr Wide wide_magnitude(const Wide &a) noexcept {
    return wide_is_negative(a) ? wide_negate(a) : a;
}

/// @param[in] a a value.
/// @param[in] b a value.
/// @return the low 128 bits of a * b (the same for signed and unsigned operands).
[[nodiscard]] constexpr Wide wide_mul(const Wide &a, const Wide &b) noexcept {
    const Wide base = internal::multiply_words(a.low, b.low);
    const std::uint64_t cross = (a.high * b.low) + (a.low * b.high);
    return Wide{base.high + cross, base.low};
}

/// @param[in] a a signed 64-bit integer.
/// @param[in] b a signed 64-bit integer.
/// @return a * b, exact (it always fits).
[[nodiscard]] constexpr Wide wide_mul_int64(std::int64_t a, std::int64_t b) noexcept {
    return wide_mul(wide_from_int64(a), wide_from_int64(b));
}

/// @param[in] a a value.
/// @param[in] count 0 to 127.
/// @return a * 2^count modulo 2^128.
[[nodiscard]] constexpr Wide wide_shift_left(const Wide &a, unsigned count) noexcept {
    return internal::shift_left_unsigned(a, count);
}

/// @req 1.7.1.3 Equation 5 for a power of two, and annex G iDivPowTwoFloor.
/// @param[in] a a value.
/// @param[in] count 0 to 127.
/// @return floor(a / 2^count).
[[nodiscard]] constexpr Wide wide_floor_shift_right(const Wide &a, unsigned count) noexcept {
    internal::assert_precondition(count <= kWideMaxShift);
    if (count == 0U) {
        return a;
    }
    const std::uint64_t fill = wide_is_negative(a) ? internal::kAllOnes : 0U;
    if (count < internal::kHalfBits) {
        return Wide{internal::arithmetic_shift_word(a.high, count),
                    (a.low >> count) | (a.high << (internal::kHalfBits - count))};
    }
    return Wide{fill, internal::arithmetic_shift_word(a.high, count - internal::kHalfBits)};
}

/// @req 1.7.1.3 Equation 5.
/// @param[in] numerator a value.
/// @param[in] divisor a value; must not be zero.
/// @return floor(numerator / divisor), modulo 2^128 (the one overflowing case is the smallest
///         value divided by -1).
[[nodiscard]] constexpr Wide wide_floor_div(const Wide &numerator, const Wide &divisor) noexcept {
    internal::assert_precondition(!wide_equal(divisor, Wide{}));
    Wide remainder{};
    const Wide quotient =
        internal::divide_unsigned(wide_magnitude(numerator), wide_magnitude(divisor), remainder);
    if (wide_is_negative(numerator) == wide_is_negative(divisor)) {
        return quotient;
    }
    const bool inexact = remainder.high != 0U || remainder.low != 0U;
    return internal::subtract_modular(wide_negate(quotient), inexact ? Wide{0U, 1U} : Wide{});
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_WIDE_INT_HPP
