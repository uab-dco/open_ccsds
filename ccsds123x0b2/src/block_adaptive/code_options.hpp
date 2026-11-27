// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BLOCK_ADAPTIVE_CODE_OPTIONS_HPP
#define CCSDS123X0B2_BLOCK_ADAPTIVE_CODE_OPTIONS_HPP

// Hardware-ready code (C++17). The parts of the coded data format that the encoder and the decoder
// share: the option identifiers, the segments of the zero-block option and its codewords, and the
// transformation of the second-extension option. Clauses named "121 x" are of CCSDS 121.0-B-2.

#include "contracts.hpp"
#include "params.hpp"

#include <array>
#include <cstdint>

namespace ccsds123::block_adaptive {

/// The J preprocessed samples of a block; only the first J elements are used.
using Block = std::array<std::uint32_t, kMaxBlockSize>;

/// The kinds of code options. @req 121 3.1.1 5.1.2.2
enum class CodeOption : std::uint8_t {
    ZeroBlock,
    SecondExtension,
    SampleSplitting, ///< k split bits; the Fundamental Sequence option is k = 0 (121 3.3.2)
    NoCompression,
};

// The option identifiers of table 5-1. With L = id_width():
//   no compression      L ones
//   sample splitting k  the number k + 1 in L bits, for k = 0 to split_option_count() - 1
//   zero block          L zeros and a further '0'
//   second extension    L zeros and a further '1'

/// The further bit of the identifier of the zero-block option. @req 121 5.1.2.2
inline constexpr std::uint32_t kZeroBlockIdBit = 0U;
/// The further bit of the identifier of the second-extension option. @req 121 5.1.2.2
inline constexpr std::uint32_t kSecondExtensionIdBit = 1U;

/// @req 121 5.1.2.1 5.1.2.2 (table 5-1)
///
/// @param[in] params valid parameters.
/// @return L, the number of bits of the identifiers of the sample-splitting and no-compression
///         options: 1 to 5.
[[nodiscard]] inline unsigned id_width(const Params &params) noexcept {
    const unsigned n = params.resolution;
    if (params.restricted_code_options && n <= 4U) {
        return n <= 2U ? 1U : 2U;
    }
    if (n <= 8U) {
        return 3U;
    }
    return n <= 16U ? 4U : 5U;
}

/// @req 121 5.1.2.2 (table 5-1)
///
/// @param[in] width L = id_width(), 1 to 5.
/// @return the identifier of the no-compression option, L ones.
[[nodiscard]] inline std::uint32_t no_compression_id(unsigned width) noexcept {
    internal::assert_in_range(width, 1U, 5U);
    // False positive of the clang analyzer (also through clang-tidy): deep in a call chain it does
    // not follow the assert above and then assumes a width of 32 or more. Every width comes from
    // id_width(), which returns 1 to 5. The attribute is the waiver of the analyzer itself.
#if defined(__clang__)
    [[clang::suppress]]
#endif
        // NOLINTNEXTLINE(clang-analyzer-core.BitwiseShift)
        return (std::uint32_t{1} << width) -
        1U;
}

/// @req 121 5.1.2.2 (table 5-1)
///
/// @param[in] width L = id_width(), 1 to 5.
/// @return the number of sample-splitting options, the Fundamental Sequence one included: 0, 2,
///         6, 14 or 30. They are those with k below this number.
[[nodiscard]] inline unsigned split_option_count(unsigned width) noexcept {
    return no_compression_id(width) - 1U;
}

/// @param[in] resolution n, 2 to 32.
/// @return the largest preprocessed sample, 2^n - 1 (121 3.1.4).
[[nodiscard]] inline std::uint32_t max_sample(unsigned resolution) noexcept {
    internal::assert_in_range(resolution, 1U, kMaxResolution);
    return 0xFFFFFFFFU >> (kMaxResolution - resolution);
}

/// The blocks from a block to the end of its segment. Each interval of r blocks is divided into
/// segments of s = 64 blocks, the last one of the interval possibly shorter. The intervals are
/// counted in blocks from the first block of the sequence. The end of the sequence also ends the
/// segment in progress; this function does not know it. @req 121 3.4.3.2 4.3
///
/// @param[in] block_in_interval number of the block in its interval, 0 to interval - 1.
/// @param[in] interval r, 1 to 4096.
/// @return the number of blocks of the segment from that block on, itself included: 1 to 64.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a block number and the interval it is in
[[nodiscard]] inline unsigned blocks_to_segment_end(unsigned block_in_interval,
                                                    unsigned interval) noexcept {
    internal::assert_precondition(block_in_interval < interval);
    const unsigned to_segment = kSegmentBlocks - block_in_interval % kSegmentBlocks;
    const unsigned to_interval = interval - block_in_interval;
    return to_segment < to_interval ? to_segment : to_interval;
}

// The Fundamental Sequence codewords of the zero-block option (table 3-2), as the number m that
// the codeword stands for in table 3-1 (m zeros and a one):
//   1 to 4 all-zeros blocks     m = count - 1
//   Remainder-Of-Segment (ROS)  m = 4
//   5 to 63 all-zeros blocks    m = count

/// @req 121 3.4.3.3 (table 3-2) The number m of the ROS codeword.
inline constexpr std::uint32_t kRemainderOfSegmentCodeword = 4U;
/// @req 121 3.4.3.3 The fewest blocks that the ROS codeword stands for.
inline constexpr unsigned kMinRemainderOfSegmentBlocks = 5U;
/// @req 121 3.4.3.3 (table 3-2) The largest number m, which stands for 63 blocks.
inline constexpr std::uint32_t kMaxZeroBlockCodeword = 63U;

/// @param[in] sum at most 2^31.
/// @return sum * (sum + 1) / 2.
[[nodiscard]] inline std::uint64_t triangular_number(std::uint64_t sum) noexcept {
    internal::assert_precondition(sum <= (std::uint64_t{1} << 31U));
    return sum * (sum + 1U) / 2U;
}

/// The transformation of the second-extension option. @req 121 3.4.2
///
/// @param[in] first delta_i, the first sample of a pair.
/// @param[in] second delta_i+1, the second one; first + second at most 2^31.
/// @return the transformed symbol gamma.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the equation of 121 3.4.2
[[nodiscard]] inline std::uint64_t second_extension_symbol(std::uint32_t first,
                                                           std::uint32_t second) noexcept {
    return triangular_number(std::uint64_t{first} + second) + second;
}

} // namespace ccsds123::block_adaptive

#endif // CCSDS123X0B2_BLOCK_ADAPTIVE_CODE_OPTIONS_HPP
