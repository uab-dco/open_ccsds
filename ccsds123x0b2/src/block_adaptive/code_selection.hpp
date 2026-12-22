// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BLOCK_ADAPTIVE_CODE_SELECTION_HPP
#define CCSDS123X0B2_BLOCK_ADAPTIVE_CODE_SELECTION_HPP

// Hardware-ready code (C++17). The decisions of the encoder. The standard leaves some of them open,
// and two compliant encoders that decide
// them differently produce different bits. All such decisions are in this file, except the segment
// size kSegmentBlocks (params.hpp) and the grouping of all-zeros blocks into the longest runs that
// a segment allows (encoder.hpp). Clauses named "121 x" are of CCSDS 121.0-B-2.

#include "code_options.hpp"
#include "contracts.hpp"
#include "params.hpp"

#include <cstdint>

namespace ccsds123::block_adaptive {

/// The option chosen for a block that is not all zeros.
struct BlockChoice {
    CodeOption option = CodeOption::NoCompression;
    unsigned split_bits = 0;  ///< k, used with CodeOption::SampleSplitting only
    std::uint64_t length = 0; ///< bits of the coded data set, identifier included
};

/// @param[in] block a block.
/// @param[in] size J.
/// @return whether its J samples are all zero. @req 121 3.4.3.1
[[nodiscard]] inline bool is_all_zeros(const Block &block, unsigned size) noexcept {
    std::uint32_t any = 0U;
    for (unsigned i = 0; i < size; ++i) {
        any |= block[i];
    }
    return any == 0U;
}

/// @req 121 5.1.4.2
///
/// @param[in] params valid parameters.
/// @return the length of a coded data set with the no-compression option, L + n J.
[[nodiscard]] inline std::uint64_t no_compression_length(const Params &params) noexcept {
    return id_width(params) + std::uint64_t{params.resolution} * params.block_size;
}

/// The length of a block coded with the second-extension option. A pair whose sum exceeds n J has
/// a codeword that alone is longer than the whole block uncompressed; the length is then not
/// computed (it could exceed 64 bits) and a length that loses against no compression is returned.
/// @req 121 3.4.2 3.6.1 5.1.4.4
///
/// @param[in] params valid parameters.
/// @param[in] block J samples, each below 2^n.
/// @return the length of the coded data set, or a number above no_compression_length() when the
///         option cannot be the shortest one.
[[nodiscard]] inline std::uint64_t second_extension_length(const Params &params,
                                                           const Block &block) noexcept {
    const std::uint64_t largest_sum =
        std::uint64_t{params.resolution} * std::uint64_t{params.block_size};
    std::uint64_t length = id_width(params) + 1U;
    bool too_long = false;
    for (unsigned i = 0; i < params.block_size; i += 2U) {
        const std::uint64_t sum = std::uint64_t{block[i]} + block[i + 1U];
        if (sum > largest_sum) {
            too_long = true;
        } else {
            length += second_extension_symbol(block[i], block[i + 1U]) + 1U;
        }
    }
    return too_long ? no_compression_length(params) + 1U : length;
}

/// @req 121 3.2 3.3.1 5.1.4.1
///
/// @param[in] params valid parameters.
/// @param[in] block J samples, each below 2^n.
/// @param[in] split_bits k, 0 to 29.
/// @return the length of the coded data set with the sample-splitting option k: the identifier, a
///         codeword of (delta >> k) + 1 bits per sample and k split bits per sample.
[[nodiscard]] inline std::uint64_t sample_splitting_length(const Params &params, const Block &block,
                                                           unsigned split_bits) noexcept {
    internal::assert_precondition(split_bits < kMaxResolution);
    std::uint64_t length =
        id_width(params) + std::uint64_t{params.block_size} * (std::uint64_t{split_bits} + 1U);
    for (unsigned i = 0; i < params.block_size; ++i) {
        length += block[i] >> split_bits;
    }
    return length;
}

/// Chooses the option that codes a block in the fewest bits (121 3.6.1). Among options of equal
/// length it follows the recommendation of 121 3.6.2: no compression, else the second extension,
/// else the sample splitting with the smallest k. That order is the order in which the candidates
/// are tried here; a later one wins only if it is strictly shorter. An all-zeros block is not
/// coded here: it belongs to the zero-block option (121 3.4.3.1).
///
/// @param[in] params valid parameters.
/// @param[in] block J samples, each below 2^n, not all zero.
/// @return the chosen option and the length of its coded data set.
[[nodiscard]] inline BlockChoice select_option(const Params &params, const Block &block) noexcept {
    BlockChoice best;
    best.length = no_compression_length(params);
    const std::uint64_t extension_length = second_extension_length(params, block);
    if (extension_length < best.length) {
        best.option = CodeOption::SecondExtension;
        best.length = extension_length;
    }
    const unsigned options = split_option_count(id_width(params));
    for (unsigned k = 0; k < options; ++k) {
        const std::uint64_t length = sample_splitting_length(params, block, k);
        if (length < best.length) {
            best.option = CodeOption::SampleSplitting;
            best.split_bits = k;
            best.length = length;
        }
    }
    return best;
}

/// Whether an encoder codes a block with a given single-block option: the block is not all zeros
/// (121 3.4.3.1: those take the zero-block option) and the option is the one of select_option, so
/// the shortest (121 3.6.1) and, among equal lengths, the first of the order of 121 3.6.2.
///
/// The one place of that decision for the decoder: 121 5.1.2.3 allows "a
/// subset of the options at the source" to be implemented and 121 3.6.2 is a "should", so an
/// encoder with a subset, or with another order, may write coded data sets that are refused here.
///
/// @param[in] params valid parameters.
/// @param[in] block J samples, each below 2^n.
/// @param[in] used the single-block option that codes the block: option and, for sample
///            splitting, split_bits; length is not looked at.
/// @return whether the option is accepted.
[[nodiscard]] inline bool is_selected_option(const Params &params, const Block &block,
                                             const BlockChoice &used) noexcept {
    if (is_all_zeros(block, params.block_size)) {
        return false;
    }
    const BlockChoice chosen = select_option(params, block);
    return used.option == chosen.option &&
           (used.option != CodeOption::SampleSplitting || used.split_bits == chosen.split_bits);
}

/// The codeword of a run of all-zeros blocks. A run that reaches the end of its segment (or of the
/// sequence) and has five or more blocks takes the Remainder-Of-Segment codeword; every other run
/// takes the codeword of its length. @req 121 3.4.3.3 (table 3-2)
///
/// @param[in] count blocks of the run, 1 to 64; below 64 unless it reaches the segment end.
/// @param[in] reaches_segment_end whether the last block of the run is the last one of its
///            segment.
/// @return the number m of the Fundamental Sequence codeword.
[[nodiscard]] inline std::uint32_t zero_run_codeword(unsigned count,
                                                     bool reaches_segment_end) noexcept {
    internal::assert_in_range(count, 1U, kSegmentBlocks);
    if (reaches_segment_end && count >= kMinRemainderOfSegmentBlocks) {
        return kRemainderOfSegmentCodeword;
    }
    internal::assert_precondition(count <= kMaxZeroBlockCodeword);
    return count < kMinRemainderOfSegmentBlocks ? count - 1U : count;
}

} // namespace ccsds123::block_adaptive

#endif // CCSDS123X0B2_BLOCK_ADAPTIVE_CODE_SELECTION_HPP
