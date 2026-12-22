// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_MEAN_SUBTRACT_HPP
#define CCSDS122X1B1_CORE_MEAN_SUBTRACT_HPP

// Hardware-ready core (C++17). The mean-subtraction operation of the POT (4.5.3): the nominal mean
// of a sequence (equation 34, which the standard says it should be but does not require), its
// subtraction (equation 33) and its addition (equation 35).

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// @tparam Sample int32_t or int64_t.
/// @req 4.5.3.3.2 Equation 34.
/// @param[in] x the sequence, 1 to 2^22 samples of at most 2^40 in magnitude.
/// @return floor(sum of x_i / N), the nominal mean.
template <typename Sample>
[[nodiscard]] inline std::int64_t nominal_mean(ArrayView<const Sample> x) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_precondition(x.size() >= 1U);
    std::int64_t sum = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        sum += x[i];
    }
    return floor_div(sum, static_cast<std::int64_t>(x.size()));
}

/// @tparam Sample int32_t or int64_t.
/// @req 4.5.3.2 Equation 33.
/// @param[in,out] x the sequence X on entry, Y = X - m on return; every result must fit Sample.
/// @param[in] mean the mean m.
template <typename Sample>
inline void subtract_mean(ArrayView<Sample> x, std::int64_t mean) noexcept {
    static_assert(is_transform_sample<Sample>);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const std::int64_t value = static_cast<std::int64_t>(x[i]) - mean;
        internal::assert_fits_sample<Sample>(value);
        x[i] = static_cast<Sample>(value);
    }
}

/// @tparam Sample int32_t or int64_t.
/// @req 4.5.3.4 Equation 35.
/// @param[in,out] y the sequence Y on entry, X = Y + m on return; every result must fit Sample.
/// @param[in] mean the mean m.
template <typename Sample> inline void add_mean(ArrayView<Sample> y, std::int64_t mean) noexcept {
    static_assert(is_transform_sample<Sample>);
    for (std::size_t i = 0; i < y.size(); ++i) {
        const std::int64_t value = static_cast<std::int64_t>(y[i]) + mean;
        internal::assert_fits_sample<Sample>(value);
        y[i] = static_cast<Sample>(value);
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_MEAN_SUBTRACT_HPP
