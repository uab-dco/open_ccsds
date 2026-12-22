// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_RECONSTRUCTION_HPP
#define CCSDS122X0B2_RECONSTRUCTION_HPP

// INFORMATIVE. The choice of a reconstructed value for a DWT coefficient of which only some bits
// were received is not part of the standard (120.1-G-3 4.4.1: "The Recommendation does not mandate
// any particular DWT coefficient reconstruction strategy"). The baseline of 4.4 is the default of
// this library, and it is labeled as informative wherever it is chosen:
// Reconstruction::Informative.
//
// The decoder (core/segment_decoder.hpp) gives the decoded value v (the unknown bits set to zero)
// and the number L of unknown least significant bits of each weighted coefficient. The result is
// the coefficient after the weight is removed (3.9.2), ready for the inverse DWT.

#include <ccsds122x0b2/core/integer_math.hpp>

#include <cmath>
#include <cstdint>

namespace ccsds122 {

/// How the coefficients of which some bits are unknown are reconstructed.
enum class Reconstruction : std::uint8_t {
    Truncated,   ///< the unknown bits are zero
    Informative, ///< the baseline of 120.1-G-3 4.4 (DEFAULT; informative, not in the standard)
};

/// @req (informative) G120.1 4.4.2 A DC coefficient of the integer DWT, weight removed.
///
/// @param[in] value the decoded weighted value, a multiple of 2^L (or of 2^shift when L is 0).
/// @param[in] unknown_bits L, the unknown least significant bits (those below `shift` are known).
/// @param[in] shift BitShift of LL3, 0 to 3.
/// @param[in] mode the reconstruction.
/// @return c* + 2^(b*-1) for b* = max(L - shift, 0) > 0, else c*, with c* = value / 2^shift (the
/// larger of the two integers closest to the mean, 4.4.2).
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the value, its unknown bits and the shift
[[nodiscard]] constexpr std::int64_t reconstruct_dc_integer(std::int32_t value,
                                                            unsigned unknown_bits, unsigned shift,
                                                            Reconstruction mode) noexcept {
    const std::int64_t known = floor_div_pow2(value, shift);
    const unsigned unknown = unknown_bits > shift ? unknown_bits - shift : 0U;
    if (mode == Reconstruction::Truncated || unknown == 0U) {
        return known;
    }
    return known + power_of_two(unknown - 1U);
}

/// @req (informative) G120.1 4.4.3 An AC coefficient of the integer DWT, weight removed.
///
/// @param[in] value the decoded weighted value; 0 when the sign is not known.
/// @param[in] unknown_bits L.
/// @param[in] shift BitShift of the subband, 0 to 3.
/// @param[in] mode the reconstruction.
/// @return 0 for an unknown sign; else sign * (a* + 2^(b*-1) - 1) for b* = max(L - shift, 0) > 0
/// and sign * a* otherwise, with a* = |value| / 2^shift (the smaller magnitude of the two
/// integers closest to the mean, 4.4.3).
[[nodiscard]] constexpr std::int64_t reconstruct_ac_integer(std::int32_t value,
                                                            unsigned unknown_bits, unsigned shift,
                                                            Reconstruction mode) noexcept {
    if (value == 0) {
        return 0;
    }
    const std::int64_t wide = value;
    const std::int64_t magnitude = floor_div_pow2(wide < 0 ? -wide : wide, shift);
    const unsigned unknown = unknown_bits > shift ? unknown_bits - shift : 0U;
    const std::int64_t refined = (mode == Reconstruction::Informative && unknown != 0U)
                                     ? magnitude + power_of_two(unknown - 1U) - 1
                                     : magnitude;
    return wide < 0 ? -refined : refined;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// @req (informative) G120.1 4.4.2 A DC coefficient of the Float DWT.
///
/// @param[in] value the decoded value.
/// @param[in] unknown_bits b, 0 to 32.
/// @param[in] mode the reconstruction.
/// @return c + 2^(b-1) - 1/2, the midpoint of [c - 1/2, c + 2^b - 1/2] (c for b = 0), or c.
[[nodiscard]] inline double reconstruct_dc_float(std::int32_t value, unsigned unknown_bits,
                                                 Reconstruction mode) noexcept {
    if (mode == Reconstruction::Truncated) {
        return value;
    }
    return value + std::ldexp(1.0, static_cast<int>(unknown_bits) - 1) - 0.5;
}

/// @req (informative) G120.1 4.4.3 An AC coefficient of the Float DWT.
///
/// @param[in] value the decoded value; 0 when the sign is not known.
/// @param[in] unknown_bits b.
/// @param[in] mode the reconstruction.
/// @return 0 for an unknown sign; else sign * (a + 2^(b-1) - 1/2), the midpoint of the interval of
/// the magnitude.
[[nodiscard]] inline double reconstruct_ac_float(std::int32_t value, unsigned unknown_bits,
                                                 Reconstruction mode) noexcept {
    if (value == 0) {
        return 0.0;
    }
    if (mode == Reconstruction::Truncated) {
        return value;
    }
    const double magnitude = std::abs(static_cast<double>(value)) +
                             std::ldexp(1.0, static_cast<int>(unknown_bits) - 1) - 0.5;
    return value < 0 ? -magnitude : magnitude;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_RECONSTRUCTION_HPP
