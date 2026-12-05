// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_PAIRWISE_OP_HPP
#define CCSDS122X1B1_CORE_PAIRWISE_OP_HPP

// Hardware-ready core (C++17). The calculation of the pairwise operation of the POT (4.5.4.5):
// three lifting steps with the weights of pairwise_weights.hpp, the permutation and the sign, and
// the inverse (4.5.4.6), on one pair of samples and on a pair of sequences in place.
//
// The samples of the sequences are `int32_t` or `int64_t`. The arithmetic is `int64_t`: a weight
// has at most Omega + 2 bits, so a product of a weight and a sample cannot overflow while the
// samples are below 2^44 in magnitude (a POT of samples of up to 31 bits expands them by at most 3
// bits, G120.3 table 5-2). Every stored result is asserted to fit the sample type.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/pairwise_weights.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// Largest magnitude of a sample that the pairwise operation accepts: 2^44.
inline constexpr unsigned kPairwiseSampleBits = 44U;

/// A pairwise operation ready to run: the precision, the sign, the weights and the sign of C.
struct PairwiseOperation {
    unsigned omega = kMinOmega;
    bool c_negative = false;
    PairwiseWeights weights;
};

/// The two outputs of a pairwise operation on one pair of samples.
struct PairwiseSamples {
    std::int64_t principal = 0; ///< chi
    std::int64_t detail = 0;    ///< phi
};

namespace internal {

/// Asserts that a value is a magnitude the pairwise operation accepts.
///
/// @param[in] value any intermediate value of the operation.
constexpr void assert_pairwise_range([[maybe_unused]] std::int64_t value) noexcept {
    assert(value > -power_of_two(kPairwiseSampleBits) && value < power_of_two(kPairwiseSampleBits));
}

} // namespace internal

/// @req 4.5.4.4, 4.5.4.5
/// @param[in] omega the precision, 9 to 16.
/// @param[in] b the training parameter B.
/// @param[in] c the training parameter C.
/// @param[in] flip the flip input.
/// @param[in] kind balanced or unbalanced.
/// @return the operation.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] constexpr PairwiseOperation make_pairwise_operation(unsigned omega, std::int32_t b,
                                                                  std::int32_t c, bool flip,
                                                                  PairKind kind) noexcept {
    PairwiseOperation out;
    out.omega = omega;
    out.c_negative = c < 0;
    out.weights = pairwise_weights(omega, b, c, flip, kind);
    return out;
}

/// @req 4.5.4.5.1 Equation 50.
/// @param[in] a an integer.
/// @param[in] weight a weight.
/// @param[in] b an integer.
/// @param[in] omega the precision.
/// @return a + floor((weight b + 2^(Omega-2)) / 2^(Omega-1)).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] constexpr std::int64_t lifting_step(std::int64_t a, std::int64_t weight,
                                                  std::int64_t b, unsigned omega) noexcept {
    internal::assert_pairwise_range(a);
    internal::assert_pairwise_range(b);
    return a + floor_shift_right((weight * b) + power_of_two(omega - 2U), omega - 1U);
}

/// @req 4.5.4.6.1 Equation 55.
/// @param[in] c the result of lifting_step().
/// @param[in] weight the weight.
/// @param[in] b the integer b.
/// @param[in] omega the precision.
/// @return c - floor((weight b + 2^(Omega-2)) / 2^(Omega-1)), which is a.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] constexpr std::int64_t inverse_lifting_step(std::int64_t c, std::int64_t weight,
                                                          std::int64_t b, unsigned omega) noexcept {
    internal::assert_pairwise_range(c);
    internal::assert_pairwise_range(b);
    return c - floor_shift_right((weight * b) + power_of_two(omega - 2U), omega - 1U);
}

/// @req 4.5.4.5.2 Equations 51 to 54.
/// @param[in] op the operation.
/// @param[in] x a sample of the primary input.
/// @param[in] y a sample of the secondary input.
/// @return the principal and detail outputs.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the primary and secondary inputs
[[nodiscard]] constexpr PairwiseSamples
pairwise_forward_sample(const PairwiseOperation &op, std::int64_t x, std::int64_t y) noexcept {
    const PairwiseWeights &w = op.weights;
    const std::int64_t k1 = lifting_step(y, w.w1, x, op.omega);
    const std::int64_t k2 = lifting_step(x, w.w2, k1, op.omega);
    const std::int64_t k3 = lifting_step(k1, w.w3, k2, op.omega);
    PairwiseSamples out;
    out.principal = op.c_negative ? w.s * k2 : w.s * k3;
    out.detail = op.c_negative ? w.s * k3 : -w.s * k2;
    return out;
}

/// @req 4.5.4.6.2 Equations 56 to 58.
/// @param[in] op the operation that made the outputs.
/// @param[in] principal chi.
/// @param[in] detail phi.
/// @return the primary input in `principal` and the secondary input in `detail`.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the principal and detail outputs
[[nodiscard]] constexpr PairwiseSamples pairwise_inverse_sample(const PairwiseOperation &op,
                                                                std::int64_t principal,
                                                                std::int64_t detail) noexcept {
    const PairwiseWeights &w = op.weights;
    const std::int64_t k2 = op.c_negative ? w.s * principal : -w.s * detail;
    const std::int64_t k1 =
        inverse_lifting_step(op.c_negative ? w.s * detail : w.s * principal, w.w3, k2, op.omega);
    PairwiseSamples out;
    out.principal = inverse_lifting_step(k2, w.w2, k1, op.omega);         // x
    out.detail = inverse_lifting_step(k1, w.w1, out.principal, op.omega); // y
    return out;
}

/// The pairwise operation on two sequences, in place.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] op the operation.
/// @param[in,out] primary the primary input on entry, the principal output on return.
/// @param[in,out] secondary the secondary input on entry (as many samples as the primary input),
///                the detail output on return.
template <typename Sample>
inline void pairwise_forward(const PairwiseOperation &op, ArrayView<Sample> primary,
                             ArrayView<Sample> secondary) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_capacity(secondary.size(), primary.size());
    for (std::size_t i = 0; i < primary.size(); ++i) {
        const PairwiseSamples out = pairwise_forward_sample(op, primary[i], secondary[i]);
        internal::assert_fits_sample<Sample>(out.principal);
        internal::assert_fits_sample<Sample>(out.detail);
        primary[i] = static_cast<Sample>(out.principal);
        secondary[i] = static_cast<Sample>(out.detail);
    }
}

/// The inverse pairwise operation on two sequences, in place.
///
/// @tparam Sample int32_t or int64_t.
/// @param[in] op the operation that made the outputs.
/// @param[in,out] principal the principal output on entry, the primary input on return.
/// @param[in,out] detail the detail output on entry (as many samples as the principal output), the
///                secondary input on return.
template <typename Sample>
inline void pairwise_inverse(const PairwiseOperation &op, ArrayView<Sample> principal,
                             ArrayView<Sample> detail) noexcept {
    static_assert(is_transform_sample<Sample>);
    internal::assert_capacity(detail.size(), principal.size());
    for (std::size_t i = 0; i < principal.size(); ++i) {
        const PairwiseSamples out = pairwise_inverse_sample(op, principal[i], detail[i]);
        internal::assert_fits_sample<Sample>(out.principal);
        internal::assert_fits_sample<Sample>(out.detail);
        principal[i] = static_cast<Sample>(out.principal);
        detail[i] = static_cast<Sample>(out.detail);
    }
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_PAIRWISE_OP_HPP
