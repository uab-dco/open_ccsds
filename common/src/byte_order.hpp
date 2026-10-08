// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_BYTE_ORDER_HPP
#define COMMON_BYTE_ORDER_HPP

// Internal: byte-order independent, alignment independent loads and stores of unsigned integers.
// Not part of the public interface.

#include <common/analyzer.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace common::internal {

static_assert(std::endian::native == std::endian::little || std::endian::native == std::endian::big,
              "mixed-endian hosts are not supported");

/// Loads an unsigned integer whose bytes are stored in the given byte order.
///
/// The load goes through memcpy, so the address may have any alignment and no aliasing rule is
/// broken (compilers turn the memcpy into one plain load). The byte swap, when the stored order
/// differs from the host order, is decided at compile time, so the result does not depend on the
/// host: on a big endian host the same code selects the opposite branch.
///
/// @tparam Wire byte order in which the integer is stored in memory (big or little).
/// @tparam U unsigned integer type to load.
/// @param[in] src address of sizeof(U) readable bytes. Any alignment.
/// @return the integer value represented by those bytes in the byte order Wire.
template <std::endian Wire, typename U>
[[nodiscard]] inline U load_unsigned(const std::uint8_t *src) noexcept {
    static_assert(std::is_unsigned_v<U>, "unsigned integer expected");
    U value{};
    std::memcpy(&value, src, sizeof(U));
    if constexpr (std::endian::native != Wire) {
        value = std::byteswap(value);
    }
    return value;
}

/// Stores an unsigned integer with its bytes in the given byte order. Mirror of load_unsigned.
///
/// @tparam Wire byte order in which the integer is stored in memory (big or little).
/// @tparam U unsigned integer type to store.
/// @param[out] dst address of sizeof(U) writable bytes. Any alignment.
/// @param[in] value integer to store.
template <std::endian Wire, typename U>
inline void store_unsigned(std::uint8_t *dst, U value) noexcept {
    static_assert(std::is_unsigned_v<U>, "unsigned integer expected");
    if constexpr (std::endian::native != Wire) {
        value = std::byteswap(value);
    }
    // False positive of GCC -fanalyzer: the contract says dst points to sizeof(U) writable bytes;
    // callers that pass the data() of a possibly empty container never write when it is empty.
    COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-possible-null-dereference")
    std::memcpy(dst, &value, sizeof(U));
    COMMON_ANALYZER_IGNORE_END
}

} // namespace common::internal

#endif // COMMON_BYTE_ORDER_HPP
