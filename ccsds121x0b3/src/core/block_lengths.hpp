// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_BLOCK_LENGTHS_HPP
#define CCSDS121X0B3_CORE_BLOCK_LENGTHS_HPP

// Hardware-ready core (C++17). The number of bits of the coded data set of a block for each of
// the single-block options (3.2 to 3.4, 3.6, 5.2), counted without writing it. A block is the
// preprocessed samples delta_1 to delta_J; when the block holds a reference sample, delta_1 is the
// place of that sample, it is not coded (4.2.6), and its n bits come after the ID in every
// option (5.2.3 to 5.2.6).
//
// The zero-block option has no length of its own to choose by: a run of all-zeros blocks always
// takes it (3.7.2). Lengths are 64-bit and saturate at kLengthSaturated: the second-extension
// codeword of a pair can have about 2^65 bits.

#include <ccsds121x0b3/core/array_view.hpp>
#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/id_table.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/second_extension.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds121 {

/// A length that means "at least this much": larger than any coded data set that can be chosen.
inline constexpr std::uint64_t kLengthSaturated = ~std::uint64_t{0};

/// @param[in] a a length.
/// @param[in] b a length.
/// @return a + b, or kLengthSaturated when that does not fit.
[[nodiscard]] constexpr std::uint64_t add_lengths(std::uint64_t a, std::uint64_t b) noexcept {
    return a > kLengthSaturated - b ? kLengthSaturated : a + b;
}

/// @param[in] block the J preprocessed samples of a block.
/// @param[in] has_reference whether the first one is the place of a reference sample.
/// @return the number of samples that the options code: J, or J - 1 with a reference sample.
[[nodiscard]] constexpr std::uint64_t coded_sample_count(ArrayView<const std::uint32_t> block,
                                                         bool has_reference) noexcept {
    return block.size() - (has_reference ? 1U : 0U);
}

/// @req 3.2 3.3 5.2.3 The length of the coded data set of the k-th split-sample option (the FS
/// option for k = 0): the ID, the reference sample, an FS codeword of floor(delta / 2^k) for each
/// coded sample, and k bits for each.
///
/// @param[in] id_width the width of the ID of the option.
/// @param[in] resolution n.
/// @param[in] k 0 to 29.
/// @param[in] block the preprocessed samples.
/// @param[in] has_reference whether the first sample is the place of a reference sample.
/// @return the length in bits.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the width of the ID, n and k
[[nodiscard]] constexpr std::uint64_t split_length(unsigned id_width, std::uint32_t resolution,
                                                   unsigned k, ArrayView<const std::uint32_t> block,
                                                   bool has_reference) noexcept {
    internal::assert_at_most(k, kMaxSplitOptions - 1U);
    std::uint64_t length = id_width + (has_reference ? resolution : 0U);
    for (std::size_t i = has_reference ? 1U : 0U; i < block.size(); ++i) {
        length = add_lengths(length, std::uint64_t{block[i] >> k} + 1U + k);
    }
    return length;
}

/// @req 3.4 5.2.6 The length of the coded data set of the second-extension option: the ID, the
/// reference sample, and the FS codeword of gamma for each of the J / 2 pairs, with delta_1 = 0
/// for a block with a reference sample.
///
/// @param[in] id_width the width of the ID of the option.
/// @param[in] resolution n.
/// @param[in] block the preprocessed samples (J of them, J even).
/// @param[in] has_reference whether the first sample is the place of a reference sample.
/// @return the length in bits, saturated.
[[nodiscard]] constexpr std::uint64_t second_extension_length(unsigned id_width,
                                                              std::uint32_t resolution,
                                                              ArrayView<const std::uint32_t> block,
                                                              bool has_reference) noexcept {
    std::uint64_t length = id_width + (has_reference ? resolution : 0U);
    for (std::size_t j = 0; j < block.size(); j += 2U) {
        const std::uint32_t first = (j == 0U && has_reference) ? 0U : block[j];
        const std::uint64_t gamma = gamma_of_pair(first, block[j + 1U]);
        length = add_lengths(length, add_lengths(gamma, 1U));
    }
    return length;
}

/// @req 3.6 5.2.4 The length of the coded data set of the no-compression option: the ID, the
/// reference sample and n bits for each coded sample.
///
/// @param[in] id_width the width of the ID of the option.
/// @param[in] resolution n.
/// @param[in] block the preprocessed samples.
/// @param[in] has_reference whether the first sample is the place of a reference sample.
/// @return the length in bits.
[[nodiscard]] constexpr std::uint64_t no_compression_length(unsigned id_width,
                                                            std::uint32_t resolution,
                                                            ArrayView<const std::uint32_t> block,
                                                            bool has_reference) noexcept {
    return id_width + (has_reference ? resolution : 0U) +
           coded_sample_count(block, has_reference) * resolution;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_BLOCK_LENGTHS_HPP
