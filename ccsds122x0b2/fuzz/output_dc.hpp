// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_dc defines for an input, shared by the harness and by the expected-output
// check (main/check_expected.cpp): BitDepthDC (equation 12), the quantization parameters (table
// 4-8, equations 15 and 17), and the bits of the initial coding of the DC coefficients (4.3),
// checked by decoding them (reference_gaggle.hpp) and by the additional bit planes of 4.3.3. Input
// format: format_dc.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_DC_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_DC_HPP

#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/dc_coder.hpp>

#include "format_dc.hpp"
#include "output_gaggle.hpp"
#include "output_tables.hpp"
#include "reference_dwt.hpp"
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

/// Equation 12, by its definition: the smallest number of bits d such that the value is in
/// [-2^(d-1), 2^(d-1) - 1].
///
/// @param[in] c a value.
/// @return d, 1 to 32.
inline unsigned literal_dc_depth(std::int64_t c) {
    unsigned d = 1;
    while (c < -(std::int64_t{1} << (d - 1)) || c > (std::int64_t{1} << (d - 1)) - 1) {
        ++d;
    }
    return d;
}

/// Bit b of the two's complement representation, by floors.
///
/// @param[in] c a value.
/// @param[in] b the plane.
/// @return 0 or 1.
inline unsigned literal_bit(std::int64_t c, unsigned b) {
    return static_cast<unsigned>(((reference122::floor_div(c, std::int64_t{1} << b) % 2) + 2) % 2);
}

/// Codes a set of DC coefficients with the core and checks the result.
///
/// @param[in] in a case that is not Every.
/// @return the output text.
inline std::string check_dc(const inputfmt::dc::Input &in) {
    const auto blocks = static_cast<std::uint32_t>(in.dc.size());
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(blocks), 0);
    const ccsds122::ArrayView<std::int32_t> view(storage.data(), storage.size());
    const ccsds122::SegmentBuffer segment(view, blocks);
    unsigned expected_depth = 1;
    for (std::uint32_t m = 0; m < blocks; ++m) {
        segment.coefficient(m, 0) = in.dc[m];
        expected_depth = std::max(expected_depth, literal_dc_depth(in.dc[m]));
    }
    const unsigned depth = ccsds122::segment_bit_depth_dc(segment);
    require(depth == expected_depth);
    const unsigned qp = static_cast<unsigned>(
        literal_q_prime(static_cast<int>(depth), static_cast<int>(in.bit_depth_ac)));
    const unsigned q = std::max(qp, in.bit_shift);
    const unsigned n = depth > q ? depth - q : 1U; // equation 17
    const ccsds122::DcQuantization quantization =
        ccsds122::dc_quantization(depth, in.bit_depth_ac, in.bit_shift);
    require(quantization.q_prime == qp && quantization.q == q && quantization.n == n && n <= 10);
    const unsigned lowest = std::max(in.bit_depth_ac, in.bit_shift);
    const unsigned planes = q > lowest ? q - lowest : 0U;
    require(ccsds122::dc_additional_planes(quantization, in.bit_depth_ac, in.bit_shift) == planes);

    SimpleBitSink sink;
    ccsds122::encode_dc(segment, depth, in.bit_depth_ac, in.bit_shift, in.optimum, sink);
    const std::string bits = sink.text();

    // Decode: the quantized coefficients, then the additional planes.
    std::vector<std::int64_t> quantized;
    for (const std::int32_t c : in.dc) {
        // cppcheck-suppress useStlAlgorithm
        quantized.push_back(reference122::floor_div(c, std::int64_t{1} << q));
    }
    std::size_t position = 0;
    if (n == 1) {
        require(bits.size() >= blocks);
        for (std::uint32_t m = 0; m < blocks; ++m) {
            require(quantized[m] == -1 || quantized[m] == 0);
            require((bits[m] == '1') == (quantized[m] == -1));
        }
        position = blocks;
    } else {
        const std::int64_t xmin = -(std::int64_t{1} << (n - 1));
        const std::int64_t xmax = (std::int64_t{1} << (n - 1)) - 1;
        const reference122::Decoded decoded =
            reference122::decode_differences(bits, 0, blocks, n, xmin, xmax);
        require(decoded.ok && decoded.values == quantized);
        position = decoded.used;
        // The option rule, as in fuzz_gaggle.
        inputfmt::gaggle::Input as_gaggle;
        as_gaggle.n = n;
        as_gaggle.is_signed = true;
        as_gaggle.optimum = in.optimum;
        for (const std::int64_t v : quantized) {
            as_gaggle.values.push_back(static_cast<std::int32_t>(v));
        }
        require(check_sequence(as_gaggle) == bits.substr(0, position));
    }
    require(bits.size() == position + std::size_t{planes} * blocks);
    for (unsigned k = 0; k < planes; ++k) {
        const unsigned plane = q - 1 - k;
        for (std::uint32_t m = 0; m < blocks; ++m) {
            require(bits[position + std::size_t{k} * blocks + m] ==
                    (literal_bit(in.dc[m], plane) != 0 ? '1' : '0'));
        }
    }
    std::string text = "depth=" + std::to_string(depth) + " q'=" + std::to_string(qp) +
                       " q=" + std::to_string(q) + " n=" + std::to_string(n) +
                       " planes=" + std::to_string(planes) + "\n";
    text += bits;
    text += "\n";
    return text;
}

/// The checks of the case of kind Every: the depth of every small value, and many segments.
inline void check_everything_dc() {
    for (std::int32_t c = -1100; c <= 1100; ++c) {
        require(ccsds122::dc_bit_depth_of(c) == literal_dc_depth(c));
    }
    for (const std::int32_t c :
         {INT32_MIN, INT32_MIN + 1, INT32_MAX, INT32_MAX - 1, -(1 << 30), (1 << 30) - 1, 1 << 30}) {
        require(ccsds122::dc_bit_depth_of(c) == literal_dc_depth(c));
    }
    Seeded seeded(11);
    for (unsigned round = 0; round < 3000; ++round) {
        inputfmt::dc::Input in;
        in.bit_depth_ac = static_cast<unsigned>(seeded.next() % 32);
        in.bit_shift = static_cast<unsigned>(seeded.next() % 4);
        in.optimum = (round & 1U) != 0U;
        const unsigned scale = static_cast<unsigned>(seeded.next() % 32);
        const std::size_t blocks = 1 + seeded.next() % 40;
        const std::size_t base = seeded.next() % 3; // some rounds hold nearly constant values
        const auto center = static_cast<std::int32_t>(seeded.next()) >> scale;
        for (std::size_t i = 0; i < blocks; ++i) {
            const auto raw = static_cast<std::int32_t>(seeded.next());
            in.dc.push_back(base == 0 ? raw >> scale
                                      : center + static_cast<std::int32_t>(seeded.next() % 7) - 3);
        }
        static_cast<void>(check_dc(in));
    }
}

/// @param[in] input the bytes of a case of fuzz_dc.
/// @return the output of the case.
inline std::string dc_output(std::span<const std::uint8_t> input) {
    const inputfmt::dc::Input in = inputfmt::dc::parse(input);
    if (in.every) {
        check_everything_dc();
        return "all segments consistent\n";
    }
    return check_dc(in);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_DC_HPP
