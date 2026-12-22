// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_SHIFT_STAGE_HPP
#define CCSDS122X1B1_CORE_SHIFT_STAGE_HPP

// Hardware-ready core (C++17). The upshift stage (3.2.2) and the downshift stage (3.2.3), and
// their informative inverses. U and D are validated with validate_shifts() (cube_params.hpp);
// here they are only required to be at most 15.
//
// An upshifted sample has at most n + U <= 31 bits, so it fits int32_t. A transformed sample T
// can have 33 bits before the downshift, so the downshift takes int64_t; the downshifted sample
// has at least D - 1 bits fewer (3.2.3 note 2) and is asserted to fit int32_t.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// @req 3.2.2 Equation 11.
/// @param[in] sample a sample I of the input image.
/// @param[in] upshift U, 0 to 15.
/// @return 2^U * sample; it must fit int32_t, which holds for every sample of n <= 16 bits.
[[nodiscard]] constexpr std::int32_t upshift_sample(std::int32_t sample,
                                                    unsigned upshift) noexcept {
    internal::assert_precondition(upshift <= kMaxShift);
    const std::int64_t product = static_cast<std::int64_t>(sample) * power_of_two(upshift);
    internal::assert_fits_sample<std::int32_t>(product);
    return static_cast<std::int32_t>(product);
}

/// @req 3.2.3 Equation 13.
/// @param[in] transformed a sample T of the transformed image.
/// @param[in] downshift D, 0 to 15.
/// @return [2^-D * T]: the nearest integer, an exact half toward zero; it must fit int32_t.
[[nodiscard]] constexpr std::int32_t downshift_sample(std::int64_t transformed,
                                                      unsigned downshift) noexcept {
    internal::assert_precondition(downshift <= kMaxShift);
    const std::int64_t result = round_tie_zero_shift(transformed, downshift);
    internal::assert_fits_sample<std::int32_t>(result);
    return static_cast<std::int32_t>(result);
}

/// @req 3.2.3 Equation 13, for a T that may leave the range of the 2D coder (the AAT, whose
/// dynamic range the user bounds, G120.3 5.2.4).
/// @param[in] transformed a sample T of the transformed image.
/// @param[in] downshift D, 0 to 15.
/// @param[in] low the smallest value that the result may have.
/// @param[in] high the largest value that the result may have; both fit int32_t.
/// @param[out] result [2^-D * T] when the function returns true; unchanged otherwise.
/// @return whether [2^-D * T] is from `low` to `high`.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two ends of a range
[[nodiscard]] constexpr bool downshift_sample_in_range(std::int64_t transformed, unsigned downshift,
                                                       std::int64_t low, std::int64_t high,
                                                       std::int32_t &result) noexcept {
    internal::assert_precondition(downshift <= kMaxShift);
    const std::int64_t value = round_tie_zero_shift(transformed, downshift);
    if (value < low || value > high) {
        return false;
    }
    internal::assert_fits_sample<std::int32_t>(value);
    result = static_cast<std::int32_t>(value);
    return true;
}

/// @req 3.2.2 note 2, equation 12 (informative).
/// @param[in] upshifted a sample of the upshifted image.
/// @param[in] upshift U, 0 to 15.
/// @return [2^-U * upshifted], which is the original sample when the argument is a multiple of
///         2^U.
[[nodiscard]] constexpr std::int32_t inverse_upshift_sample(std::int32_t upshifted,
                                                            unsigned upshift) noexcept {
    internal::assert_precondition(upshift <= kMaxShift);
    return static_cast<std::int32_t>(round_tie_zero_shift(upshifted, upshift));
}

/// @req 3.2.3 note 3, equation 14 (informative, approximate: D > 0 loses information).
/// @param[in] downshifted a sample T of the downshifted image.
/// @param[in] downshift D, 0 to 15.
/// @return 2^D * downshifted.
[[nodiscard]] constexpr std::int64_t inverse_downshift_sample(std::int32_t downshifted,
                                                              unsigned downshift) noexcept {
    internal::assert_precondition(downshift <= kMaxShift);
    return static_cast<std::int64_t>(downshifted) * power_of_two(downshift);
}

/// The upshift of a vector of samples.
///
/// @req 3.2.2 Equation 11.
/// @param[in] input the samples I; every product must fit int32_t.
/// @param[out] output at least as many elements as the input. It may be the same array as the
///             input; partial overlap is not allowed.
/// @param[in] upshift U, 0 to 15.
inline void upshift_samples(ArrayView<const std::int32_t> input, ArrayView<std::int32_t> output,
                            unsigned upshift) noexcept {
    internal::assert_capacity(output.size(), input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        output[i] = upshift_sample(input[i], upshift);
    }
}

/// The downshift of a vector of samples.
///
/// @req 3.2.3 Equation 13.
/// @param[in] input the samples T; every result must fit int32_t.
/// @param[out] output at least as many elements as the input.
/// @param[in] downshift D, 0 to 15.
inline void downshift_samples(ArrayView<const std::int64_t> input, ArrayView<std::int32_t> output,
                              unsigned downshift) noexcept {
    internal::assert_capacity(output.size(), input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        output[i] = downshift_sample(input[i], downshift);
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_SHIFT_STAGE_HPP
