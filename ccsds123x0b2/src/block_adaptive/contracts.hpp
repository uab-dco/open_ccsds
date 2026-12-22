// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BLOCK_ADAPTIVE_CONTRACTS_HPP
#define CCSDS123X0B2_BLOCK_ADAPTIVE_CONTRACTS_HPP

// Hardware-ready code (C++17). Internal, not part of the public interface: the caller-contract
// checks of the block-adaptive coder. Each contains nothing but its assert and is called as a
// statement. With NDEBUG the body is empty. The arguments of a call have no side effects.

#include <cassert>

namespace ccsds123::block_adaptive::internal {

/// Asserts a precondition.
///
/// @param[in] holds whether the precondition holds; must be true.
inline void assert_precondition([[maybe_unused]] bool holds) noexcept { assert(holds); }

/// Asserts that a number is inside a range.
///
/// @param[in] value the number; must be at least low and at most high.
/// @param[in] low the smallest valid number.
/// @param[in] high the largest valid number.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a value and its bounds, in order
inline void assert_in_range([[maybe_unused]] unsigned value, [[maybe_unused]] unsigned low,
                            [[maybe_unused]] unsigned high) noexcept {
    assert(value >= low && value <= high);
}

} // namespace ccsds123::block_adaptive::internal

#endif // CCSDS123X0B2_BLOCK_ADAPTIVE_CONTRACTS_HPP
