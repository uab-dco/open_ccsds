// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_PAIRWISE_WEIGHTS_HPP
#define CCSDS122X1B1_CORE_PAIRWISE_WEIGHTS_HPP

// Hardware-ready core (C++17). The weights of the pairwise operation of the POT (4.5.4.4,
// equations 40 to 49): the sign s, the intermediate quantities t, p and sqrt(2), and the weights
// w1, w2 and w3 of a balanced or unbalanced operation, from the arithmetic precision Omega and the
// training parameters B and C.
//
// Everything is exact integer arithmetic with the rounding floor(x + 1/2) of the text (the note of
// 4.5.4.4.3: floating point may give a noncompliant result). All numerators stay below 2^50, so
// int64_t holds them. The nesting of the roundings of equations 41 and
// 47 to 49 is read as the page of the Blue Book draws it.

#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cassert>
#include <cstdint>

namespace ccsds122x1 {

/// @req 4.5.5.3.7 The two types of pairwise operation.
enum class PairKind : std::uint8_t { Balanced, Unbalanced };

/// The intermediate quantities of equations 41 to 43.
struct PairwiseIntermediates {
    std::int64_t t = 0;     ///< t~, between -2^(Omega-1) and 2^(Omega-1)
    std::int64_t p = 0;     ///< p~, 0 to 2^(Omega+1)
    std::int64_t sqrt2 = 0; ///< sqrt(2)~, about 2^(Omega+2.5)
};

/// The sign and the weights of one pairwise operation.
struct PairwiseWeights {
    std::int32_t s = 1;  ///< equation 40, 1 or -1
    std::int32_t w1 = 0; ///< w1~
    std::int32_t w2 = 0; ///< w2~
    std::int32_t w3 = 0; ///< w3~
};

/// @req 4.5.4.2.2 9 <= Omega <= 16
/// @param[in] omega the arithmetic precision.
/// @return whether it is allowed.
[[nodiscard]] constexpr bool is_valid_omega(unsigned omega) noexcept {
    return omega >= kMinOmega && omega <= kMaxOmega;
}

/// @param[in] omega a valid precision.
/// @return the smallest value of C, -2^(Omega-2).
[[nodiscard]] constexpr std::int32_t min_training_c(unsigned omega) noexcept {
    return -static_cast<std::int32_t>(power_of_two(omega - 2U));
}

/// @param[in] omega a valid precision.
/// @return the largest value of C, 2^(Omega-2) - 1.
[[nodiscard]] constexpr std::int32_t max_training_c(unsigned omega) noexcept {
    return static_cast<std::int32_t>(power_of_two(omega - 2U)) - 1;
}

/// @req 4.5.4.2.2, 4.5.4.3.2
/// @param[in] omega the precision.
/// @param[in] b the training parameter B.
/// @param[in] c the training parameter C.
/// @return Ok when Omega is 9 to 16, B is -1 or 1 and C is -2^(Omega-2) to 2^(Omega-2) - 1, else
///         InvalidParameter.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] constexpr Status validate_pairwise_params(unsigned omega, std::int32_t b,
                                                        std::int32_t c) noexcept {
    if (!is_valid_omega(omega) || (b != 1 && b != -1)) {
        return Status::InvalidParameter;
    }
    return (c >= min_training_c(omega) && c <= max_training_c(omega)) ? Status::Ok
                                                                      : Status::InvalidParameter;
}

namespace internal {

/// Asserts the parameters of a pairwise operation.
///
/// @param[in] omega the precision; must be 9 to 16.
/// @param[in] b must be -1 or 1.
/// @param[in] c must be in the range of C.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
constexpr void assert_pairwise_params([[maybe_unused]] unsigned omega,
                                      [[maybe_unused]] std::int32_t b,
                                      [[maybe_unused]] std::int32_t c) noexcept {
    assert(validate_pairwise_params(omega, b, c) == Status::Ok);
}

/// Asserts that a radicand of a square root is not negative.
///
/// @param[in] radicand the value; must not be negative.
constexpr void assert_radicand([[maybe_unused]] std::int64_t radicand) noexcept {
    assert(radicand >= 0);
}

/// Asserts that a divisor is not zero.
///
/// @param[in] divisor the value; must not be zero.
constexpr void assert_nonzero([[maybe_unused]] std::int64_t divisor) noexcept {
    assert(divisor != 0);
}

} // namespace internal

/// @req 4.5.4.4.2 Equation 40.
/// @param[in] b the training parameter B, -1 or 1.
/// @param[in] c the training parameter C.
/// @param[in] flip the flip input of the operation.
/// @return s: 1 when ((C >= 0 or B = 1) and not flip) or (C < 0 and B = -1 and flip), else -1.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] constexpr std::int32_t pairwise_sign(std::int32_t b, std::int32_t c,
                                                   bool flip) noexcept {
    // (C >= 0 or B = 1) and not flip, or the opposite of that with flip: the two terms of
    // equation 40 are (C >= 0 or B = 1) = not (C < 0 and B = -1) and its negation.
    const bool natural = c >= 0 || b == 1;
    return (natural != flip) ? 1 : -1;
}

/// @req 4.5.4.4.3 Equations 41 to 43. The two inner roundings of equation 41 are the half-up
/// integer square root and the half-up quotient of annex G.
/// @param[in] omega the precision, 9 to 16.
/// @param[in] b the training parameter B.
/// @param[in] c the training parameter C.
/// @return t~, p~ and sqrt(2)~.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] constexpr PairwiseIntermediates pairwise_intermediates(unsigned omega, std::int32_t b,
                                                                     std::int32_t c) noexcept {
    internal::assert_pairwise_params(omega, b, c);
    PairwiseIntermediates out;
    if (c == max_training_c(omega)) {
        out.t = 0;
    } else if (c == min_training_c(omega)) {
        out.t = static_cast<std::int64_t>(b) * power_of_two(omega - 1U);
    } else {
        const std::int64_t wide_c = c;
        const std::int64_t root =
            isqrt_half_up((power_of_two(8U) * wide_c * wide_c) + power_of_two(2U * omega));
        internal::assert_nonzero(root);
        const std::int64_t quotient =
            round_half_up_div(power_of_two((2U * omega) + 1U) * wide_c, root);
        const std::int64_t radicand = power_of_two((2U * omega) - 3U) - quotient;
        internal::assert_radicand(radicand);
        out.t = static_cast<std::int64_t>(b) * isqrt_half_up(radicand);
    }
    const std::int64_t p_radicand = power_of_two((2U * omega) + 2U) - (16 * out.t * out.t);
    internal::assert_radicand(p_radicand);
    out.p = isqrt_half_up(p_radicand);
    out.sqrt2 = isqrt_half_up(power_of_two((2U * omega) + 5U));
    return out;
}

namespace internal {

/// Equations 44 to 46.
///
/// @param[in] omega the precision.
/// @param[in] q the intermediate quantities.
/// @param[in] c_negative whether C < 0.
/// @return w1, w2 and w3 (s not set).
[[nodiscard]] constexpr PairwiseWeights
balanced_weights(unsigned omega, const PairwiseIntermediates &q, bool c_negative) noexcept {
    PairwiseWeights out;
    std::int64_t w1 = 0;
    std::int64_t w2 = 0;
    std::int64_t w3 = 0;
    if (c_negative) {
        assert_nonzero(q.t);
        w1 = round_half_up_div(power_of_two(omega - 4U) * ((2 * q.p) - q.sqrt2), q.t);
        w2 = round_half_up_div(q.sqrt2 * q.t, power_of_two(omega + 3U));
        w3 = round_half_up_div(power_of_two(omega - 4U) * ((4 * q.p) - q.sqrt2), q.t);
    } else {
        assert_nonzero(q.p);
        w1 = round_half_up_div(power_of_two(omega - 3U) * (q.sqrt2 - (16 * q.t)), q.p);
        w2 = round_half_up_div(-q.sqrt2 * q.p, power_of_two(omega + 4U));
        w3 = round_half_up_div(power_of_two(omega - 3U) * (q.sqrt2 - (8 * q.t)), q.p);
    }
    out.w1 = static_cast<std::int32_t>(w1);
    out.w2 = static_cast<std::int32_t>(w2);
    out.w3 = static_cast<std::int32_t>(w3);
    return out;
}

/// Equations 47 to 49.
///
/// @param[in] omega the precision.
/// @param[in] q the intermediate quantities.
/// @param[in] c_negative whether C < 0.
/// @return w1, w2 and w3 (s not set).
[[nodiscard]] constexpr PairwiseWeights
unbalanced_weights(unsigned omega, const PairwiseIntermediates &q, bool c_negative) noexcept {
    PairwiseWeights out;
    std::int64_t w1 = 0;
    std::int64_t w2 = 0;
    std::int64_t w3 = 0;
    if (c_negative) {
        assert_nonzero(q.t);
        const std::int64_t inner1 = round_half_up_div(q.sqrt2 * q.p, power_of_two(omega + 2U));
        w1 = round_half_up_div(
            (power_of_two(omega - 3U) * inner1) - power_of_two((2U * omega) - 1U), q.t);
        w2 = round_half_up_div(q.t, 2);
        const std::int64_t inner3 = round_half_up_div(q.sqrt2 * q.p, power_of_two(omega - 1U));
        w3 = round_half_up_div(
            (power_of_two(omega - 5U) * inner3) - power_of_two((2U * omega) - 1U), q.t);
    } else {
        assert_nonzero(q.p);
        const std::int64_t inner1 =
            round_half_up_div(q.sqrt2 * (power_of_two(omega - 2U) - q.t), power_of_two(omega));
        w1 = round_half_up_div(power_of_two(omega - 1U) * inner1, q.p);
        w2 = round_half_up_div(-q.sqrt2 * q.p, power_of_two(omega + 4U));
        const std::int64_t inner3 =
            round_half_up_div(q.sqrt2 * (power_of_two(omega) - q.t), power_of_two(omega + 2U));
        w3 = round_half_up_div(power_of_two(omega - 1U) * inner3, q.p);
    }
    out.w1 = static_cast<std::int32_t>(w1);
    out.w2 = static_cast<std::int32_t>(w2);
    out.w3 = static_cast<std::int32_t>(w3);
    return out;
}

} // namespace internal

/// @req 4.5.4.4 Equations 40 to 49.
/// @param[in] omega the precision, 9 to 16.
/// @param[in] b the training parameter B.
/// @param[in] c the training parameter C.
/// @param[in] flip the flip input of the operation.
/// @param[in] kind balanced or unbalanced.
/// @return s, w1, w2 and w3.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] constexpr PairwiseWeights pairwise_weights(unsigned omega, std::int32_t b,
                                                         std::int32_t c, bool flip,
                                                         PairKind kind) noexcept {
    const PairwiseIntermediates q = pairwise_intermediates(omega, b, c);
    PairwiseWeights out = kind == PairKind::Balanced
                              ? internal::balanced_weights(omega, q, c < 0)
                              : internal::unbalanced_weights(omega, q, c < 0);
    out.s = pairwise_sign(b, c, flip);
    return out;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_PAIRWISE_WEIGHTS_HPP
