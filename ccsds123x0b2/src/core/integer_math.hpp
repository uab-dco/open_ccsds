// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_INTEGER_MATH_HPP
#define CCSDS123X0B2_CORE_INTEGER_MATH_HPP

// Hardware-ready core (C++17). Internal, not part of the public interface: the integer functions
// of 1.6.1, written so that no step relies on behavior that C++17 leaves to the implementation
// (no right shift of a negative value, no left shift of a signed value, no out-of-range
// conversion to a signed type).

#include <ccsds123x0b2/core/contracts.hpp>

#include <cstdint>

// Marks the next statement as a false positive of the clang static analyzer, which otherwise has
// no inline waiver; empty for other compilers.
#if defined(__clang__)
#define CCSDS123_ANALYZER_FALSE_POSITIVE [[clang::suppress]]
#else
#define CCSDS123_ANALYZER_FALSE_POSITIVE
#endif

namespace ccsds123::internal {

/// @param[in] exponent 0 to 62.
/// @return 2^exponent.
[[nodiscard]] inline std::int64_t power_of_two(unsigned exponent) noexcept {
    assert_precondition(exponent <= 62U);
    // False positive of the clang analyzer (also through clang-tidy): it follows calls only to a
    // limited depth, so deep in a call chain it does not see the assert above and then assumes an
    // exponent above 62, such as Omega - Theta with Theta > Omega, which the parameter ranges
    // exclude (4.6.1.2, 4.9.1).
    CCSDS123_ANALYZER_FALSE_POSITIVE
    // NOLINTNEXTLINE(clang-analyzer-core.BitwiseShift)
    return static_cast<std::int64_t>(std::uint64_t{1} << exponent);
}

/// floor(value / 2^shift), rounding toward minus infinity also for negative values.
/// @req 1.6.1
///
/// @param[in] value the dividend.
/// @param[in] shift 0 to 63.
/// @return the floored quotient.
[[nodiscard]] inline std::int64_t floor_shift_right(std::int64_t value, unsigned shift) noexcept {
    assert_precondition(shift <= 63U);
    if (value >= 0) {
        // The same false positive as in power_of_two, here and below.
        CCSDS123_ANALYZER_FALSE_POSITIVE
        // NOLINTNEXTLINE(clang-analyzer-core.BitwiseShift)
        return static_cast<std::int64_t>(static_cast<std::uint64_t>(value) >> shift);
    }
    // For value < 0, floor(value / 2^s) = -floor((-value - 1) / 2^s) - 1, and -(value + 1) is
    // non-negative and cannot overflow.
    CCSDS123_ANALYZER_FALSE_POSITIVE
    // NOLINTNEXTLINE(clang-analyzer-core.BitwiseShift)
    const std::uint64_t reflected = static_cast<std::uint64_t>(-(value + 1)) >> shift;
    return -static_cast<std::int64_t>(reflected) - 1;
}

/// clip(value, {low, high}), equation (5).
/// @req 1.6.1
///
/// @param[in] value the number to clip.
/// @param[in] low lower limit; at most high.
/// @param[in] high upper limit.
/// @return value limited to [low, high].
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of equation (5)
[[nodiscard]] inline std::int64_t clip(std::int64_t value, std::int64_t low,
                                       std::int64_t high) noexcept {
    assert_precondition(low <= high);
    if (value < low) {
        return low;
    }
    return value > high ? high : value;
}

/// sgn(value), equation (6).
/// @req 1.6.1
///
/// @param[in] value any number.
/// @return 1, 0 or -1.
[[nodiscard]] inline std::int64_t sign(std::int64_t value) noexcept {
    if (value > 0) {
        return 1;
    }
    return value < 0 ? -1 : 0;
}

/// sgn+(value), equation (7).
/// @req 1.6.1
///
/// @param[in] value any number.
/// @return 1 when value is zero or positive, else -1.
[[nodiscard]] inline std::int64_t sign_plus(std::int64_t value) noexcept {
    return value >= 0 ? 1 : -1;
}

/// @param[in] value any number above INT64_MIN.
/// @return the absolute value of value.
[[nodiscard]] inline std::int64_t absolute(std::int64_t value) noexcept {
    assert_precondition(value != INT64_MIN);
    return value >= 0 ? value : -value;
}

/// @param[in] a first number.
/// @param[in] b second number.
/// @return the smaller of the two.
[[nodiscard]] inline std::int64_t minimum(std::int64_t a, std::int64_t b) noexcept {
    return a < b ? a : b;
}

/// mod*R[x], equation (4): the R-bit two's complement integer congruent to x modulo 2^R.
/// @req 1.6.1
///
/// @param[in] x any 64-bit integer (the mathematical value, not a wrapped one).
/// @param[in] bits R, 1 to 64.
/// @return the representative of x in [-2^(R-1), 2^(R-1) - 1].
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] inline std::int64_t wrap_to_register(std::int64_t x, unsigned bits) noexcept {
    assert_precondition(bits >= 1U);
    assert_precondition(bits <= 64U);
    if (bits == 64U) {
        return x; // every 64-bit integer is its own representative
    }
    // The same false positive as in power_of_two.
    CCSDS123_ANALYZER_FALSE_POSITIVE
    // NOLINTNEXTLINE(clang-analyzer-core.BitwiseShift)
    const std::uint64_t half = std::uint64_t{1} << (bits - 1U);
    const std::uint64_t low = static_cast<std::uint64_t>(x) & ((half << 1U) - 1U);
    if (low >= half) {
        return static_cast<std::int64_t>(low - half) - static_cast<std::int64_t>(half);
    }
    return static_cast<std::int64_t>(low);
}

} // namespace ccsds123::internal

#endif // CCSDS123X0B2_CORE_INTEGER_MATH_HPP
