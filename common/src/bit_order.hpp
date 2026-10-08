// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_BIT_ORDER_HPP
#define COMMON_BIT_ORDER_HPP

#include <cstdint>

namespace common {

/// Order in which the bits of a field are laid out in a byte stream.
///
/// A stream is a sequence of bytes. Bit position 0 is the first bit of byte 0, bit position 8 the
/// first bit of byte 1, and so on. The two orders differ in which end of a byte holds the first bit
/// and in which end of a field is stored first:
///
/// - MsbFirst: the first bit of a byte is its most significant bit (0x80), and the most
///   significant bit of a field is stored first. This is the order used by CCSDS formats.
/// - LsbFirst: the first bit of a byte is its least significant bit (0x01), and the least
///   significant bit of a field is stored first (as in DEFLATE and zstd).
enum class BitOrder : std::uint8_t {
    MsbFirst, ///< Most significant bit first (CCSDS order, the default of the aliases).
    LsbFirst, ///< Least significant bit first.
};

/// Maximum width in bits of one field read or written with a single call.
///
/// 56 is what a 64-bit accumulator can always serve after one refill: a refill loads whole bytes,
/// so it only guarantees 64 - 7 = 57 bits, and 56 is the largest multiple of eight that fits. A
/// 64-bit value is split by the caller into two calls.
inline constexpr unsigned kMaxFieldBits = 56;

} // namespace common

#endif // COMMON_BIT_ORDER_HPP
