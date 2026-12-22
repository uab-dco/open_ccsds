// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_DC_CODER_HPP
#define CCSDS122X0B2_CORE_DC_CODER_HPP

// Hardware-ready core (C++17). The initial coding of the DC coefficients of a segment (4.3): the
// quantization factor, the quantized coefficients coded with the gaggle coder, and the additional
// bit planes of the DC coefficients.

#include <ccsds122x0b2/core/bit_sink.hpp>
#include <ccsds122x0b2/core/dc_tables.hpp>
#include <ccsds122x0b2/core/gaggle_coder.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>

#include <cstdint>

namespace ccsds122 {

/// The quantization of the DC coefficients of a segment.
struct DcQuantization {
    unsigned q_prime = 0U; ///< q' of table 4-8
    unsigned q = 0U; ///< q of equation 15: the number of least significant bits not coded here
    unsigned n = 1U; ///< N of equation 17: the number of bits of a quantized coefficient
};

/// @req 4.3.1.2, 4.3.1.3, 4.3.2.1 table 4-8, eq. 15 and 17.
///
/// @param[in] bit_depth_dc BitDepthDC of the segment, 1 to 32.
/// @param[in] bit_depth_ac BitDepthAC of the segment, 0 to 31.
/// @param[in] bit_shift_ll3 BitShift(LL3), 0 to 3.
/// @return q', q = max(q', BitShift(LL3)) and N = max(BitDepthDC - q, 1), at most 10.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the standard
[[nodiscard]] constexpr DcQuantization dc_quantization(unsigned bit_depth_dc, unsigned bit_depth_ac,
                                                       unsigned bit_shift_ll3) noexcept {
    DcQuantization result;
    result.q_prime = dc_quantization_prime(bit_depth_dc, bit_depth_ac);
    result.q = result.q_prime > bit_shift_ll3 ? result.q_prime : bit_shift_ll3;
    result.n = bit_depth_dc > result.q ? bit_depth_dc - result.q : 1U;
    return result;
}

/// @req 4.3.3.1 The number of additional bit planes of the DC coefficients, which follow the
/// quantized ones: q - max{BitDepthAC, BitShift(LL3)} when q is larger, else none.
///
/// @param[in] quantization the quantization of the segment.
/// @param[in] bit_depth_ac BitDepthAC of the segment.
/// @param[in] bit_shift_ll3 BitShift(LL3).
/// @return the number of planes.
[[nodiscard]] constexpr unsigned dc_additional_planes(const DcQuantization &quantization,
                                                      unsigned bit_depth_ac,
                                                      unsigned bit_shift_ll3) noexcept {
    const unsigned lowest = bit_depth_ac > bit_shift_ll3 ? bit_depth_ac : bit_shift_ll3;
    return quantization.q > lowest ? quantization.q - lowest : 0U;
}

/// @req 4.1 Bit b of the two's complement representation of a DC coefficient.
///
/// @param[in] c a DC coefficient.
/// @param[in] plane b, 0 to 63 (above the width of the coefficient it is the sign).
/// @return 0 or 1.
[[nodiscard]] constexpr std::uint32_t dc_bit(std::int32_t c, unsigned plane) noexcept {
    internal::assert_in_range(plane, 0U, 63U);
    return static_cast<std::uint32_t>((static_cast<std::uint64_t>(std::int64_t{c}) >> plane) & 1U);
}

/// @req 4.3 Codes the DC coefficients of a segment: the quantized coefficients c'_m =
/// floor(c_m / 2^q) (4.3.2: the bits themselves when N = 1, else the gaggle coder with
/// xmin = -2^(N-1) and xmax = 2^(N-1) - 1), then the additional planes (4.3.3): the bit of each
/// coefficient, from plane q - 1 down to max{BitDepthAC, BitShift(LL3)}, plane by plane, block by
/// block, uncoded.
///
/// @tparam Sink a bit sink.
/// @param[in] segment the segment.
/// @param[in] bit_depth_dc BitDepthDC of the segment (segment_bit_depth_dc).
/// @param[in] bit_depth_ac BitDepthAC of the segment (segment_bit_depth_ac).
/// @param[in] bit_shift_ll3 BitShift(LL3).
/// @param[in] optimum whether the code option is selected optimally (OptDCSelect).
/// @param[in,out] sink receives the bits.
template <class Sink>
void encode_dc(const SegmentBuffer &segment, unsigned bit_depth_dc, unsigned bit_depth_ac,
               unsigned bit_shift_ll3, bool optimum, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink is not a bit sink");
    const DcQuantization quantization = dc_quantization(bit_depth_dc, bit_depth_ac, bit_shift_ll3);
    const auto quantized = [&segment, &quantization](std::uint32_t m) noexcept {
        return static_cast<std::int32_t>(
            floor_div_pow2(segment.coefficient(m, 0U), quantization.q));
    };
    if (quantization.n == 1U) {
        encode_single_bits(segment.block_count(), quantized, sink);
    } else {
        DifferenceParams params;
        params.n = quantization.n;
        params.xmin = -static_cast<std::int32_t>(std::uint32_t{1} << (quantization.n - 1U));
        params.xmax = static_cast<std::int32_t>((std::uint32_t{1} << (quantization.n - 1U)) - 1U);
        params.optimum = optimum;
        encode_differences(segment.block_count(), params, quantized, sink);
    }
    const unsigned planes = dc_additional_planes(quantization, bit_depth_ac, bit_shift_ll3);
    for (unsigned k = 0U; k < planes; ++k) {
        const unsigned plane = quantization.q - 1U - k;
        for (std::uint32_t m = 0U; m < segment.block_count(); ++m) {
            sink.write_bits(dc_bit(segment.coefficient(m, 0U), plane), 1U);
        }
    }
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_DC_CODER_HPP
