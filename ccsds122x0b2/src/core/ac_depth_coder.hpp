// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_AC_DEPTH_CODER_HPP
#define CCSDS122X0B2_CORE_AC_DEPTH_CODER_HPP

// Hardware-ready core (C++17). The coding of the AC bit depths of the blocks of a segment (4.4).

#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/bit_sink.hpp>
#include <ccsds122x0b2/core/gaggle_coder.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>

#include <cstdint>

namespace ccsds122 {

/// @req 4.4 eq. 21 The number of bits N of the BitDepthAC_Block values of a segment whose
/// BitDepthAC is 1 or more: ceil(log2(1 + BitDepthAC)).
///
/// @param[in] bit_depth_ac 1 to 31.
/// @return 1 to 5.
[[nodiscard]] constexpr unsigned ac_depth_bits(unsigned bit_depth_ac) noexcept {
    internal::assert_in_range(bit_depth_ac, 1U, kMaxBitDepthAc);
    return bit_width_of(bit_depth_ac);
}

/// @req 4.4 Codes the sequence of BitDepthAC_Block values of a segment: nothing when BitDepthAC is
/// 0; one bit per block when it is 1; otherwise by the procedure of 4.3.2 with N of equation 21,
/// xmin = 0 and xmax = 2^N - 1 (equation 22).
///
/// @tparam Sink a bit sink.
/// @param[in] segment the segment.
/// @param[in] bit_depth_ac BitDepthAC of the segment (segment_bit_depth_ac).
/// @param[in] optimum whether the code option is selected optimally (OptACSelect).
/// @param[in,out] sink receives the bits.
template <class Sink>
void encode_ac_depths(const SegmentBuffer &segment, unsigned bit_depth_ac, bool optimum,
                      Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink is not a bit sink");
    if (bit_depth_ac == 0U) {
        return;
    }
    const auto depth = [&segment](std::uint32_t m) noexcept {
        return static_cast<std::int32_t>(block_ac_bit_depth(segment, m));
    };
    const unsigned n = ac_depth_bits(bit_depth_ac);
    if (n == 1U) {
        encode_single_bits(segment.block_count(), depth, sink);
        return;
    }
    DifferenceParams params;
    params.n = n;
    params.xmin = 0;
    params.xmax = static_cast<std::int32_t>((std::uint32_t{1} << n) - 1U);
    params.optimum = optimum;
    encode_differences(segment.block_count(), params, depth, sink);
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_AC_DEPTH_CODER_HPP
