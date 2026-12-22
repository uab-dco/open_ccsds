// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_DWT_BOUNDS_HPP
#define CCSDS122X0B2_CORE_DWT_BOUNDS_HPP

// Hardware-ready core (C++17). Bounds of the weighted coefficients that the integer DWT can give
// (3.3, 3.5, 3.7, 3.9) for an image of a given depth and sign, for the decoder to refuse a stream
// with a coefficient that no image gives. The bounds are sound (no image goes past them), not
// tight: each one-dimensional transform is bounded from the interval of its input, and the steps
// are composed over rows, columns and levels as if their inputs were independent.

#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/subbands.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// The values from low to high.
struct ValueRange {
    std::int64_t low = 0;
    std::int64_t high = 0;
};

/// The values that the weighted coefficients of each subband can take, in the order of Subband.
/// Both ends are multiples of the weight of the subband.
using CoefficientBounds = std::array<ValueRange, kSubbandCount>;

/// The bound of the coefficients when there is nothing to bound them with (the float DWT, whose
/// values depend on the precision of the arithmetic, 3.3.1.1 NOTE): far beyond 32 bits.
inline constexpr std::int64_t kNoBound = power_of_two(40U);

/// @param[in] low the lowest value.
/// @param[in] high the highest one.
/// @return the range.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two ends, in order
[[nodiscard]] constexpr ValueRange value_range(std::int64_t low, std::int64_t high) noexcept {
    ValueRange range; // designated initializers are not C++17
    range.low = low;
    range.high = high;
    return range;
}

/// @return bounds that refuse nothing.
[[nodiscard]] constexpr CoefficientBounds unbounded_coefficients() noexcept {
    CoefficientBounds bounds{};
    for (ValueRange &range : bounds) {
        // cppcheck-suppress useStlAlgorithm ; std::fill is not constexpr in C++17
        range = value_range(-kNoBound, kNoBound);
    }
    return bounds;
}

/// @req 3.3.2 eq. 5 The high-pass coefficients D of a signal inside a range: D = x - floor(P + 1/2)
/// with P a prediction from even samples of weights 9/16, 9/16, -1/16, -1/16 (or 9/8, -1/8 at
/// the end), so floor(P + 1/2) lies between floor((9 low - high + 4) / 8) and
/// floor((9 high - low + 4) / 8).
///
/// @param[in] x the range of the samples, magnitudes below 2^50.
/// @return a range that holds every D.
[[nodiscard]] constexpr ValueRange high_pass_range(const ValueRange &x) noexcept {
    return value_range(x.low - floor_div_pow2(9 * x.high - x.low + 4, 3U),
                       x.high - floor_div_pow2(9 * x.low - x.high + 4, 3U));
}

/// @req 3.3.2 eq. 6 The low-pass coefficients C of a signal inside a range. As a filter on the
/// samples, C has a DC gain of 1 and negative taps that add up to at most 1/4 (interior and both
/// boundary forms of equations 5 and 6), and the two roundings move it by -3/4 to +1/2.
///
/// @param[in] x the range of the samples, magnitudes below 2^50.
/// @return a range that holds every C: (5 low - high - 3) / 4 to (5 high - low + 2) / 4.
[[nodiscard]] constexpr ValueRange low_pass_range(const ValueRange &x) noexcept {
    return value_range(floor_div_pow2(5 * x.low - x.high - 3, 2U),
                       floor_div_pow2(5 * x.high - x.low + 2, 2U));
}

/// @req 3.2.1, 3.7, 3.9 The bounds of the weighted coefficients of the three-level integer DWT of
/// an image: rows then columns at each level, the next level on the low-low part.
///
/// @param[in] bit_depth R, 1 to 28.
/// @param[in] signed_pixels whether the pixels are two's complement.
/// @param[in] weights the weights in use.
/// @return the bounds of each subband.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): R and the sign, as in the header
[[nodiscard]] constexpr CoefficientBounds
integer_dwt_bounds(unsigned bit_depth, bool signed_pixels, const SubbandWeights &weights) noexcept {
    const std::int64_t half = power_of_two(bit_depth - 1U);
    ValueRange low_low =
        value_range(signed_pixels ? -half : 0, signed_pixels ? half - 1 : 2 * half - 1);
    CoefficientBounds bounds{};
    const auto put = [&bounds, &weights](Subband subband, const ValueRange &range) noexcept {
        const std::int64_t weight = power_of_two(weights.exponent[subband_index(subband)]);
        bounds[subband_index(subband)] = value_range(range.low * weight, range.high * weight);
    };
    for (unsigned level = 1U; level <= 3U; ++level) {
        const ValueRange rows_low = low_pass_range(low_low);
        const ValueRange rows_high = high_pass_range(low_low);
        put(family_subband(0U, level), low_pass_range(rows_high));  // HL: high along the rows
        put(family_subband(1U, level), high_pass_range(rows_low));  // LH: high along the columns
        put(family_subband(2U, level), high_pass_range(rows_high)); // HH
        low_low = low_pass_range(rows_low);
    }
    put(Subband::LL3, low_low);
    return bounds;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_DWT_BOUNDS_HPP
