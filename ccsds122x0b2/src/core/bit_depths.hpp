// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_BIT_DEPTHS_HPP
#define CCSDS122X0B2_CORE_BIT_DEPTHS_HPP

// Hardware-ready core (C++17). BitDepthDC, BitDepthAC_Block and BitDepthAC of a segment (4.1,
// equations 12 to 14).

#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>

#include <cstdint>

namespace ccsds122 {

/// @req 4.1 eq. 12 The number of bits needed to write a DC coefficient in two's complement:
/// 1 + ceil(log2 |c|) for c < 0 and 1 + ceil(log2 (1 + c)) for c >= 0.
///
/// @param[in] c a DC coefficient.
/// @return 1 to 32.
[[nodiscard]] constexpr unsigned dc_bit_depth_of(std::int32_t c) noexcept {
    // ceil(log2(1 + c)) is the bit width of c, and ceil(log2 |c|) the bit width of |c| - 1 = ~c.
    const std::int64_t magnitude_part = c < 0 ? -std::int64_t{c} - 1 : std::int64_t{c};
    return 1U + bit_width_of(static_cast<std::uint64_t>(magnitude_part));
}

/// @req 4.1 eq. 12 BitDepthDC of a segment: the largest of the values of its DC coefficients.
///
/// @param[in] segment a segment.
/// @return 1 to 32.
[[nodiscard]] inline unsigned segment_bit_depth_dc(const SegmentBuffer &segment) noexcept {
    unsigned depth = 1U;
    for (std::uint32_t m = 0U; m < segment.block_count(); ++m) {
        const unsigned block = dc_bit_depth_of(segment.coefficient(m, 0U));
        depth = block > depth ? block : depth;
    }
    return depth;
}

/// @req 4.1 eq. 13 BitDepthAC_Block of a block: ceil(log2(1 + max |x|)) over its 63 AC
/// coefficients.
///
/// @param[in] segment a segment.
/// @param[in] block the block, below block_count().
/// @return 0 to 31 (the magnitudes of AC coefficients are below 2^31, 3.2.1 NOTE).
[[nodiscard]] inline unsigned block_ac_bit_depth(const SegmentBuffer &segment,
                                                 std::uint32_t block) noexcept {
    std::uint64_t largest = 0U;
    for (unsigned i = 1U; i < kBlockCoefficients; ++i) {
        const std::int64_t value = segment.coefficient(block, i);
        const auto magnitude = static_cast<std::uint64_t>(value < 0 ? -value : value);
        largest = magnitude > largest ? magnitude : largest;
    }
    internal::assert_precondition(largest < (std::uint64_t{1} << 31U));
    return bit_width_of(largest);
}

/// @req 4.1 eq. 14 BitDepthAC of a segment: the largest BitDepthAC_Block.
///
/// @param[in] segment a segment.
/// @return 0 to 31.
[[nodiscard]] inline unsigned segment_bit_depth_ac(const SegmentBuffer &segment) noexcept {
    unsigned depth = 0U;
    for (std::uint32_t m = 0U; m < segment.block_count(); ++m) {
        const unsigned block = block_ac_bit_depth(segment, m);
        depth = block > depth ? block : depth;
    }
    return depth;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_BIT_DEPTHS_HPP
