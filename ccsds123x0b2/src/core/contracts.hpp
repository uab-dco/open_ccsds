// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_CONTRACTS_HPP
#define CCSDS123X0B2_CORE_CONTRACTS_HPP

// Hardware-ready core (C++17). Internal, not part of the public interface: caller-contract checks.
// Each function is named assert_<what is asserted>, contains nothing but its assert, and is called
// as a statement. With NDEBUG the body is empty. The arguments of a call have no side effects.

#include <cassert>
#include <cstddef>

namespace ccsds123::internal {

/// Asserts that an index is inside an array.
///
/// @param[in] index the index; must be below size.
/// @param[in] size the number of elements.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): index and size are conventional
inline void assert_index_in_bounds([[maybe_unused]] std::size_t index,
                                   [[maybe_unused]] std::size_t size) noexcept {
    assert(index < size);
}

/// Asserts a precondition of a calculation.
///
/// @param[in] holds whether the precondition holds; must be true.
inline void assert_precondition([[maybe_unused]] bool holds) noexcept { assert(holds); }

} // namespace ccsds123::internal

#endif // CCSDS123X0B2_CORE_CONTRACTS_HPP
