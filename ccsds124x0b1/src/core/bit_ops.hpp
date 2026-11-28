// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_BIT_OPS_HPP
#define CCSDS124X0B1_CORE_BIT_OPS_HPP

// Hardware-ready core (C++17, which has no <bit>). Questions about the bits of one 32-bit word.
// Written as fixed or bounded loops, without compiler built-ins.

#include <ccsds124x0b1/core/contracts.hpp>

#include <cstdint>

namespace ccsds124 {

/// The number of bits needed to write a value: 0 for 0, else floor(log2(value)) + 1. The position
/// of the most significant '1' bit of a nonzero value is bit_width(value) - 1.
///
/// @param[in] value any value.
/// @return 0 to 32.
[[nodiscard]] constexpr unsigned bit_width(std::uint32_t value) noexcept {
    unsigned width = 0U;
    // Binary search for the top bit: five steps, whatever the value.
    for (unsigned step = 16U; step != 0U; step >>= 1U) {
        if ((value >> step) != 0U) {
            value >>= step;
            width += step;
        }
    }
    return width + value; // value is now 0 or 1
}

/// The position of the least significant '1' bit of a word.
///
/// @param[in] value the word; must not be 0.
/// @return 0 to 31.
[[nodiscard]] constexpr unsigned lowest_one(std::uint32_t value) noexcept {
    internal::assert_precondition(value != 0U);
    // value & -value keeps only the lowest '1' bit.
    return bit_width(value & (~value + 1U)) - 1U;
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_BIT_OPS_HPP
