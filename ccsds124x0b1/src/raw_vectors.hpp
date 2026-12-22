// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_RAW_VECTORS_HPP
#define CCSDS124X0B1_RAW_VECTORS_HPP

// Software library (C++23). How an input vector of F bits (and M_0) is held in octets.
//
// NOT FROM THE STANDARD, which does not say it (3.2). A vector takes
// ceil(F / 8) octets. The bits are in the order of transmission (1.6.1): bit F-1 is the most
// significant bit of the first octet. The fill bits that follow bit 0 in the last octet are zero,
// and octets with a fill bit at '1' are refused. This is the one place to change.

#include <ccsds124x0b1/bit_stream_adapters.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace ccsds124 {

/// @param[in] bits a number of bits, at most 2^32 - 8.
/// @return the octets that hold them, ceil(bits / 8). For a vector of F bits, its size in octets.
[[nodiscard]] constexpr std::size_t octets_for_bits(std::uint32_t bits) noexcept {
    return (std::size_t{bits} + 7U) / 8U;
}

/// @param[in] length F.
/// @return the octets of an input vector, ceil(F / 8).
[[nodiscard]] constexpr std::size_t vector_bytes(std::uint32_t length) noexcept {
    return octets_for_bits(length);
}

/// @param[in] octets exactly octets_for_bits(bits) octets that start with a string of bits.
/// @param[in] bits the length of the string.
/// @return whether the fill bits, those of the last octet after the string, are all zero.
[[nodiscard]] inline bool has_zero_fill(std::span<const std::uint8_t> octets,
                                        std::uint32_t bits) noexcept {
    internal::assert_precondition(octets.size() == octets_for_bits(bits));
    const std::uint32_t used = bits % 8U; // bits of the string in the last octet, 0: all eight
    if (used == 0U) {
        return true;
    }
    return (octets.back() & (0xFFU >> used)) == 0U;
}

/// @param[in] octets any octets.
/// @param[in] length F, at least 1.
/// @return whether they hold an input vector of F bits: the right number, with zero fill.
[[nodiscard]] inline bool is_raw_vector(std::span<const std::uint8_t> octets,
                                        std::uint32_t length) noexcept {
    return octets.size() == vector_bytes(length) && has_zero_fill(octets, length);
}

/// Reads an input vector into the words of the core. The last word is read first, with its own
/// number of bits, so nothing is set above bit F-1. The fill bits are not looked at.
///
/// @param[in] octets vector_bytes(length) octets.
/// @param[in] length F, 1 to kMaxVectorLength.
/// @param[out] words word_count(length) words.
inline void read_raw_vector(std::span<const std::uint8_t> octets, std::uint32_t length,
                            VectorView words) noexcept {
    internal::assert_precondition(octets.size() == vector_bytes(length));
    internal::assert_precondition(words.size() == word_count(length));
    UnpackerSource source(octets);
    unsigned count = top_word_bits(length);
    for (std::size_t w = words.size(); w != 0U; --w) {
        words[w - 1U] = source.peek_bits(count);
        source.skip_bits(count);
        count = kVectorWordBits;
    }
}

/// Writes a vector of the core as octets, with zero fill.
///
/// @param[in] words word_count(length) words, with no '1' above bit F-1.
/// @param[in] length F, 1 to kMaxVectorLength.
/// @param[out] octets vector_bytes(length) octets, all written.
inline void write_raw_vector(ConstVectorView words, std::uint32_t length,
                             std::span<std::uint8_t> octets) noexcept {
    internal::assert_is_vector(words, length);
    internal::assert_precondition(octets.size() == vector_bytes(length));
    PackerSink sink(octets);
    unsigned count = top_word_bits(length);
    for (std::size_t w = words.size(); w != 0U; --w) {
        sink.write_bits(words[w - 1U], count);
        count = kVectorWordBits;
    }
    sink.finish();
}

} // namespace ccsds124

#endif // CCSDS124X0B1_RAW_VECTORS_HPP
