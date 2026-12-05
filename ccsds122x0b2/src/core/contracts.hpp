// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_CONTRACTS_HPP
#define CCSDS122X0B2_CORE_CONTRACTS_HPP

// Hardware-ready core (C++17). Internal, not part of the public interface: caller-contract checks.
// Each function is named assert_<what is asserted>, contains nothing but its assert, and is called
// as a statement. With NDEBUG the body is empty. The arguments of a call have no side effects.

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122::internal {

/// Asserts that an index is inside an array.
///
/// @param[in] index the index; must be below size.
/// @param[in] size the number of elements.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): index and size are conventional
constexpr void assert_index_in_bounds([[maybe_unused]] std::size_t index,
                                      [[maybe_unused]] std::size_t size) noexcept {
    assert(index < size);
}

/// Asserts that a value is inside a range.
///
/// @param[in] value the value to check.
/// @param[in] low the smallest accepted value.
/// @param[in] high the largest accepted value.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): value, then its bounds
constexpr void assert_in_range([[maybe_unused]] std::uint64_t value,
                               [[maybe_unused]] std::uint64_t low,
                               [[maybe_unused]] std::uint64_t high) noexcept {
    assert(value >= low && value <= high);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// Asserts that a signed value is inside a range.
///
/// @param[in] value the value to check.
/// @param[in] low the smallest accepted value.
/// @param[in] high the largest accepted value.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): value, then its bounds
constexpr void assert_signed_in_range([[maybe_unused]] std::int64_t value,
                                      [[maybe_unused]] std::int64_t low,
                                      [[maybe_unused]] std::int64_t high) noexcept {
    assert(value >= low && value <= high);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// Asserts that at least one of two things holds (both are evaluated by the caller).
///
/// @param[in] first the first.
/// @param[in] second the second.
constexpr void assert_one_of([[maybe_unused]] bool first, [[maybe_unused]] bool second) noexcept {
    assert(first || second);
}

/// Asserts that a character is '0' or '1'.
///
/// @param[in] digit the character.
constexpr void assert_binary_digit([[maybe_unused]] char digit) noexcept {
    assert(digit == '0' || digit == '1');
}

/// Asserts a precondition of a calculation.
///
/// @param[in] holds whether the precondition holds; must be true.
constexpr void assert_precondition([[maybe_unused]] bool holds) noexcept { assert(holds); }

/// Asserts that a value fits in a signed 32-bit integer (the type of the wavelet coefficients).
///
/// @param[in] value the value; must be in [-2^31, 2^31 - 1].
constexpr void assert_fits_int32([[maybe_unused]] std::int64_t value) noexcept {
    assert(value >= INT32_MIN && value <= INT32_MAX);
}

} // namespace ccsds122::internal

#endif // CCSDS122X0B2_CORE_CONTRACTS_HPP
