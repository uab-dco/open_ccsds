// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_AAT_HPP
#define CCSDS122X1B1_CORE_AAT_HPP

// Hardware-ready core (C++17). The affine operation of the AAT (4.6.3): one vector of NZ upshifted
// samples X and the user's matrix Q (NTZ x NZ) and vector V give NTZ transformed samples
//
//     y_j = sum over i of [ q_(j,i) / 2^Psi * (x_i + v_i) ],      equation 86,
//
// with [.] of equation 7 (the nearest integer, an exact half toward zero) applied to every term.
// Every product q (x + v) has up to 64 bits and the sum of NZ <= 2^16 terms up to 80, so the
// products and the sum are `Wide`. The inverse of the AAT is user defined (4.6.3.4) and not here.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/status.hpp>
#include <ccsds122x1b1/core/wide_int.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// @req 4.6.3.2.1 (with table A-5)
/// @param[in] psi the scaling factor Psi.
/// @return Ok when Psi is 0 to 31, else InvalidParameter.
[[nodiscard]] constexpr Status validate_aat_psi(unsigned psi) noexcept {
    return psi <= kMaxPsi ? Status::Ok : Status::InvalidParameter;
}

namespace internal {

// NOLINTBEGIN(bugprone-easily-swappable-parameters): sizes and the scaling factor, as the text
// names them
/// Asserts the memory of an affine operation.
///
/// @param[in] matrix_size the elements of Q.
/// @param[in] vector_size the elements of V.
/// @param[in] input_size the elements of X.
/// @param[in] output_size the elements of Y.
/// @param[in] psi Psi.
constexpr void assert_aat_memory([[maybe_unused]] std::size_t matrix_size,
                                 [[maybe_unused]] std::size_t vector_size,
                                 [[maybe_unused]] std::size_t input_size,
                                 [[maybe_unused]] std::size_t output_size,
                                 [[maybe_unused]] unsigned psi) noexcept {
    assert(input_size >= 1U && input_size <= kMaxBands);
    assert(output_size >= 1U && output_size <= input_size);
    assert(vector_size >= input_size);
    assert(matrix_size >= output_size * input_size);
    assert(psi <= kMaxPsi);
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace internal

/// One output sample of the affine operation, for a Q and V that the user may have chosen so that
/// the sum does not fit.
///
/// @req 4.6.3.3 Equation 86.
/// @param[in] row the NZ elements q(j, 0 .. NZ - 1) of row j of Q.
/// @param[in] offsets the NZ elements of V.
/// @param[in] x the NZ upshifted samples.
/// @param[in] psi Psi, 0 to 31.
/// @param[out] result y_j when the function returns true; unchanged otherwise.
/// @return whether y_j fits `int64_t`.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the row of Q, the vector V and the samples X
[[nodiscard]] inline bool aat_try_output_sample(ArrayView<const std::int32_t> row,
                                                ArrayView<const std::int32_t> offsets,
                                                ArrayView<const std::int32_t> x, unsigned psi,
                                                std::int64_t &result) noexcept {
    Wide sum;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const std::int64_t shifted = static_cast<std::int64_t>(x[i]) + offsets[i];
        const Wide product = wide_mul_int64(row[i], shifted);
        sum = wide_add(sum, round_tie_zero_shift(product, psi));
    }
    if (!wide_fits_int64(sum)) {
        return false;
    }
    result = wide_to_int64(sum);
    return true;
}

/// One output sample of the affine operation.
///
/// @req 4.6.3.3 Equation 86.
/// @param[in] row the NZ elements q(j, 0 .. NZ - 1) of row j of Q.
/// @param[in] offsets the NZ elements of V.
/// @param[in] x the NZ upshifted samples.
/// @param[in] psi Psi, 0 to 31.
/// @return y_j, which must fit `int64_t`.
[[nodiscard]] inline std::int64_t aat_output_sample(ArrayView<const std::int32_t> row,
                                                    ArrayView<const std::int32_t> offsets,
                                                    ArrayView<const std::int32_t> x,
                                                    unsigned psi) noexcept {
    std::int64_t result = 0;
    const bool fits = aat_try_output_sample(row, offsets, x, psi, result);
    internal::assert_precondition(fits);
    return result;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// The affine operation on one vector.
///
/// @req 4.6.3.3 Equation 86.
/// @param[in] matrix Q, NTZ x NZ elements in the order q(0,0), q(0,1), ..., q(0,NZ-1), q(1,0), ...
/// @param[in] offsets V, NZ elements.
/// @param[in] x the NZ samples of the upshifted image at one position (x, y); NZ = x.size().
/// @param[in] psi Psi, 0 to 31.
/// @param[out] y the NTZ transformed samples; NTZ = y.size(), 1 to NZ. Every one must fit
///             `int64_t` (the dynamic range of the AAT is the user's to bound, G120.3 5.2.4).
inline void aat_apply(ArrayView<const std::int32_t> matrix, ArrayView<const std::int32_t> offsets,
                      ArrayView<const std::int32_t> x, unsigned psi,
                      ArrayView<std::int64_t> y) noexcept {
    internal::assert_aat_memory(matrix.size(), offsets.size(), x.size(), y.size(), psi);
    for (std::size_t j = 0; j < y.size(); ++j) {
        const ArrayView<const std::int32_t> row(matrix.data() + (j * x.size()), x.size());
        y[j] = aat_output_sample(row, offsets, x, psi);
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_AAT_HPP
