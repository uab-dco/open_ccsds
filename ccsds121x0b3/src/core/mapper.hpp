// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_MAPPER_HPP
#define CCSDS121X0B3_CORE_MAPPER_HPP

// Hardware-ready core (C++17). The prediction error mapper of 4.4 and its inverse (the inverse is
// not in the Blue Book; it is the one of the Green Book, CCSDS 120.0-G-4, 5.4).
//
// Samples and predicted values are signed 64-bit integers: they hold the whole range of an n-bit
// sample of either sense, up to n = 32, and the difference of two of them. Preprocessed samples
// delta are 32-bit unsigned.

#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/params.hpp>

#include <cstdint>

namespace ccsds121 {

/// @param[in] exponent 0 to 32.
/// @return 2^exponent as a signed 64-bit integer.
[[nodiscard]] constexpr std::int64_t power_of_two(unsigned exponent) noexcept {
    internal::assert_at_most(exponent, 32U);
    return static_cast<std::int64_t>(std::uint64_t{1} << exponent);
}

/// @req 4.2.6 5.2.2 The n bits of a reference sample as they go into a coded data set: the sample
/// itself for unsigned samples, the two's complement for signed ones, in n bits.
///
/// @param[in] sample the sample, in the range of the samples.
/// @param[in] resolution n, 1 to 32.
/// @return the n bits as a number below 2^n.
[[nodiscard]] constexpr std::uint32_t sample_to_bits(std::int64_t sample,
                                                     std::uint32_t resolution) noexcept {
    internal::assert_in_range(resolution, kMinResolution, kMaxResolution);
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(sample) &
                                      (static_cast<std::uint64_t>(power_of_two(resolution)) - 1U));
}

/// @req 4.2.6 5.2.2 Inverse of sample_to_bits.
///
/// @param[in] bits a number below 2^n.
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense the data sense.
/// @return the sample.
[[nodiscard]] constexpr std::int64_t sample_from_bits(std::uint32_t bits, std::uint32_t resolution,
                                                      Sense sense) noexcept {
    internal::assert_in_range(resolution, kMinResolution, kMaxResolution);
    internal::assert_at_most(bits, static_cast<std::uint64_t>(power_of_two(resolution)) - 1U);
    const std::int64_t value = bits;
    return (sense == Sense::Signed && value >= power_of_two(resolution - 1U))
               ? value - power_of_two(resolution)
               : value;
}

/// @req 4.4 Smallest sample value x_min.
///
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense the data sense.
/// @return 0 for unsigned samples, -2^(n-1) for signed ones.
[[nodiscard]] constexpr std::int64_t sample_min(std::uint32_t resolution, Sense sense) noexcept {
    internal::assert_in_range(resolution, kMinResolution, kMaxResolution);
    return sense == Sense::Unsigned ? std::int64_t{0} : -power_of_two(resolution - 1U);
}

/// @req 4.4 Largest sample value x_max.
///
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense the data sense.
/// @return 2^n - 1 for unsigned samples, 2^(n-1) - 1 for signed ones.
[[nodiscard]] constexpr std::int64_t sample_max(std::uint32_t resolution, Sense sense) noexcept {
    internal::assert_in_range(resolution, kMinResolution, kMaxResolution);
    return sense == Sense::Unsigned ? power_of_two(resolution) - 1
                                    : power_of_two(resolution - 1U) - 1;
}

/// @req 4.4 theta = min(xhat - x_min, x_max - xhat): the distance from the predicted value to the
/// nearer end of the range. It is never equal to the distance to the other end, because the
/// range has an even number of values.
///
/// @param[in] predicted xhat, in the range of the samples.
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense the data sense.
/// @return theta, 0 to 2^(n-1) - 1.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): xhat then n, as in the equation
[[nodiscard]] constexpr std::int64_t theta(std::int64_t predicted, std::uint32_t resolution,
                                           Sense sense) noexcept {
    const std::int64_t below = predicted - sample_min(resolution, sense);
    const std::int64_t above = sample_max(resolution, sense) - predicted;
    internal::assert_not_negative(below);
    internal::assert_not_negative(above);
    return below < above ? below : above;
}

/// @req 4.4 Maps the prediction error to an n-bit nonnegative integer:
/// delta = 2 D for 0 <= D <= theta; 2 |D| - 1 for -theta <= D < 0; theta + |D| otherwise, with
/// D = x - xhat.
///
/// @param[in] predicted xhat, in the range of the samples.
/// @param[in] sample x, in the range of the samples.
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense the data sense.
/// @return delta, 0 to 2^n - 1.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): in the order of the equation, xhat then x
[[nodiscard]] constexpr std::uint32_t map_error(std::int64_t predicted, std::int64_t sample,
                                                std::uint32_t resolution, Sense sense) noexcept {
    internal::assert_in_range(sample, sample_min(resolution, sense), sample_max(resolution, sense));
    const std::int64_t limit = theta(predicted, resolution, sense);
    const std::int64_t error = sample - predicted;
    std::int64_t mapped = 0;
    if (error >= 0 && error <= limit) {
        mapped = 2 * error;
    } else if (error < 0 && error >= -limit) {
        mapped = -2 * error - 1;
    } else {
        mapped = limit + (error < 0 ? -error : error);
    }
    return static_cast<std::uint32_t>(mapped);
}

/// Inverse of map_error (Green Book 5.4): the sample for a preprocessed value and a predicted
/// value. Every value delta below 2^n is the image of exactly one sample.
///
/// For delta <= 2 theta the error is delta / 2 when delta is even and -(delta + 1) / 2 when it is
/// odd. Above that, only one end of the range is left to cover: the error is delta - theta when
/// theta is the distance to the lower end (x_min), and theta - delta when it is the distance to
/// the upper end.
///
/// @req 4.4
/// @param[in] predicted xhat, in the range of the samples.
/// @param[in] delta the preprocessed value, below 2^n.
/// @param[in] resolution n, 1 to 32.
/// @param[in] sense the data sense.
/// @return x, in the range of the samples.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): in the order of the Green Book
[[nodiscard]] constexpr std::int64_t unmap_error(std::int64_t predicted, std::uint32_t delta,
                                                 std::uint32_t resolution, Sense sense) noexcept {
    internal::assert_at_most(delta,
                             static_cast<std::uint64_t>(sample_max(resolution, Sense::Unsigned)));
    const std::int64_t limit = theta(predicted, resolution, sense);
    const std::int64_t mapped = delta;
    std::int64_t error = 0;
    if (mapped <= 2 * limit) {
        error = (mapped % 2 == 0) ? mapped / 2 : -((mapped + 1) / 2);
    } else if (limit == predicted - sample_min(resolution, sense)) {
        error = mapped - limit;
    } else {
        error = limit - mapped;
    }
    return predicted + error;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_MAPPER_HPP
