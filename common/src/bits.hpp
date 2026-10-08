// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_BITS_HPP
#define COMMON_BITS_HPP

// Internal: small bit manipulation helpers. Not part of the public interface.

#include <cstdint>

namespace common::internal {

/// Mask with the n least significant bits set.
///
/// @param[in] n number of bits, 0 to 63 (the library uses at most 56).
/// @return 2^n - 1.
[[nodiscard]] constexpr std::uint64_t low_mask(unsigned n) noexcept {
    return (std::uint64_t{1} << n) - 1U;
}

/// Sign-extends an n-bit two's complement field.
///
/// Computed as (v ^ m) - m with m the sign bit: unsigned arithmetic only (no signed shifts), and
/// valid for n == 0 (then m == 0 and the result is 0).
///
/// @param[in] value the field, in the low n bits, upper bits zero.
/// @param[in] n field width, 0 to 63.
/// @return the signed value of the field.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] constexpr std::int64_t sign_extend(std::uint64_t value, unsigned n) noexcept {
    const std::uint64_t sign = (std::uint64_t{1} << n) >> 1U;
    return static_cast<std::int64_t>((value ^ sign) - sign);
}

} // namespace common::internal

#endif // COMMON_BITS_HPP
