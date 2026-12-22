// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_CONTRACTS_HPP
#define CCSDS121X0B3_CORE_CONTRACTS_HPP

// Hardware-ready core (C++17). Internal, not part of the public interface: caller-contract checks.
// Each function is named assert_<what is asserted>, contains nothing but its assert, and is called
// as a statement. With NDEBUG the body is empty. The arguments of a call have no side effects.

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds121::internal {

/// Asserts that an index is inside an array.
///
/// @param[in] index the index; must be below size.
/// @param[in] size the number of elements.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): index and size are conventional
constexpr void assert_index_in_bounds([[maybe_unused]] std::size_t index,
                                      [[maybe_unused]] std::size_t size) noexcept {
    assert(index < size);
}

/// Asserts that a signed value is inside a closed range.
///
/// @param[in] value the value; must be from low to high.
/// @param[in] low the smallest allowed value.
/// @param[in] high the largest allowed value.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value, low, high
constexpr void assert_in_range([[maybe_unused]] std::int64_t value,
                               [[maybe_unused]] std::int64_t low,
                               [[maybe_unused]] std::int64_t high) noexcept {
    assert(value >= low && value <= high);
}

/// Asserts that an unsigned value does not exceed a limit.
///
/// @param[in] value the value; must be at most limit.
/// @param[in] limit the largest allowed value.
constexpr void assert_at_most([[maybe_unused]] std::uint64_t value,
                              [[maybe_unused]] std::uint64_t limit) noexcept {
    assert(value <= limit);
}

/// Asserts that a signed value is not negative.
///
/// @param[in] value the value; must be 0 or more.
constexpr void assert_not_negative([[maybe_unused]] std::int64_t value) noexcept {
    assert(value >= 0);
}

/// Asserts a precondition of a calculation.
///
/// @param[in] holds whether the precondition holds; must be true.
constexpr void assert_precondition([[maybe_unused]] bool holds) noexcept { assert(holds); }

} // namespace ccsds121::internal

#endif // CCSDS121X0B3_CORE_CONTRACTS_HPP
