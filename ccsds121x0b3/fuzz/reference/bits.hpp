// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Independent reference model of CCSDS 121.0-B-3: bit strings. A bit stream is a
// std::string of '0' and '1', the first bit transmitted first (1.5.2). Test code.
#ifndef CCSDS121X0B3_FUZZ_REFERENCE_BITS_HPP
#define CCSDS121X0B3_FUZZ_REFERENCE_BITS_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ref121 {

/// Unsigned 128-bit arithmetic for lengths and second-extension symbols, which can exceed 64 bits
/// (a pair of 32-bit values gives gamma up to about 2^66).
__extension__ typedef unsigned __int128 U128;

/// @param[in] value any value.
/// @param[in] width 0 to 64.
/// @return the low width bits of value, most significant first (1.5.2), as '0' and '1'.
inline std::string bits_of(std::uint64_t value, unsigned width) {
    std::string out;
    for (unsigned i = 0; i < width; ++i) {
        const unsigned shift = width - 1U - i;
        out += ((value >> shift) & 1U) != 0U ? '1' : '0';
    }
    return out;
}

/// Table 3-1: the FS codeword of the value m is m zeros followed by a one.
///
/// @param[in] m the value.
/// @return its codeword.
inline std::string fs_codeword(std::uint64_t m) { return std::string(static_cast<std::size_t>(m), '0') + "1"; }

/// 5.3.2.1 e) and 7.2.3.2: fill bits of zero value to a byte (or word) boundary.
///
/// @param[in] bits a bit stream.
/// @param[in] word_bits the boundary, a number of bits.
/// @return the stream followed by as many zeros as needed to make its length a multiple of the
///         boundary.
inline std::string fill_to_multiple(const std::string &bits, std::size_t word_bits) {
    std::string out = bits;
    while (out.size() % word_bits != 0U) {
        out += '0';
    }
    return out;
}

/// @param[in] bits a bit stream whose length is a multiple of 8.
/// @return its bytes, the first bit being the most significant one of the first byte.
inline std::vector<std::uint8_t> to_bytes(const std::string &bits) {
    std::vector<std::uint8_t> out;
    for (std::size_t at = 0; at + 8U <= bits.size(); at += 8U) {
        unsigned byte = 0;
        for (std::size_t i = 0; i < 8U; ++i) {
            byte = (byte << 1U) | (bits[at + i] == '1' ? 1U : 0U);
        }
        out.push_back(static_cast<std::uint8_t>(byte));
    }
    return out;
}

} // namespace ref121

#endif // CCSDS121X0B3_FUZZ_REFERENCE_BITS_HPP
