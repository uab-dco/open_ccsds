// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_PARAMS_HPP
#define CCSDS124X0B1_CORE_PARAMS_HPP

// Hardware-ready core (C++17). The user parameters of CCSDS 124.0-B-1 and their ranges. The
// initial mask M0 (3.3.1) is a vector of F bits that is given to Encoder::init.

#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/status.hpp>

#include <cstdint>

namespace ccsds124 {

/// The parameters of one cycle, that is, of one input vector (3.3.2).
struct CycleParams {
    std::uint8_t robustness = 0U; ///< R_t, minimum required effective robustness level, 0 to 7
    bool new_mask = false;        ///< p_t, the new mask flag
    bool send_mask = false;       ///< f_t, the send mask flag; true when t <= R_t
    bool uncompressed = false;    ///< r_t, the uncompressed flag; true when t <= R_t
};

/// @req 3.2 Checks a vector length.
///
/// @param[in] length F.
/// @return Status::Ok, or Status::InvalidParameter when F is outside 1 to 2^16 - 1.
[[nodiscard]] constexpr Status validate_vector_length(std::uint32_t length) noexcept {
    return length >= kMinVectorLength && length <= kMaxVectorLength ? Status::Ok
                                                                    : Status::InvalidParameter;
}

/// @req 3.3.2 Checks the parameters of one cycle.
///
/// The standard says that f_t and r_t "shall be" 1 when t <= R_t, with the R_t of the same cycle.
/// The core does not change what it is given: it refuses any other value (to force the values
/// instead, this is the one place to change).
///
/// @param[in] params the parameters.
/// @param[in] cycle the time index t of the cycle, or any value from 15 upwards for a t of 15 or
///            more (R_t is at most 7, so the answer is the same).
/// @return Status::Ok, or Status::InvalidParameter.
[[nodiscard]] constexpr Status validate_cycle_params(const CycleParams &params,
                                                     unsigned cycle) noexcept {
    if (params.robustness > kMaxRobustness) {
        return Status::InvalidParameter; // 3.3.2 a
    }
    const bool both_flags = params.send_mask && params.uncompressed;
    if (cycle <= params.robustness && !both_flags) {
        return Status::InvalidParameter; // 3.3.2 c and d
    }
    return Status::Ok;
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_PARAMS_HPP
