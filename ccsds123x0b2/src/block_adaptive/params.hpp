// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BLOCK_ADAPTIVE_PARAMS_HPP
#define CCSDS123X0B2_BLOCK_ADAPTIVE_PARAMS_HPP

// Hardware-ready code (C++17). The parameters of the block-adaptive coder and their ranges.
// Clauses named "121 x" are of CCSDS 121.0-B-2, "123 x" of CCSDS 123.0-B-2.

#include "status.hpp"

#include <cstdint>

namespace ccsds123::block_adaptive {

/// @req 123 5.4.3.4.2.3 Smallest resolution n, in bits: n = D, and D is at least 2.
inline constexpr unsigned kMinResolution = 2U;
/// @req 121 3.1.4 Largest resolution n, in bits.
inline constexpr unsigned kMaxResolution = 32U;
/// @req 121 3.1.4 Largest block size J; the others are 8, 16 and 32.
inline constexpr unsigned kMaxBlockSize = 64U;
/// @req 121 4.3 123 5.4.3.4.2.5 Largest reference sample interval r, in blocks; the smallest is 1.
inline constexpr unsigned kMaxReferenceSampleInterval = 4096U;
/// @req 121 3.4.3.2 Number of blocks s of a segment of the zero-block option. The standard only
/// recommends this value, and neither a parameter nor a header field of CCSDS 123.0-B-2 carries
/// it, so it is fixed here.
inline constexpr unsigned kSegmentBlocks = 64U;

/// The parameters of the coder.
struct Params {
    std::uint8_t resolution = 16;                   ///< n, 2 to 32; the dynamic range D of 123
    std::uint8_t block_size = 16;                   ///< J: 8, 16, 32 or 64
    std::uint16_t reference_sample_interval = 4096; ///< r, 1 to 4096
    /// The Restricted set of code options instead of the Basic one (121 5.1.2.1). The two sets
    /// differ only for n <= 4; with a larger n this flag has no effect (121 table 5-1).
    bool restricted_code_options = false;
};

/// @req 121 3.1.4 4.3 5.1.2.1 123 5.4.3.4.2.3 5.4.3.4.2.4 5.4.3.4.2.5 5.4.3.4.2.6
///
/// @param[in] params parameters with any values.
/// @return Status::Ok or Status::InvalidParameter.
[[nodiscard]] inline Status validate_params(const Params &params) noexcept {
    const unsigned n = params.resolution;
    if (n < kMinResolution || n > kMaxResolution) {
        return Status::InvalidParameter;
    }
    const unsigned j = params.block_size;
    if (j != 8U && j != 16U && j != 32U && j != kMaxBlockSize) {
        return Status::InvalidParameter;
    }
    const unsigned r = params.reference_sample_interval;
    if (r < 1U || r > kMaxReferenceSampleInterval) {
        return Status::InvalidParameter;
    }
    return Status::Ok;
}

} // namespace ccsds123::block_adaptive

#endif // CCSDS123X0B2_BLOCK_ADAPTIVE_PARAMS_HPP
