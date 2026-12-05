// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_bpe defines for an input, shared by the harness and by the expected-output
// check (main/check_expected.cpp): the bits of the bit plane coder (4.5) for a segment, compared
// with the literal model of literal_bpe.hpp, which builds all the words of the segment, chooses the
// code options by counting the bits of every option and finds the first appearance of a word length
// in a gaggle by scanning the stream. Input format: format_bpe.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_BPE_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_BPE_HPP

#include <ccsds122x0b2/core/bpe_encoder.hpp>

#include "format_bpe.hpp"
#include "literal_bpe.hpp"
#include "output_bpe_words.hpp"
#include "reference_bridge.hpp"
#include "simple_bit_sink.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// Compares the bit planes of the core with those of the independent reference model
/// (reference/segment.hpp), with the quantization factor q that the segment really has (table 4-8)
/// in place of the free one of the case, the stopping point and no byte limit.
///
/// @param[in] in a case that is not Every.
/// @param[in] segment the segment of the case.
/// @param[in] weights the weights of the case.
inline void check_against_reference(const inputfmt::bpe::Input &in,
                                    const ccsds122::SegmentBuffer &segment,
                                    const ccsds122::SubbandWeights &weights) {
    const auto blocks = segment.block_count();
    std::vector<reference::Block> reference_blocks;
    for (std::uint32_t m = 0; m < blocks; ++m) {
        std::array<std::int32_t, 64> values{};
        for (unsigned i = 0; i < 64; ++i) {
            values[i] = segment.coefficient(m, i);
        }
        reference_blocks.push_back(reference_block(values));
    }
    std::array<int, 10> exponents{};
    for (std::size_t i = 0; i < 10; ++i) {
        exponents[i] = weights.exponent[i];
    }
    int depth_dc = 0;
    int depth_ac = 0;
    const reference::CodedBody body =
        reference::code_body(reference_blocks, exponents, false, false,
                             reference::ReadingSwitches(), depth_dc, depth_ac);
    require(static_cast<unsigned>(depth_dc) == ccsds122::segment_bit_depth_dc(segment));
    require(static_cast<unsigned>(depth_ac) == ccsds122::segment_bit_depth_ac(segment));
    ccsds122::BitPlaneParams params;
    params.bit_depth_ac = static_cast<unsigned>(depth_ac);
    params.dc_q = ccsds122::dc_quantization(static_cast<unsigned>(depth_dc), params.bit_depth_ac,
                                            weights.exponent[9])
                      .q;
    params.weights = weights;
    params.stop_plane = in.stop_plane;
    params.stop_stage = in.stop_stage;
    std::vector<ccsds122::BlockHistory> history(blocks);
    SimpleBitSink sink;
    require(ccsds122::encode_bit_planes(segment, params, {history.data(), history.size()}, sink) ==
            ccsds122::Status::Ok);
    std::string expected;
    if (static_cast<int>(in.stop_plane) <= depth_ac - 1) {
        expected =
            body.bits.substr(body.after_ac_depths,
                             body.stage_end[in.stop_plane][in.stop_stage] - body.after_ac_depths);
    }
    require(sink.text() == expected);
}

/// Codes a segment with the core and the literal model.
///
/// @param[in] in a case that is not Every.
/// @param[in] limit the number of bits after which the sink drops bits, 0 for none.
/// @return the coded bits as text.
inline std::string check_planes(const inputfmt::bpe::Input &in, std::uint64_t limit) {
    const auto blocks = static_cast<std::uint32_t>(in.raw.size());
    ccsds122::SubbandWeights weights;
    const std::array<unsigned, 10> exponents = inputfmt::bpe::weight_exponents(in);
    for (std::size_t i = 0; i < 10; ++i) {
        weights.exponent[i] = static_cast<std::uint8_t>(exponents[i]);
    }
    const std::array<std::uint8_t, ccsds122::kBlockCoefficients> shifts =
        ccsds122::block_bit_shifts(weights);
    literal122::Shifts literal_shifts{};
    for (unsigned i = 0; i < 64; ++i) {
        literal_shifts[i] = shifts[i];
    }
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(blocks));
    const ccsds122::ArrayView<std::int32_t> view(storage.data(), storage.size());
    const ccsds122::SegmentBuffer segment(view, blocks);
    std::vector<literal122::Coefficients> literal_blocks(blocks);
    for (std::uint32_t m = 0; m < blocks; ++m) {
        for (unsigned i = 0; i < 64; ++i) {
            segment.coefficient(m, i) = inputfmt::bpe::coefficient(in, m, i);
            literal_blocks[m][i] = segment.coefficient(m, i);
        }
    }
    ccsds122::BitPlaneParams params;
    params.bit_depth_ac = ccsds122::segment_bit_depth_ac(segment);
    params.dc_q = in.dc_q;
    params.weights = weights;
    params.stop_plane = in.stop_plane;
    params.stop_stage = in.stop_stage;
    std::vector<ccsds122::BlockHistory> history(blocks);
    SimpleBitSink sink(limit);
    require(ccsds122::encode_bit_planes(segment, params, {history.data(), history.size()}, sink) ==
            ccsds122::Status::Ok);
    const std::string expected =
        literal122::encode_planes(literal_blocks, literal_shifts, params.bit_depth_ac, in.dc_q,
                                  in.stop_plane, in.stop_stage, limit);
    require(sink.text() == expected);
    if (limit == 0) {
        check_against_reference(in, segment, weights);
    }
    if (blocks > 1) { // memory that is too small is refused
        SimpleBitSink none;
        require(ccsds122::encode_bit_planes(segment, params, {history.data(), blocks - 1}, none) ==
                ccsds122::Status::InsufficientMemory);
    }
    return expected;
}

/// The checks of the case of kind Every: many pseudo-random segments, with all the stops and
/// limits, and the prefix property of the byte limit.
inline void check_everything_planes() {
    Seeded seeded(19);
    for (unsigned round = 0; round < 80; ++round) {
        inputfmt::bpe::Input in;
        in.spread = static_cast<unsigned>(seeded.next() % 12);
        in.stop_plane = round % 4 == 0 ? static_cast<unsigned>(seeded.next() % 14) : 0;
        in.stop_stage = round % 4 == 0 ? 1 + static_cast<unsigned>(seeded.next() % 4) : 4;
        in.dc_q = static_cast<unsigned>(seeded.next() % 16);
        in.weight_mode = static_cast<unsigned>(seeded.next() % 3);
        for (unsigned &e : in.custom) {
            e = static_cast<unsigned>(seeded.next() % 4);
        }
        const std::size_t blocks = round % 5 == 0 ? 1 + seeded.next() % 40 : 1 + seeded.next() % 20;
        const unsigned density = static_cast<unsigned>(seeded.next() % 4);
        in.raw.assign(blocks, std::array<std::int16_t, 64>{});
        for (auto &block : in.raw) {
            for (std::int16_t &value : block) {
                const bool present = density == 0 || seeded.next() % (1U << density) == 0;
                value = present ? static_cast<std::int16_t>(seeded.next()) : std::int16_t{0};
            }
        }
        const std::string full = check_planes(in, 0);
        if (!full.empty()) { // a limit gives a prefix
            const std::uint64_t limit = 1 + seeded.next() % full.size();
            require(check_planes(in, limit) == full.substr(0, limit));
        }
    }
}

/// @param[in] input the bytes of a case of fuzz_bpe.
/// @return the output of the case: the bits.
inline std::string bpe_output(std::span<const std::uint8_t> input) {
    const inputfmt::bpe::Input in = inputfmt::bpe::parse(input);
    if (in.every) {
        check_everything_planes();
        return "all segments consistent\n";
    }
    return check_planes(in, 0) + "\n";
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_BPE_HPP
