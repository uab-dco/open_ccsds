// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_ROUNDING_HPP
#define CCSDS122X1B1_CORE_ROUNDING_HPP

// Hardware-ready core (C++17). The rounding operations of the standard on integers, exact and
// without floating point (4.1: intermediate quantities that are not integers must not be
// replaced by floating point where that changes the result). Each operation exists for int64_t and
// for Wide.
//
// Two conventions are in use (1.7.1.3):
//   floor        equations 5, 22, 23, 25, 26, 34, 36, 38, 39, 50, 55, 64, ...
//   [x]          equation 7, nearest integer, an exact half goes toward zero: U, D and the AAT
//   half up      floor(x + 1/2): the weights of the POT (equations 41 to 49); the nearest integer,
//                an exact half goes up
//
// Operations that can overflow have a precondition that the caller proves (the result must fit
// the type); the functions are total otherwise.

#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/wide_int.hpp>

#include <cassert>
#include <cstdint>
#include <limits>

namespace ccsds122x1 {

/// Largest shift count of the shifts of int64_t.
inline constexpr unsigned kInt64MaxShift = 63U;

namespace internal {

/// @param[in] value a signed 64-bit integer.
/// @return |value| as an unsigned integer (2^63 for the smallest int64_t).
[[nodiscard]] constexpr std::uint64_t magnitude64(std::int64_t value) noexcept {
    const auto bits = static_cast<std::uint64_t>(value);
    return value < 0 ? std::uint64_t{0} - bits : bits;
}

/// @param[in] magnitude an unsigned value, at most 2^63 when negative, below 2^63 otherwise.
/// @param[in] negative whether the result is the negative of the magnitude.
/// @return the signed 64-bit integer with that sign and magnitude.
[[nodiscard]] constexpr std::int64_t signed_from_magnitude64(std::uint64_t magnitude,
                                                             bool negative) noexcept {
    return static_cast<std::int64_t>(negative ? std::uint64_t{0} - magnitude : magnitude);
}

/// @param[in] magnitude an unsigned value (a magnitude).
/// @param[in] negative whether the result is the negative of the magnitude.
/// @return the Wide with that sign and magnitude.
[[nodiscard]] constexpr Wide wide_from_magnitude(const Wide &magnitude, bool negative) noexcept {
    return negative ? wide_negate(magnitude) : magnitude;
}

/// Asserts that a division of int64_t is defined.
///
/// @param[in] numerator any value.
/// @param[in] divisor must not be zero; with the smallest numerator it must not be -1.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the operands of a division
constexpr void assert_division_defined([[maybe_unused]] std::int64_t numerator,
                                       [[maybe_unused]] std::int64_t divisor) noexcept {
    assert(divisor != 0);
    assert(numerator != std::numeric_limits<std::int64_t>::min() || divisor != -1);
}

} // namespace internal

// ---------------------------------------------------------------------------------------------
// floor of a / 2^s
// ---------------------------------------------------------------------------------------------

/// @req 1.7.1.3 Equation 5 for a power of two; annex G iDivPowTwoFloor.
/// @param[in] value any value.
/// @param[in] count 0 to 63.
/// @return floor(value / 2^count).
[[nodiscard]] constexpr std::int64_t floor_shift_right(std::int64_t value,
                                                       unsigned count) noexcept {
    internal::assert_precondition(count <= kInt64MaxShift);
    return static_cast<std::int64_t>(
        internal::arithmetic_shift_word(static_cast<std::uint64_t>(value), count));
}

/// @req 1.7.1.3 Equation 5 for a power of two; annex G iDivPowTwoFloor.
/// @param[in] value any value.
/// @param[in] count 0 to 127.
/// @return floor(value / 2^count).
[[nodiscard]] constexpr Wide floor_shift_right(const Wide &value, unsigned count) noexcept {
    return wide_floor_shift_right(value, count);
}

// ---------------------------------------------------------------------------------------------
// floor of a / b
// ---------------------------------------------------------------------------------------------

/// @req 1.7.1.3 Equation 5; annex G iDivFloor1.
/// @param[in] numerator any value.
/// @param[in] divisor not zero; with the smallest numerator it must not be -1.
/// @return floor(numerator / divisor).
[[nodiscard]] constexpr std::int64_t floor_div(std::int64_t numerator,
                                               std::int64_t divisor) noexcept {
    internal::assert_division_defined(numerator, divisor);
    const std::uint64_t top = internal::magnitude64(numerator);
    const std::uint64_t bottom = internal::magnitude64(divisor);
    const std::uint64_t quotient = top / bottom;
    if ((numerator < 0) == (divisor < 0)) {
        return internal::signed_from_magnitude64(quotient, false);
    }
    const std::uint64_t inexact = (top % bottom) != 0U ? 1U : 0U;
    return internal::signed_from_magnitude64(quotient + inexact, true);
}

/// @req 1.7.1.3 Equation 5.
/// @param[in] numerator any value.
/// @param[in] divisor not zero.
/// @return floor(numerator / divisor), modulo 2^128.
[[nodiscard]] constexpr Wide floor_div(const Wide &numerator, const Wide &divisor) noexcept {
    return wide_floor_div(numerator, divisor);
}

// ---------------------------------------------------------------------------------------------
// floor(a / b + 1/2): the half-up quotient
// ---------------------------------------------------------------------------------------------

/// @req 1.7.1.3, 4.5.4.4 Annex G iDivHalfFloor1: floor(a / b + 1/2).
/// @param[in] numerator any value.
/// @param[in] divisor not zero; with the smallest numerator it must not be -1.
/// @return the quotient rounded to the nearest integer, an exact half going up.
[[nodiscard]] constexpr std::int64_t round_half_up_div(std::int64_t numerator,
                                                       std::int64_t divisor) noexcept {
    internal::assert_division_defined(numerator, divisor);
    const std::uint64_t top = internal::magnitude64(numerator);
    const std::uint64_t bottom = internal::magnitude64(divisor);
    const std::uint64_t quotient = top / bottom;
    const std::uint64_t rest = top % bottom;
    const std::uint64_t complement = bottom - rest;
    const bool negative = (numerator < 0) != (divisor < 0);
    // The fraction is rest / bottom of the magnitude. A positive value rounds its half up, a
    // negative value rounds its half toward zero, which is up as well.
    const bool step = negative ? rest > complement : rest >= complement;
    return internal::signed_from_magnitude64(quotient + (step ? 1U : 0U), negative);
}

/// @req 1.7.1.3, 4.5.4.4 floor(a / b + 1/2).
/// @param[in] numerator any value.
/// @param[in] divisor not zero.
/// @return the quotient rounded to the nearest integer, an exact half going up, modulo 2^128.
[[nodiscard]] constexpr Wide round_half_up_div(const Wide &numerator,
                                               const Wide &divisor) noexcept {
    internal::assert_precondition(!wide_equal(divisor, Wide{}));
    const Wide top = wide_magnitude(numerator);
    const Wide bottom = wide_magnitude(divisor);
    Wide rest{};
    const Wide quotient = internal::divide_unsigned(top, bottom, rest);
    const Wide complement = wide_sub(bottom, rest);
    const bool negative = wide_is_negative(numerator) != wide_is_negative(divisor);
    const bool step = negative ? internal::less_unsigned(complement, rest)
                               : !internal::less_unsigned(rest, complement);
    return internal::wide_from_magnitude(wide_add(quotient, step ? Wide{0U, 1U} : Wide{}),
                                         negative);
}

// ---------------------------------------------------------------------------------------------
// floor(sqrt(a) + 1/2): the half-up integer square root
// ---------------------------------------------------------------------------------------------

/// @req 1.7.1.3, 4.5.4.4 Annex G iSqrtHalfFloor1: floor(sqrt(a) + 1/2).
/// @param[in] value not negative.
/// @return the square root rounded to the nearest integer.
[[nodiscard]] constexpr std::int64_t isqrt_half_up(std::int64_t value) noexcept {
    internal::assert_precondition(value >= 0);
    auto rest = static_cast<std::uint64_t>(value);
    std::uint64_t root = 0;
    std::uint64_t bit = std::uint64_t{1} << 62U;
    while (bit > rest) { // at most 32 steps
        bit >>= 2U;
    }
    while (bit != 0U) { // at most 32 steps; rest = value - root^2 at the end
        if (rest >= root + bit) {
            rest -= root + bit;
            root = (root >> 1U) + bit;
        } else {
            root >>= 1U;
        }
        bit >>= 2U;
    }
    // sqrt(value) >= root + 1/2 exactly when value >= root^2 + root + 1.
    return static_cast<std::int64_t>(root + (rest > root ? 1U : 0U));
}

/// @req 1.7.1.3, 4.5.4.4 floor(sqrt(a) + 1/2).
/// @param[in] value not negative.
/// @return the square root rounded to the nearest integer (below 2^64).
[[nodiscard]] constexpr std::uint64_t isqrt_half_up(const Wide &value) noexcept {
    internal::assert_precondition(!wide_is_negative(value));
    Wide rest = value;
    Wide root{};
    Wide bit{std::uint64_t{1} << 62U, 0U};
    while (internal::less_unsigned(rest, bit)) { // at most 64 steps
        bit = internal::shift_right_unsigned(bit, 2U);
    }
    while (bit.high != 0U || bit.low != 0U) { // at most 64 steps
        const Wide trial = wide_add(root, bit);
        if (!internal::less_unsigned(rest, trial)) {
            rest = wide_sub(rest, trial);
            root = wide_add(internal::shift_right_unsigned(root, 1U), bit);
        } else {
            root = internal::shift_right_unsigned(root, 1U);
        }
        bit = internal::shift_right_unsigned(bit, 2U);
    }
    return root.low + (internal::less_unsigned(root, rest) ? 1U : 0U);
}

// ---------------------------------------------------------------------------------------------
// [a / 2^s]: the nearest integer, an exact half toward zero
// ---------------------------------------------------------------------------------------------

/// @req 1.7.1.3 Equation 7, used by equations 12, 13 and 86.
/// @param[in] value any value.
/// @param[in] count 0 to 63.
/// @return [value / 2^count].
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a value and a count
[[nodiscard]] constexpr std::int64_t round_tie_zero_shift(std::int64_t value,
                                                          unsigned count) noexcept {
    internal::assert_precondition(count <= kInt64MaxShift);
    if (count == 0U) {
        return value;
    }
    // Rounding to the nearest is symmetric around zero, and so is the choice of the half, so the
    // magnitude is rounded with the half going down.
    const std::uint64_t magnitude = internal::magnitude64(value);
    const std::uint64_t quotient = magnitude >> count;
    const std::uint64_t rest = magnitude - (quotient << count);
    const std::uint64_t half = std::uint64_t{1} << (count - 1U);
    return internal::signed_from_magnitude64(quotient + (rest > half ? 1U : 0U), value < 0);
}

/// @req 1.7.1.3 Equation 7, used by equation 86.
/// @param[in] value any value.
/// @param[in] count 0 to 127.
/// @return [value / 2^count].
[[nodiscard]] constexpr Wide round_tie_zero_shift(const Wide &value, unsigned count) noexcept {
    internal::assert_precondition(count <= kWideMaxShift);
    if (count == 0U) {
        return value;
    }
    const Wide magnitude = wide_magnitude(value);
    const Wide quotient = internal::shift_right_unsigned(magnitude, count);
    const Wide rest = wide_sub(magnitude, internal::shift_left_unsigned(quotient, count));
    const Wide half = internal::shift_left_unsigned(Wide{0U, 1U}, count - 1U);
    return internal::wide_from_magnitude(
        wide_add(quotient, internal::less_unsigned(half, rest) ? Wide{0U, 1U} : Wide{}),
        wide_is_negative(value));
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_ROUNDING_HPP
