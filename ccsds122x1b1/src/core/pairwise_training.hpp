// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_PAIRWISE_TRAINING_HPP
#define CCSDS122X1B1_CORE_PAIRWISE_TRAINING_HPP

// Hardware-ready core (C++17). The training parameters B and C of a pairwise operation, calculated
// as the standard says they should be (4.5.4.3.3, equations 36 to 39): exact scaled variances and
// covariance of the two input sequences, in 128 bits.
//
// Ranges: a sequence has at most 2^22 samples (a region has at most
// F N_X = 2^21) and every sample is below 2^35 in magnitude (samples of n + U <= 31 bits grow by at
// most 3 bits through the multilevel structure). Then every sum and every scaled variance fits 128
// bits with room for the shifts of equations 38 and 39 (below 2^125).

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/pairwise_weights.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>
#include <ccsds122x1b1/core/wide_int.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// Largest number of samples of a sequence that training accepts: 2^22.
inline constexpr unsigned kTrainingSampleCountBits = 22U;
/// A sample that training accepts is below 2^35 in magnitude.
inline constexpr unsigned kTrainingSampleBits = 35U;

/// The sums over a pair of sequences that equation 36 needs.
struct PairStatistics {
    std::uint64_t count = 0; ///< N
    Wide sum_x;              ///< sum of x_i
    Wide sum_y;              ///< sum of y_i
    Wide sum_xx;             ///< sum of x_i^2
    Wide sum_yy;             ///< sum of y_i^2
    Wide sum_xy;             ///< sum of x_i y_i
};

/// The training parameters.
struct PairTraining {
    std::int32_t b = 1;
    std::int32_t c = 0;
};

namespace internal {

/// Asserts the ranges that training accepts.
///
/// @param[in] count the number of samples after the addition.
/// @param[in] x the sample of the primary sequence.
/// @param[in] y the sample of the secondary sequence.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two sequences
constexpr void assert_training_range([[maybe_unused]] std::uint64_t count,
                                     [[maybe_unused]] std::int64_t x,
                                     [[maybe_unused]] std::int64_t y) noexcept {
    [[maybe_unused]] const std::int64_t limit = power_of_two(kTrainingSampleBits);
    assert(count <= (std::uint64_t{1} << kTrainingSampleCountBits));
    assert(x > -limit && x < limit && y > -limit && y < limit);
}

} // namespace internal

/// Adds one pair of samples to the sums.
///
/// @param[in,out] stats the sums.
/// @param[in] x a sample of the primary sequence, below 2^35 in magnitude.
/// @param[in] y the sample of the secondary sequence at the same position.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two sequences
constexpr void add_to_statistics(PairStatistics &stats, std::int64_t x, std::int64_t y) noexcept {
    ++stats.count;
    internal::assert_training_range(stats.count, x, y);
    stats.sum_x = wide_add(stats.sum_x, wide_from_int64(x));
    stats.sum_y = wide_add(stats.sum_y, wide_from_int64(y));
    stats.sum_xx = wide_add(stats.sum_xx, wide_mul_int64(x, x));
    stats.sum_yy = wide_add(stats.sum_yy, wide_mul_int64(y, y));
    stats.sum_xy = wide_add(stats.sum_xy, wide_mul_int64(x, y));
}

namespace internal {

/// N times a sum of products minus the product of two sums.
///
/// @param[in] count N.
/// @param[in] sum_products the sum of a_i b_i.
/// @param[in] sum_a the sum of a_i.
/// @param[in] sum_b the sum of b_i.
/// @return N sum_products - sum_a sum_b.
[[nodiscard]] constexpr Wide scaled_moment(std::uint64_t count, const Wide &sum_products,
                                           const Wide &sum_a, const Wide &sum_b) noexcept {
    return wide_sub(wide_mul(Wide(0U, count), sum_products), wide_mul(sum_a, sum_b));
}

} // namespace internal

/// @req 4.5.4.3.1 Equation 36.
/// @param[in] stats the sums.
/// @return N sum x_i^2 - (sum x_i)^2.
[[nodiscard]] constexpr Wide scaled_variance_x(const PairStatistics &stats) noexcept {
    return internal::scaled_moment(stats.count, stats.sum_xx, stats.sum_x, stats.sum_x);
}

/// @req 4.5.4.3.1 Equation 36.
/// @param[in] stats the sums.
/// @return N sum y_i^2 - (sum y_i)^2.
[[nodiscard]] constexpr Wide scaled_variance_y(const PairStatistics &stats) noexcept {
    return internal::scaled_moment(stats.count, stats.sum_yy, stats.sum_y, stats.sum_y);
}

/// @req 4.5.4.3.1 Equation 36.
/// @param[in] stats the sums.
/// @return N sum x_i y_i - (sum x_i)(sum y_i).
[[nodiscard]] constexpr Wide scaled_covariance(const PairStatistics &stats) noexcept {
    return internal::scaled_moment(stats.count, stats.sum_xy, stats.sum_x, stats.sum_y);
}

/// @req 4.5.4.3.3 a) Equation 37.
/// @param[in] covariance the scaled covariance.
/// @return 1 when it is above zero, else -1.
[[nodiscard]] constexpr std::int32_t training_b(const Wide &covariance) noexcept {
    return wide_less(Wide(), covariance) ? 1 : -1;
}

/// @req 4.5.4.3.3 b), c) Equations 38 and 39.
/// @param[in] variance_x the scaled variance of the primary sequence.
/// @param[in] variance_y the scaled variance of the secondary sequence.
/// @param[in] covariance the scaled covariance.
/// @param[in] omega the precision, 9 to 16.
/// @param[in] kind balanced (equation 38) or unbalanced (equation 39).
/// @return C, in -2^(Omega-2) to 2^(Omega-2) - 1.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the three moments of equation 36
[[nodiscard]] constexpr std::int32_t training_c(const Wide &variance_x, const Wide &variance_y,
                                                const Wide &covariance, unsigned omega,
                                                PairKind kind) noexcept {
    assert(is_valid_omega(omega));
    const bool balanced = kind == PairKind::Balanced;
    const Wide scaled_x = balanced ? variance_x : wide_shift_left(variance_x, 1U);
    const Wide difference = wide_sub(scaled_x, variance_y);
    if (wide_equal(covariance, Wide())) {
        return wide_less(difference, Wide()) ? min_training_c(omega) : max_training_c(omega);
    }
    const Wide magnitude = wide_magnitude(covariance);
    const unsigned shift = balanced ? omega - 5U : omega - 4U;
    const Wide divisor =
        balanced ? magnitude : wide_floor_shift_right(wide_mul(Wide(0U, 181U), magnitude), 7U);
    const Wide quotient = wide_floor_div(wide_shift_left(difference, shift), divisor);
    if (wide_less(quotient, wide_from_int64(min_training_c(omega)))) {
        return min_training_c(omega);
    }
    if (wide_less(wide_from_int64(max_training_c(omega)), quotient)) {
        return max_training_c(omega);
    }
    return static_cast<std::int32_t>(wide_to_int64(quotient));
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// B and C from the sums, as the standard says they should be calculated.
///
/// @req 4.5.4.3.3
/// @param[in] stats the sums.
/// @param[in] omega the precision, 9 to 16.
/// @param[in] kind balanced or unbalanced.
/// @return B and C.
[[nodiscard]] constexpr PairTraining train_pair(const PairStatistics &stats, unsigned omega,
                                                PairKind kind) noexcept {
    const Wide covariance = scaled_covariance(stats);
    PairTraining out;
    out.b = training_b(covariance);
    out.c = training_c(scaled_variance_x(stats), scaled_variance_y(stats), covariance, omega, kind);
    return out;
}

/// B and C from two sequences.
///
/// @tparam Sample int32_t or int64_t.
/// @req 4.5.4.3
/// @param[in] x the primary sequence, 1 to 2^22 samples below 2^35 in magnitude.
/// @param[in] y the secondary sequence, as many samples.
/// @param[in] omega the precision, 9 to 16.
/// @param[in] kind balanced or unbalanced.
/// @return B and C.
template <typename Sample>
[[nodiscard]] inline PairTraining train_pair_sequences(ArrayView<const Sample> x,
                                                       ArrayView<const Sample> y, unsigned omega,
                                                       PairKind kind) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_capacity(y.size(), x.size());
    PairStatistics stats;
    for (std::size_t i = 0; i < x.size(); ++i) {
        add_to_statistics(stats, x[i], y[i]);
    }
    return train_pair(stats, omega, kind);
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_PAIRWISE_TRAINING_HPP
