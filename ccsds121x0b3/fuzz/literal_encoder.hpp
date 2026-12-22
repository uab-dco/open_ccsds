// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The coder of CCSDS 121.0-B-3 written out literally, bit by bit as text: every coded data set of
// every option is built as a string following 5.2, all options are always evaluated, the choice
// follows 3.7, and the zero-block runs are found with explicit segment boundaries (3.5). It shares
// no code with the core and is slow on purpose. It follows the core's interpretation of the
// standard: the independent reference model is in reference/. Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_LITERAL_ENCODER_HPP
#define CCSDS121X0B3_FUZZ_LITERAL_ENCODER_HPP

#include <ccsds121x0b3/core/params.hpp>

#include "literal_primitives.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace literal121 {

/// One coded data set: the name of its option and its bits as text.
struct Cds {
    std::string option;
    std::string bits;
};

/// @param[in] value a number below 2^width.
/// @param[in] width 0 to 32.
/// @return value as width characters '0' and '1'.
[[nodiscard]] inline std::string bits_of(std::uint64_t value, unsigned width) {
    std::string text;
    for (unsigned i = width; i != 0U; --i) {
        text.push_back(((value >> (i - 1U)) & 1U) != 0U ? '1' : '0');
    }
    return text;
}

/// The preprocessed block of the input and what goes with it.
struct Block {
    std::vector<std::uint64_t> delta; ///< J values; the first is 0 for a reference sample
    bool reference = false;
    std::int64_t reference_sample = 0;
};

/// @param[in] p valid parameters.
/// @param[in] samples the input, a whole number of blocks.
/// @return its blocks after the preprocessor of 4.2 to 4.4, written from the wording of the text.
[[nodiscard]] inline std::vector<Block> preprocess(const ccsds121::Params &p,
                                                   const std::vector<std::int64_t> &samples) {
    std::vector<Block> blocks;
    const std::size_t j = p.block_size;
    for (std::size_t first = 0; first < samples.size(); first += j) {
        Block block;
        const std::size_t block_index = first / j;
        block.reference = p.preprocessor == ccsds121::PreprocessorMode::UnitDelay &&
                          block_index % p.reference_interval == 0U;
        block.reference_sample = samples[first];
        for (std::size_t i = first; i < first + j; ++i) {
            const std::int64_t x = samples[i];
            std::int64_t predicted = 0;
            if (p.preprocessor == ccsds121::PreprocessorMode::UnitDelay) {
                predicted = (block.reference && i == first) ? x : samples[i - 1U];
            }
            const std::int64_t delta = p.preprocessor == ccsds121::PreprocessorMode::Absent
                                           ? x
                                           : map(predicted, x, p.resolution, p.sense);
            block.delta.push_back(static_cast<std::uint64_t>(delta));
        }
        blocks.push_back(block);
    }
    return blocks;
}

/// @param[in] block a block.
/// @return whether it is an all-zeros block (3.5.1: the first sample of a block with a reference
///         sample is not looked at).
[[nodiscard]] inline bool all_zeros(const Block &block) {
    for (std::size_t i = block.reference ? 1U : 0U; i < block.delta.size(); ++i) {
        if (block.delta[i] != 0U) {
            return false;
        }
    }
    return true;
}

/// An FS codeword with more zeros than this makes its coded data set longer than the no-compression
/// one (which has at most 6 + 64 * 32 = 2054 bits), so that option is never the shortest and, as
/// it cannot tie either, the model does not build it (it would need gigabytes of text).
inline constexpr std::uint64_t kLongestUsefulFs = 4096;

/// The coded data sets of every single-block option for a block, 5.2.3 to 5.2.6, except those that
/// cannot be chosen because they hold a codeword of more than kLongestUsefulFs zeros.
///
/// @param[in] column the column of table 5-1, 0 to 4.
/// @param[in] p parameters.
/// @param[in] block the block.
/// @return pairs (option name, bits) in the order of 3.7.4: no-compression, second extension,
///         k = 0, 1, ... (only those with an ID in the column).
[[nodiscard]] inline std::vector<Cds> all_options(std::size_t column, const ccsds121::Params &p,
                                                  const Block &block) {
    const unsigned n = p.resolution;
    const std::string reference = block.reference
                                      ? bits_of(static_cast<std::uint64_t>(block.reference_sample) &
                                                    ((std::uint64_t{1} << n) - 1U),
                                                n)
                                      : "";
    const std::size_t first = block.reference ? 1U : 0U;
    std::vector<Cds> options;
    // No-compression: the coded samples as they are.
    {
        std::string body;
        for (std::size_t i = first; i < block.delta.size(); ++i) {
            body += bits_of(block.delta[i], n);
        }
        options.push_back({"no-compression", id_text(column, 32) + reference + body});
    }
    // Second extension: delta_1 = 0 for a block with a reference sample.
    {
        std::string body;
        bool useful = true;
        for (std::size_t j = 0; j < block.delta.size(); j += 2U) {
            const std::uint64_t d1 = (j == 0U && block.reference) ? 0U : block.delta[j];
            const std::uint64_t d2 = block.delta[j + 1U];
            const std::uint64_t sum = d1 + d2;
            if (sum > 90U) { // gamma >= 4186 for a sum of 91
                useful = false;
                break;
            }
            body += fs_text(sum * (sum + 1U) / 2U + d2);
        }
        if (useful) {
            options.push_back({"second-extension", id_text(column, 1) + reference + body});
        }
    }
    // The split-sample options: all the FS parts, then all the low parts.
    for (std::size_t k = 0; k < 30U; ++k) {
        const std::string id = id_text(column, 2U + k);
        if (id.empty()) {
            continue;
        }
        std::string high;
        std::string low;
        bool useful = true;
        for (std::size_t i = first; i < block.delta.size(); ++i) {
            if ((block.delta[i] >> k) > kLongestUsefulFs) {
                useful = false;
                break;
            }
            high += fs_text(block.delta[i] >> k);
            low +=
                bits_of(block.delta[i] & ((std::uint64_t{1} << k) - 1U), static_cast<unsigned>(k));
        }
        if (useful) {
            options.push_back({"k" + std::to_string(k), id + reference + high + low});
        }
    }
    return options;
}

/// The whole coder.
///
/// @param[in] p valid parameters.
/// @param[in] samples the input, a whole number of blocks (the caller pads).
/// @return the coded data sets in order.
[[nodiscard]] inline std::vector<Cds> encode(const ccsds121::Params &p,
                                             const std::vector<std::int64_t> &samples) {
    const std::vector<Block> blocks = preprocess(p, samples);
    const std::size_t column = column_index(p.resolution, p.restricted);
    const std::size_t count = blocks.size();
    const std::size_t r = p.reference_interval;
    std::vector<Cds> out;
    for (std::size_t base = 0; base < count; base += r) { // each interval
        const std::size_t interval_end = std::min(base + r, count);
        for (std::size_t start = base; start < interval_end; start += 64U) { // each segment
            const std::size_t end = std::min(start + 64U, interval_end);
            std::size_t i = start;
            while (i < end) {
                if (all_zeros(blocks[i])) {
                    std::size_t j = i;
                    while (j < end && all_zeros(blocks[j])) {
                        ++j;
                    }
                    const auto run = static_cast<unsigned>(j - i);
                    const std::string reference =
                        blocks[i].reference
                            ? bits_of(static_cast<std::uint64_t>(blocks[i].reference_sample) &
                                          ((std::uint64_t{1} << p.resolution) - 1U),
                                      p.resolution)
                            : "";
                    const bool ros = j == end && run >= 5U;
                    out.push_back(
                        {"zero-block", id_text(column, 0) + reference +
                                           (ros ? std::string("00001") : zero_table_text(run))});
                    i = j;
                    continue;
                }
                // The shortest option; on a tie the first in the order of 3.7.4.
                const std::vector<Cds> options = all_options(column, p, blocks[i]);
                std::size_t best = 0;
                for (std::size_t o = 1; o < options.size(); ++o) {
                    if (options[o].bits.size() < options[best].bits.size()) {
                        best = o;
                    }
                }
                out.push_back(options[best]);
                ++i;
            }
        }
    }
    return out;
}

/// @param[in] p valid parameters.
/// @param[in] samples any number of samples.
/// @return the samples with what the standard asks the user to append (2.2): samples that
///         preprocess to zero, to make a whole number of blocks.
[[nodiscard]] inline std::vector<std::int64_t> pad(const ccsds121::Params &p,
                                                   std::vector<std::int64_t> samples) {
    const std::int64_t fill =
        (p.preprocessor == ccsds121::PreprocessorMode::UnitDelay && !samples.empty())
            ? samples.back()
            : 0;
    while (samples.size() % p.block_size != 0U) {
        samples.push_back(fill);
    }
    return samples;
}

} // namespace literal121

#endif // CCSDS121X0B3_FUZZ_LITERAL_ENCODER_HPP
