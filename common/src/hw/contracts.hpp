// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_HW_CONTRACTS_HPP
#define COMMON_HW_CONTRACTS_HPP

// Internal, hardware-ready (C++17): caller-contract checks of the bit packer and unpacker. Same
// convention as common/contracts.hpp (which the hardware-ready part may not include): each
// function is named assert_<what is asserted>, contains nothing but its assert, and is called as a
// statement. Not part of the public interface.

#include <common/hw/word.hpp>

#include <cassert>
#include <cstdint>

namespace common::hw::internal {

/// Asserts that a field width is within the supported maximum.
///
/// @param[in] n the field width in bits; must be at most kWordBits.
inline void assert_field_width([[maybe_unused]] unsigned n) noexcept { assert(n <= kWordBits); }

/// Asserts that a value is representable in n bits (value < 2^n; for n == 0 only 0).
///
/// @param[in] value the value to check.
/// @param[in] n the field width in bits, 0 to kWordBits.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
inline void assert_value_fits([[maybe_unused]] std::uint64_t value,
                              [[maybe_unused]] unsigned n) noexcept {
    assert(n == 0 ? value == 0 : (value >> (n - 1U)) <= 1U);
}

/// Asserts the SourceWord contract: at most kWordBits bits, and zeros below them.
///
/// @param[in] word what a source returned.
inline void assert_source_word([[maybe_unused]] const SourceWord &word) noexcept {
    assert(word.bits <= kWordBits && (word.bits == kWordBits || (word.data << word.bits) == 0U));
}

} // namespace common::hw::internal

#endif // COMMON_HW_CONTRACTS_HPP
