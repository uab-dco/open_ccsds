// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_HW_WORD_HPP
#define COMMON_HW_WORD_HPP

// Hardware-ready part of common (C++17). The word that carries a packed bit stream between a core
// and the outside, and the sink and source interfaces through which words move.
//
// Bit order. A packed stream is a sequence of bits, MSB first: the first bit of the stream is bit
// 63 (the most significant) of the first word, the 65th bit is bit 63 of the second word. Written
// to memory as bytes, each word goes most significant byte first; that conversion is the job of
// whoever implements the sink or source (the software side has common/word_io.hpp for it), so the
// hardware-ready part never deals with bytes or byte order.
//
// Sink interface (used by BitPacker). Any class with this member function:
//
//   void put_word(std::uint64_t word);
//       Takes the next 64 bits of the stream. It cannot refuse a word: a sink that can run out
//       of room records that in its own sticky state, which its owner tests after the stream is
//       complete (the packer's bit_count() gives the length the stream needed).
//
// Source interface (used by BitUnpacker). Any class with this member function:
//
//   common::hw::SourceWord get_word();
//       Returns the next word of the stream. See SourceWord for the contract.
//
// The packer and unpacker take the sink or source as an argument of each call that may use it,
// and keep no reference to it. One call makes at most one put_word() or get_word() call. The
// same sink or source object must be passed throughout one stream.

#include <cstdint>

namespace common::hw {

/// Width of a stream word in bits.
inline constexpr unsigned kWordBits = 64;

/// What a source returns for one get_word() call.
///
/// Contract. bits is 0 to kWordBits and counts the stream bits that data holds, from the most
/// significant bit downward; the remaining low bits of data must be zero. Every word of a stream
/// has bits == kWordBits except the last one returned, which has bits < kWordBits (0 when the
/// stream length is a multiple of 64, or when the stream is empty). After it has received a word
/// with bits < kWordBits, the unpacker does not call get_word() again.
struct SourceWord {
    std::uint64_t data; ///< The bits, first stream bit in bit 63; unused low bits zero.
    unsigned bits;      ///< Number of stream bits in data, 0 to kWordBits.
};

} // namespace common::hw

#endif // COMMON_HW_WORD_HPP
