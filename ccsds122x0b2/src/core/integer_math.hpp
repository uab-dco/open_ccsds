// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_INTEGER_MATH_HPP
#define CCSDS122X0B2_CORE_INTEGER_MATH_HPP

// Hardware-ready core (C++17). The one rounding the equations of the standard use: the floor, the
// largest integer not above the value (the brackets of equations 5, 6, 10, 11 and 16). Written
// as an explicit floor, not as a right shift of a negative number.

#include <ccsds122x0b2/core/contracts.hpp>

#include <cstdint>

namespace ccsds122 {

/// The power of two 2^exponent as a signed number.
///
/// @param[in] exponent at most 62.
/// @return 2^exponent.
[[nodiscard]] constexpr std::int64_t power_of_two(unsigned exponent) noexcept {
    internal::assert_precondition(exponent <= 62U);
    return static_cast<std::int64_t>(std::uint64_t{1} << exponent);
}

/// @param[in] value any value.
/// @return the number of bits needed to write value in binary: 0 for 0, else floor(log2(value))
/// + 1.
[[nodiscard]] constexpr unsigned bit_width_of(std::uint64_t value) noexcept {
    unsigned width = 0U;
    while (value != 0U) {
        value /= 2U;
        ++width;
    }
    return width;
}

/// Largest integer not above value / 2^shift, that is floor(value / 2^shift).
///
/// @param[in] value any value.
/// @param[in] shift the exponent of the divisor; at most 62.
/// @return the floor of the quotient (for -5 and 1 it is -3).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the value and the exponent are conventional
[[nodiscard]] constexpr std::int64_t floor_div_pow2(std::int64_t value, unsigned shift) noexcept {
    internal::assert_precondition(shift <= 62U);
    const std::int64_t divisor = power_of_two(shift);
    const std::int64_t quotient = value / divisor; // truncates toward zero
    const bool inexact = value % divisor != 0;
    return (value < 0 && inexact) ? quotient - 1 : quotient;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_INTEGER_MATH_HPP
