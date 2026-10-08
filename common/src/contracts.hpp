// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_CONTRACTS_HPP
#define COMMON_CONTRACTS_HPP

// Caller-contract checks. Each function is named assert_<what is asserted>, contains nothing but
// its assert, and is called as a statement where the contract applies. With NDEBUG the body is
// empty: the call costs nothing once optimized, and under the coverage build (-O0) it is still an
// executed line, so no check shows up as uncovered code. The functions have no side effects and
// the arguments of a call must have none either. Internal, not part of the public interface.

#include <common/bit_order.hpp>

#include <cassert>
#include <cstdint>

namespace common::internal {

/// Asserts that a field width is within the supported maximum.
///
/// @param[in] n the field width in bits; must be at most kMaxFieldBits.
inline void assert_field_width([[maybe_unused]] unsigned n) noexcept { assert(n <= kMaxFieldBits); }

/// Asserts that an unsigned value is representable in n bits (value < 2^n; for n == 0 only 0).
///
/// @param[in] value the value to check.
/// @param[in] n the field width in bits, 0 to kMaxFieldBits.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
inline void assert_fits_unsigned([[maybe_unused]] std::uint64_t value,
                                 [[maybe_unused]] unsigned n) noexcept {
    assert(n == 0 ? value == 0 : (value >> (n - 1U)) <= 1U);
}

/// Asserts that a signed value is representable in n bits of two's complement, that is
/// -2^(n-1) <= value <= 2^(n-1) - 1 (for n == 0 only 0).
///
/// @param[in] value the value to check.
/// @param[in] n the field width in bits, 0 to kMaxFieldBits.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
inline void assert_fits_signed([[maybe_unused]] std::int64_t value,
                               [[maybe_unused]] unsigned n) noexcept {
    assert((((static_cast<std::uint64_t>(value) + ((std::uint64_t{1} << n) >> 1U)) >> n)) == 0);
}

/// Asserts that a unary value does not exceed the bound that keeps one call finite.
///
/// @param[in] value the value to check.
/// @param[in] max the largest accepted value.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and bound are conventional
inline void assert_unary_value([[maybe_unused]] std::uint64_t value,
                               [[maybe_unused]] std::uint64_t max) noexcept {
    assert(value <= max);
}

} // namespace common::internal

#endif // COMMON_CONTRACTS_HPP
