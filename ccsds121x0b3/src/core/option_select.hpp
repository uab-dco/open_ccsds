// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_OPTION_SELECT_HPP
#define CCSDS121X0B3_CORE_OPTION_SELECT_HPP

// Hardware-ready core (C++17). The code selection of 3.7 for a block that is not all zeros: the
// single-block option with the fewest bits, ID included (3.7.3), and on equal lengths the
// no-compression option, then the second extension, then the smallest k (3.7.4, a "should": the
// one place where the order can be changed is `select_option`). And the same selection seen from
// the decoder: whether a single-block coded data set is one that the selection gives.

#include <ccsds121x0b3/core/block_lengths.hpp>
#include <ccsds121x0b3/core/zero_block.hpp>

#include <cstdint>

namespace ccsds121 {

/// The option chosen for a block and the length of its coded data set.
struct OptionChoice {
    Option option;
    std::uint64_t length = 0U;
};

/// @req 3.7.1 3.7.3 3.7.4 Chooses the option for a block that is not all zeros (3.7.2: an all-zeros
/// block, with or without a reference sample, always takes the zero-block option; the caller does
/// not ask).
///
/// The candidates are the options that the column offers: no-compression, the second extension and
/// the split-sample options k = 0 up to the largest of the column. A candidate replaces the best so
/// far only when it is strictly shorter, and they are tried in the order of 3.7.4: so a tie goes to
/// no-compression, then to the second extension, then to the smaller k.
///
/// @param[in] column the column of table 5-1.
/// @param[in] resolution n.
/// @param[in] block the J preprocessed samples.
/// @param[in] has_reference whether the first sample is the place of a reference sample.
/// @return the option and the length of its coded data set.
[[nodiscard]] constexpr OptionChoice select_option(Column column, std::uint32_t resolution,
                                                   ArrayView<const std::uint32_t> block,
                                                   bool has_reference) noexcept {
    OptionChoice best;
    best.option = make_option(OptionKind::NoCompression, 0U);
    best.length =
        no_compression_length(id_code(column, best.option).width, resolution, block, has_reference);
    const Option extension = make_option(OptionKind::SecondExtension, 0U);
    const std::uint64_t extension_length =
        second_extension_length(id_code(column, extension).width, resolution, block, has_reference);
    if (extension_length < best.length) {
        best.option = extension;
        best.length = extension_length;
    }
    const unsigned count = split_option_count(column);
    for (unsigned k = 0U; k < count; ++k) {
        const Option split = split_option(static_cast<std::uint8_t>(k));
        const std::uint64_t length =
            split_length(id_code(column, split).width, resolution, k, block, has_reference);
        if (length < best.length) {
            best.option = split;
            best.length = length;
        }
    }
    return best;
}

/// @req 3.7.2 3.7.3 3.7.4 Whether an encoder codes a block with a given single-block option: the
/// block is not all zeros (3.7.2: those always take the zero-block option) and the option is the
/// one of `select_option`, so the shortest (3.7.3) and, among equal lengths, the first of 3.7.4.
///
/// The one place of that decision for the decoder: 5.2.1.3
/// allows "a subset of the options at the source" to be implemented and 3.7.4 is a "should", so an
/// encoder with a subset, or with another order, may write coded data sets that are refused here.
///
/// @param[in] column the column of table 5-1.
/// @param[in] resolution n.
/// @param[in] block the J preprocessed samples; with a reference sample the first one is 0.
/// @param[in] has_reference whether the first sample is the place of a reference sample.
/// @param[in] used the option of the coded data set of the block.
/// @return whether the coded data set is accepted.
[[nodiscard]] constexpr bool is_selected_option(Column column, std::uint32_t resolution,
                                                ArrayView<const std::uint32_t> block,
                                                bool has_reference, const Option &used) noexcept {
    return !is_all_zeros_block(block, has_reference) &&
           select_option(column, resolution, block, has_reference).option == used;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_OPTION_SELECT_HPP
