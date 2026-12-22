// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_BPE_ENCODER_HPP
#define CCSDS122X0B2_CORE_BPE_ENCODER_HPP

// Hardware-ready core (C++17). The bit plane coder of a segment (4.5): for each bit plane from
// BitDepthAC - 1 down to 0, stage 0 (the bit of each DC coefficient), stages 1 to 3 (the words of
// bpe_words.hpp, entropy coded with a code option chosen for each word length in each gaggle of 16
// blocks) and stage 4 (refinement bits), each stage over all the blocks before the next.
//
// Code options (4.5.3.3). In a gaggle and a plane, all the words of one length (2, 3 or 4 bits),
// from any kind and any of stages 1 to 3, share one option: the one with the fewest bits, ties to
// the uncoded option and then to the smallest number. The identifier of the option goes
// just before the first code word of that length of the gaggle in the order of the coded stream,
// that is, in the first of the stages 1, 2 and 3 that has such a word, before its first word in
// block order. The costs are those of the whole gaggle, including words that the
// quality limit or the byte limit cut off (4.5.3.3.4).

#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/bit_sink.hpp>
#include <ccsds122x0b2/core/bpe_tables.hpp>
#include <ccsds122x0b2/core/bpe_words.hpp>
#include <ccsds122x0b2/core/dc_coder.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>
#include <ccsds122x0b2/core/status.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// What the bit plane coder needs to know besides the coefficients.
struct BitPlaneParams {
    unsigned bit_depth_ac = 0U; ///< BitDepthAC of the segment: the first plane is bit_depth_ac - 1
    unsigned dc_q = 0U;         ///< q: the DC bits of the planes below q are coded in stage 0
    SubbandWeights weights;     ///< the weights (BitShift of every subband)
    unsigned stop_plane = 0U;   ///< BitPlaneStop: the plane after which coding ends
    unsigned stop_stage = 4U;   ///< the stage (1 to 4) of that plane after which coding ends
};

namespace internal {

/// The numbers of the code options of the tables, by length 2, 3, 4: for each, the options that
/// exist and the uncoded one.
inline constexpr std::array<std::array<unsigned, 4>, 3> kOptionsOfLength = {
    {{{0U, 1U, 99U, 99U}}, {{0U, 1U, 3U, 99U}}, {{0U, 1U, 2U, 3U}}}};

/// The bits of the words of a gaggle under each option: [length - 2][option number].
using OptionCosts = std::array<std::array<std::uint32_t, 4>, 3>;

/// Per gaggle and plane: for each word length the cost of every option, and the stage of the
/// first word of that length.
struct GaggleAnalysis {
    OptionCosts cost{};                    ///< [length - 2][option number], bits
    std::array<unsigned, 3> first_stage{}; ///< 0 when no word of that length
    std::array<unsigned, 3> option{};      ///< the option chosen, by length
    unsigned stage = 0U;                   ///< the stage being visited
};

/// @param[in] cost the bits of the words of a gaggle under each option, by length (the costs
/// of a GaggleAnalysis).
/// @param[in] length 2 to 4.
/// @return the option with the fewest bits: ties to the uncoded option, then to the smallest
/// (4.5.3.3.4, 4.5.3.3.5).
[[nodiscard]] constexpr unsigned choose_option(const OptionCosts &cost, unsigned length) noexcept {
    const unsigned index = length - 2U;
    unsigned best = uncoded_option(length);
    for (const unsigned option : kOptionsOfLength[index]) {
        if (option != 99U && cost[index][option] < cost[index][best]) {
            best = option;
        }
    }
    return best;
}

/// Adds the bits of one word under every option of its length to the costs of its gaggle.
///
/// @param[in,out] cost the costs.
/// @param[in] length 2 to 4.
/// @param[in] symbol the symbol of the word.
constexpr void add_word_cost(OptionCosts &cost, unsigned length, unsigned symbol) noexcept {
    const unsigned index = length - 2U;
    for (const unsigned option : kOptionsOfLength[index]) {
        if (option != 99U) {
            cost[index][option] += symbol_code(length, option, symbol).length;
        }
    }
}

/// Visitor that adds up the cost of every option for every word.
struct CostVisitor {
    GaggleAnalysis &analysis;

    /// @param[in] kind the kind of the word.
    /// @param[in] length 2 to 4.
    /// @param[in] value the word.
    void entropy(WordKind kind, unsigned length, unsigned value) noexcept {
        const unsigned index = length - 2U;
        if (analysis.first_stage[index] == 0U) {
            analysis.first_stage[index] = analysis.stage;
        }
        const unsigned symbol = symbol_of_word(kind, length, value);
        assert_precondition(symbol != kNoSymbol);
        add_word_cost(analysis.cost, length, symbol);
    }

    /// Bits that are not entropy coded cost the same under every option.
    void raw(unsigned /*value*/, unsigned /*count*/) const noexcept {}
};

/// Visitor that writes the words of a stage with the options of a gaggle.
template <class Sink> struct EmitVisitor {
    Sink &sink;
    const GaggleAnalysis &analysis;
    unsigned stage = 0U;
    std::array<bool, 3> identifier_sent{};

    /// @param[in] kind the kind of the word.
    /// @param[in] length 2 to 4.
    /// @param[in] value the word.
    void entropy(WordKind kind, unsigned length, unsigned value) noexcept {
        const unsigned index = length - 2U;
        const unsigned option = analysis.option[index];
        if (!identifier_sent[index] && analysis.first_stage[index] == stage) {
            const CodeWord id = code_option_identifier(length, option);
            sink.write_bits(id.bits, id.length);
            identifier_sent[index] = true;
        }
        const CodeWord code = symbol_code(length, option, symbol_of_word(kind, length, value));
        sink.write_bits(code.bits, code.length);
    }

    /// @param[in] value the bits.
    /// @param[in] count their number.
    void raw(unsigned value, unsigned count) noexcept { sink.write_bits(value, count); }
};

/// Reads the words of stages 1 to 3 of the blocks of one gaggle to find the cost of every code
/// option and the stage in which each word length first appears.
///
/// @param[in] segment the segment.
/// @param[in] first_block the first block of the gaggle.
/// @param[in] count the number of blocks of the gaggle.
/// @param[in] plane the bit plane.
/// @param[in] shifts block_bit_shifts of the weights.
/// @param[in] history the histories of all the blocks.
/// @return the analysis, with the options chosen.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the first block and the count of the gaggle
[[nodiscard]] inline GaggleAnalysis
analyse_gaggle(const SegmentBuffer &segment, std::uint32_t first_block, std::uint32_t count,
               unsigned plane, const std::array<std::uint8_t, kBlockCoefficients> &shifts,
               const ArrayView<BlockHistory> &history) noexcept {
    GaggleAnalysis analysis;
    CostVisitor visitor{analysis};
    for (unsigned stage = 1U; stage <= 3U; ++stage) {
        analysis.stage = stage;
        for (std::uint32_t m = first_block; m < first_block + count; ++m) {
            if (plane < history[m].ac_depth) {
                stage_words(stage, segment, m, plane_types(segment, m, plane, shifts), history[m],
                            visitor);
            }
        }
    }
    for (unsigned length = 2U; length <= 4U; ++length) {
        analysis.option[length - 2U] = choose_option(analysis.cost, length);
    }
    return analysis;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// Stages 1 to 3 of a plane need a stage at a time over all the gaggles: writes one stage.
///
/// @tparam Sink a bit sink.
/// @param[in] segment the segment.
/// @param[in] stage 1 to 3.
/// @param[in] plane the bit plane.
/// @param[in] shifts block_bit_shifts of the weights.
/// @param[in] history the histories of the blocks.
/// @param[in,out] sink receives the bits.
template <class Sink>
void encode_stage(const SegmentBuffer &segment, unsigned stage, unsigned plane,
                  const std::array<std::uint8_t, kBlockCoefficients> &shifts,
                  const ArrayView<BlockHistory> &history, Sink &sink) noexcept {
    const std::uint32_t blocks = segment.block_count();
    for (std::uint32_t first = 0U; first < blocks; first += kGaggleBlocks) {
        const std::uint32_t count = blocks - first < kGaggleBlocks ? blocks - first : kGaggleBlocks;
        const GaggleAnalysis analysis =
            analyse_gaggle(segment, first, count, plane, shifts, history);
        EmitVisitor<Sink> visitor{sink, analysis, stage, {}};
        for (std::uint32_t m = first; m < first + count; ++m) {
            if (plane < history[m].ac_depth) {
                stage_words(stage, segment, m, plane_types(segment, m, plane, shifts), history[m],
                            visitor);
            }
        }
    }
}

/// Visitor of stage 4: writes the bits as they are.
template <class Sink> struct RawVisitor {
    Sink &out;

    /// @param[in] value the bits.
    /// @param[in] count their number.
    void raw(unsigned value, unsigned count) noexcept { out.write_bits(value, count); }
};

/// Writes stage 4 of a plane for the blocks that are not exhausted.
///
/// @tparam Sink a bit sink.
/// @param[in] segment the segment.
/// @param[in] plane the bit plane.
/// @param[in] shifts block_bit_shifts of the weights.
/// @param[in] history the histories of the blocks.
/// @param[in,out] sink receives the bits.
template <class Sink>
void encode_stage4(const SegmentBuffer &segment, unsigned plane,
                   const std::array<std::uint8_t, kBlockCoefficients> &shifts,
                   const ArrayView<BlockHistory> &history, Sink &sink) noexcept {
    RawVisitor<Sink> visitor{sink};
    for (std::uint32_t m = 0U; m < segment.block_count(); ++m) {
        if (plane < history[m].ac_depth) {
            stage4_bits(segment, m, plane_types(segment, m, plane, shifts), plane, visitor);
        }
    }
}

} // namespace internal

/// @req 4.5 Codes the bit planes of a segment: from plane bit_depth_ac - 1 to 0, stage 0 for the
/// blocks whose DC bit is in this plane (plane < q and plane >= BitShift(LL3)), stages 1 to 3 for
/// the blocks with plane < BitDepthAC_Block (4.5.1; nothing is coded for the others), and
/// stage 4; each stage is finished for all the blocks before the next begins. Coding ends after
/// stage stop_stage of plane stop_plane, or when the sink is full. When stop_plane is above
/// bit_depth_ac - 1 nothing is coded.
///
/// @tparam Sink a bit sink.
/// @param[in] segment the segment.
/// @param[in] params the parameters; stop_stage 1 to 4.
/// @param[out] history one entry for each block, overwritten (the coder's memory).
/// @param[in,out] sink receives the bits.
/// @return Ok; InsufficientMemory when history has fewer entries than the segment has blocks.
template <class Sink>
[[nodiscard]] Status encode_bit_planes(const SegmentBuffer &segment, const BitPlaneParams &params,
                                       ArrayView<BlockHistory> history, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink is not a bit sink");
    if (history.size() < segment.block_count()) {
        return Status::InsufficientMemory;
    }
    internal::assert_in_range(params.stop_stage, 1U, 4U);
    const std::array<std::uint8_t, kBlockCoefficients> shifts = block_bit_shifts(params.weights);
    const std::uint32_t blocks = segment.block_count();
    for (std::uint32_t m = 0U; m < blocks; ++m) {
        history[m] = BlockHistory{};
        history[m].ac_depth = static_cast<std::uint8_t>(block_ac_bit_depth(segment, m));
    }
    // From plane BitDepthAC - 1 down to BitPlaneStop (none when it is above BitDepthAC - 1).
    for (unsigned next = params.bit_depth_ac; next > params.stop_plane && !sink.full();) {
        --next;
        const unsigned plane = next;
        if (plane < params.dc_q && plane >= shifts[0]) { // stage 0
            for (std::uint32_t m = 0U; m < blocks; ++m) {
                sink.write_bits(dc_bit(segment.coefficient(m, 0U), plane), 1U);
            }
        }
        for (unsigned stage = 1U; stage <= 3U && !sink.full(); ++stage) {
            internal::encode_stage(segment, stage, plane, shifts, history, sink);
            if (plane == params.stop_plane && stage == params.stop_stage) {
                return Status::Ok;
            }
        }
        if (!sink.full()) {
            internal::encode_stage4(segment, plane, shifts, history, sink);
        }
        for (std::uint32_t m = 0U; m < blocks; ++m) { // the history for the next plane
            if (plane < history[m].ac_depth) {
                history[m] = next_history(history[m], plane_types(segment, m, plane, shifts));
            }
        }
    }
    return Status::Ok;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_BPE_ENCODER_HPP
