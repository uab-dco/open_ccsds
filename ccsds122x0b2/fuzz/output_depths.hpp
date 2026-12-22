// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_depths defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): BitDepthAC_Block and BitDepthAC (equations 13
// and 14), BitDepthDC (equation 12) and the coding of the sequence of AC bit depths (4.4), checked
// by decoding it (reference_gaggle.hpp). Input format: format_depths.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_DEPTHS_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_DEPTHS_HPP

#include <ccsds122x0b2/core/ac_depth_coder.hpp>

#include "format_depths.hpp"
#include "output_dc.hpp"
#include "output_gaggle.hpp"
#include "reference_gaggle.hpp"
#include "simple_bit_sink.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// Equation 13, by its definition: the smallest d with 2^d >= 1 + max |x|.
///
/// @param[in] largest max |x|.
/// @return d.
inline unsigned literal_ac_depth(std::int64_t largest) {
    unsigned d = 0;
    while ((std::int64_t{1} << d) < 1 + largest) {
        ++d;
    }
    return d;
}

/// Codes the AC bit depths of a segment with the core and checks the result.
///
/// @param[in] in a case that is not Every.
/// @return the output text.
inline std::string check_depths(const inputfmt::depths::Input &in) {
    const auto blocks = static_cast<std::uint32_t>(in.blocks.size());
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(blocks), 0);
    const ccsds122::ArrayView<std::int32_t> view(storage.data(), storage.size());
    const ccsds122::SegmentBuffer segment(view, blocks);
    std::vector<unsigned> depths;
    unsigned depth_ac = 0;
    unsigned depth_dc = 1;
    for (std::uint32_t m = 0; m < blocks; ++m) {
        segment.coefficient(m, 0) = in.blocks[m].dc;
        segment.coefficient(m, in.blocks[m].position) = in.blocks[m].ac;
        const std::int64_t magnitude =
            in.blocks[m].ac < 0 ? -std::int64_t{in.blocks[m].ac} : in.blocks[m].ac;
        depths.push_back(literal_ac_depth(magnitude));
        require(ccsds122::block_ac_bit_depth(segment, m) == depths.back());
        depth_ac = std::max(depth_ac, depths.back());
        depth_dc = std::max(depth_dc, literal_dc_depth(in.blocks[m].dc));
    }
    require(ccsds122::segment_bit_depth_ac(segment) == depth_ac);
    require(ccsds122::segment_bit_depth_dc(segment) == depth_dc);

    SimpleBitSink sink;
    ccsds122::encode_ac_depths(segment, depth_ac, in.optimum, sink);
    const std::string bits = sink.text();
    if (depth_ac == 0) {
        require(bits.empty());
    } else if (depth_ac == 1) {
        require(bits.size() == blocks);
        for (std::uint32_t m = 0; m < blocks; ++m) {
            require((bits[m] == '1') == (depths[m] == 1));
        }
    } else {
        unsigned n = 0; // equation 21: the smallest N with 2^N >= 1 + BitDepthAC
        while ((1U << n) < 1U + depth_ac) {
            ++n;
        }
        require(ccsds122::ac_depth_bits(depth_ac) == n);
        const reference122::Decoded decoded =
            reference122::decode_differences(bits, 0, blocks, n, 0, (std::int64_t{1} << n) - 1);
        require(decoded.ok && decoded.used == bits.size());
        require(decoded.values.size() == depths.size());
        for (std::size_t i = 0; i < depths.size(); ++i) {
            require(decoded.values[i] == depths[i]);
        }
        inputfmt::gaggle::Input as_gaggle;
        as_gaggle.n = n;
        as_gaggle.optimum = in.optimum;
        for (const unsigned d : depths) {
            as_gaggle.values.push_back(static_cast<std::int32_t>(d));
        }
        require(check_sequence(as_gaggle) == bits);
    }
    std::string text =
        "dc=" + std::to_string(depth_dc) + " ac=" + std::to_string(depth_ac) + " depths=";
    for (std::size_t i = 0; i < depths.size(); ++i) {
        text += (i == 0 ? "" : ",") + std::to_string(depths[i]);
    }
    text += "\n";
    text += bits;
    text += "\n";
    return text;
}

/// The checks of the case of kind Every: BitDepthAC_Block of every small magnitude and of the
/// extremes, and many segments.
inline void check_everything_depths() {
    for (std::int64_t magnitude = 0; magnitude <= 2100; ++magnitude) {
        require(literal_ac_depth(magnitude) ==
                ccsds122::bit_width_of(static_cast<std::uint64_t>(magnitude)));
    }
    Seeded seeded(13);
    for (unsigned round = 0; round < 2000; ++round) {
        inputfmt::depths::Input in;
        in.optimum = (round & 1U) != 0U;
        const std::size_t count = 1 + seeded.next() % 40;
        const unsigned limit = 1 + static_cast<unsigned>(seeded.next() % 31); // depths up to this
        for (std::size_t i = 0; i < count; ++i) {
            inputfmt::depths::BlockContent block;
            block.position = 1 + static_cast<unsigned>(seeded.next() % 63);
            const std::int64_t magnitude =
                static_cast<std::int64_t>(seeded.next() % (std::uint64_t{1} << limit));
            block.ac =
                static_cast<std::int32_t>((seeded.next() & 1U) != 0U ? -magnitude : magnitude);
            block.dc = static_cast<std::int32_t>(seeded.next()) >> (seeded.next() % 32);
            in.blocks.push_back(block);
        }
        static_cast<void>(check_depths(in));
    }
    inputfmt::depths::Input extreme;
    extreme.blocks.assign(3, inputfmt::depths::BlockContent{});
    extreme.blocks[0].ac = INT32_MAX;
    extreme.blocks[1].ac = INT32_MIN + 1;
    extreme.blocks[1].dc = INT32_MIN;
    extreme.blocks[2].dc = INT32_MAX;
    static_cast<void>(check_depths(extreme));
}

/// @param[in] input the bytes of a case of fuzz_depths.
/// @return the output of the case.
inline std::string depths_output(std::span<const std::uint8_t> input) {
    const inputfmt::depths::Input in = inputfmt::depths::parse(input);
    if (in.every) {
        check_everything_depths();
        return "all segments consistent\n";
    }
    return check_depths(in);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_DEPTHS_HPP
