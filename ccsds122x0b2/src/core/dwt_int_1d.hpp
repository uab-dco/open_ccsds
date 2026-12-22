// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_DWT_INT_1D_HPP
#define CCSDS122X0B2_CORE_DWT_INT_1D_HPP

// Hardware-ready core (C++17). The one-dimensional single-level 9/7 integer DWT (3.3.2, equations
// 5 and 6) and its inverse (3.4.2, equations 10 and 11), with the boundary forms exactly as
// written in the standard. The brackets of the equations are floors. Intermediate values are
// 64-bit; the results are stored in 32 bits, which the limits of table 3-1 assure.

#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/strided_view.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// @req 3.3.1.2 Smallest N (half the length of the signal) for which the boundary forms of
/// equations 5 and 6 are defined: the forms for j = N - 2 use x[2N - 6].
inline constexpr std::size_t kMinDwtHalfLength = 3U;

namespace internal {

/// Asserts the lengths of the arrays of a 1-D transform.
///
/// @param[in] n the length of the low-pass array.
/// @param[in] high_size the length of the high-pass array.
/// @param[in] signal_size the length of the signal.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the three lengths of a transform
constexpr void assert_dwt_lengths([[maybe_unused]] std::size_t n,
                                  [[maybe_unused]] std::size_t high_size,
                                  [[maybe_unused]] std::size_t signal_size) noexcept {
    assert(n >= kMinDwtHalfLength && high_size == n && signal_size == 2U * n);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// The bracket of the odd samples (interior form of equations 5 and 11):
/// floor(9/16 near - 1/16 far + 1/2).
///
/// @param[in] near_sum the sum of the two nearest even samples.
/// @param[in] far_sum the sum of the two next even samples.
/// @return the floor.
[[nodiscard]] constexpr std::int64_t odd_prediction(std::int64_t near_sum,
                                                    std::int64_t far_sum) noexcept {
    return floor_div_pow2(9 * near_sum - far_sum + 8, 4U);
}

/// The bracket of the last odd sample (equations 5 and 11, form for j = N - 1):
/// floor(9/8 near - 1/8 far + 1/2).
///
/// @param[in] near_value the even sample next to it.
/// @param[in] far_value the next even sample.
/// @return the floor.
[[nodiscard]] constexpr std::int64_t last_odd_prediction(std::int64_t near_value,
                                                         std::int64_t far_value) noexcept {
    return floor_div_pow2(9 * near_value - far_value + 4, 3U);
}

/// The bracket of the even samples (equations 6 and 10): floor(-(d_sum) / 4 + 1/2).
///
/// @param[in] d_sum D[j-1] + D[j].
/// @return the floor.
[[nodiscard]] constexpr std::int64_t even_update(std::int64_t d_sum) noexcept {
    return floor_div_pow2(2 - d_sum, 2U);
}

/// The bracket of the first even sample (equations 6 and 10, form for j = 0):
/// floor(-D[0] / 2 + 1/2).
///
/// @param[in] d0 D[0].
/// @return the floor.
[[nodiscard]] constexpr std::int64_t first_even_update(std::int64_t d0) noexcept {
    return floor_div_pow2(1 - d0, 1U);
}

/// Stores a result in a 32-bit coefficient. For the coefficients that the forward transform gives
/// (they fit, 3.2.1; fuzz_dwt_int and fuzz_dwt2d compare every result with a 64-bit
/// reference) and for the inverse of them the value is exact. For input that no forward transform
/// can give (a decoded stream of a compressor that is not conforming, or damaged) it wraps modulo
/// 2^32, as a 32-bit datapath does, so that such a stream gives an image and not a failure.
///
/// @param[in] value the result.
/// @return the value modulo 2^32 as a 32-bit integer.
[[nodiscard]] constexpr std::int32_t to_coefficient(std::int64_t value) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(value)));
}

} // namespace internal

/// @req 3.3.2 eq. 5, 6 The single-level 1-D integer DWT of a signal of 2N samples.
///
/// @param[in] x the signal x[0] to x[2N - 1], 2N = size(); N at least kMinDwtHalfLength; each
/// sample small enough that the results fit in 32 bits. Must not overlap high or low.
/// @param[out] low the low-pass coefficients C[0] to C[N - 1]; size N.
/// @param[out] high the high-pass coefficients D[0] to D[N - 1]; size N.
inline void dwt_int_forward_1d(const StridedView<const std::int32_t> &x,
                               const StridedView<std::int32_t> &low,
                               const StridedView<std::int32_t> &high) noexcept {
    const std::size_t n = low.size();
    internal::assert_dwt_lengths(n, high.size(), x.size());
    const auto v = [&x](std::size_t i) noexcept -> std::int64_t { return x[i]; };

    // Equation 5, D[j] first.
    high[0] = internal::to_coefficient(v(1) - internal::odd_prediction(v(0) + v(2), v(2) + v(4)));
    for (std::size_t j = 1U; j + 3U <= n; ++j) { // j = 1 to N - 3
        high[j] = internal::to_coefficient(
            v(2U * j + 1U) -
            internal::odd_prediction(v(2U * j) + v(2U * j + 2U), v(2U * j - 2U) + v(2U * j + 4U)));
    }
    high[n - 2U] = internal::to_coefficient(
        v(2U * n - 3U) -
        internal::odd_prediction(v(2U * n - 4U) + v(2U * n - 2U), v(2U * n - 6U) + v(2U * n - 2U)));
    high[n - 1U] = internal::to_coefficient(
        v(2U * n - 1U) - internal::last_odd_prediction(v(2U * n - 2U), v(2U * n - 4U)));

    // Equation 6, C[j] from the D values.
    low[0] = internal::to_coefficient(v(0) - internal::first_even_update(high[0]));
    for (std::size_t j = 1U; j < n; ++j) {
        low[j] = internal::to_coefficient(
            v(2U * j) - internal::even_update(std::int64_t{high[j - 1U]} + high[j]));
    }
}

/// @req 3.4.2 eq. 10, 11 The inverse of dwt_int_forward_1d: the even samples first, from C and D
/// (equation 10), then the odd samples from the even ones and D (equation 11).
///
/// @param[in] low the low-pass coefficients C[0] to C[N - 1]; N = size(), at least
/// kMinDwtHalfLength.
/// @param[in] high the high-pass coefficients D[0] to D[N - 1]; size N.
/// @param[out] x the signal x[0] to x[2N - 1]; size 2N; must not overlap low or high.
inline void dwt_int_inverse_1d(const StridedView<const std::int32_t> &low,
                               const StridedView<const std::int32_t> &high,
                               const StridedView<std::int32_t> &x) noexcept {
    const std::size_t n = low.size();
    internal::assert_dwt_lengths(n, high.size(), x.size());
    const auto v = [&x](std::size_t i) noexcept -> std::int64_t { return x[i]; };

    // Equation 10, the even samples.
    x[0] = internal::to_coefficient(std::int64_t{low[0]} + internal::first_even_update(high[0]));
    for (std::size_t j = 1U; j < n; ++j) {
        x[2U * j] = internal::to_coefficient(
            std::int64_t{low[j]} + internal::even_update(std::int64_t{high[j - 1U]} + high[j]));
    }

    // Equation 11, the odd samples.
    x[1] = internal::to_coefficient(std::int64_t{high[0]} +
                                    internal::odd_prediction(v(0) + v(2), v(2) + v(4)));
    for (std::size_t j = 1U; j + 3U <= n; ++j) { // j = 1 to N - 3
        x[2U * j + 1U] = internal::to_coefficient(
            std::int64_t{high[j]} +
            internal::odd_prediction(v(2U * j) + v(2U * j + 2U), v(2U * j - 2U) + v(2U * j + 4U)));
    }
    x[2U * n - 3U] = internal::to_coefficient(
        std::int64_t{high[n - 2U]} +
        internal::odd_prediction(v(2U * n - 4U) + v(2U * n - 2U), v(2U * n - 6U) + v(2U * n - 2U)));
    x[2U * n - 1U] = internal::to_coefficient(
        std::int64_t{high[n - 1U]} + internal::last_odd_prediction(v(2U * n - 2U), v(2U * n - 4U)));
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_DWT_INT_1D_HPP
