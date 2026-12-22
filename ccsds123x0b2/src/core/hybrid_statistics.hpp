// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_HYBRID_STATISTICS_HPP
#define CCSDS123X0B2_CORE_HYBRID_STATISTICS_HPP

// Hardware-ready core (C++17). Internal, not part of the public interface: the adaptive code
// selection statistics of the hybrid entropy coder and the choice of the code, as pure functions
// shared by the encoder and the decoder (5.4.3.3.4, 5.4.3.3.5). Both directions choose the code
// of a mapped quantizer index delta_z(t) from the statistics at t, which already include
// delta_z(t): the decoder, which runs backwards, knows them before it knows the index.
//
// Widths: the high-resolution accumulator stays below Gamma(t) 2^(D + 2), so below
// 2^(D + 2 + gamma*) <= 2^45 (see accumulator_bound), and every product below fits in 64 bits.
//
// @req 5.4.3.3

#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/hybrid_tables.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstdint>

namespace ccsds123::internal {

/// What the hybrid coder needs from the parameters, in both directions.
struct HybridCoderParams {
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
    std::uint8_t dynamic_range = 16;         ///< D
    std::uint8_t absolute_limit_bits = 1;    ///< DA, used with periodic error limit updating
    std::uint8_t relative_limit_bits = 1;    ///< DR, used with periodic error limit updating
    std::uint8_t unary_length_limit = 18;    ///< Umax
    std::uint8_t rescaling_counter_size = 6; ///< gamma*
    std::uint8_t initial_count_exponent = 1; ///< gamma0
    std::uint8_t output_word_size = 1;       ///< B
};

/// @param[in] image a valid image.
/// @param[in] fidelity valid fidelity settings.
/// @param[in] encoding valid encoder parameters that select the hybrid coder.
/// @return what the coder needs from them.
[[nodiscard]] inline HybridCoderParams
make_hybrid_coder_params(const ImageParams &image, const FidelityParams &fidelity,
                         const EncodingParams &encoding) noexcept {
    assert_precondition(encoding.coder == EntropyCoderType::Hybrid);
    HybridCoderParams params;
    params.nx = image.nx;
    params.ny = image.ny;
    params.nz = image.nz;
    params.dynamic_range = image.dynamic_range;
    params.absolute_limit_bits = fidelity.absolute.bit_depth;
    params.relative_limit_bits = fidelity.relative.bit_depth;
    params.unary_length_limit = encoding.hybrid.unary_length_limit;
    params.rescaling_counter_size = encoding.hybrid.rescaling_counter_size;
    params.initial_count_exponent = encoding.hybrid.initial_count_exponent;
    params.output_word_size = encoding.output_word_size;
    return params;
}

/// @req 5.4.3.3.5.1.1
///
/// @param[in] params coder parameters.
/// @param[in] kind one of the two error limit kinds.
/// @return the number of bits of such a value, DA or DR.
[[nodiscard]] inline unsigned error_limit_bits(const HybridCoderParams &params,
                                               SlotKind kind) noexcept {
    assert_precondition(kind != SlotKind::MappedIndex);
    return kind == SlotKind::AbsoluteErrorLimit ? params.absolute_limit_bits
                                                : params.relative_limit_bits;
}

/// @param[in] position coordinates of a sample.
/// @param[in] nx the width NX.
/// @return t = y NX + x (3.2).
[[nodiscard]] inline std::uint64_t sample_index(const Position &position,
                                                std::uint32_t nx) noexcept {
    return std::uint64_t{position.y} * nx + position.x;
}

/// @param[in] params coder parameters.
/// @return the largest value of the counter, 2^gamma* - 1. The statistics are rescaled in the
///         step that starts from it (5.4.3.3.4.4).
[[nodiscard]] inline std::uint32_t largest_counter(const HybridCoderParams &params) noexcept {
    return (std::uint32_t{1} << params.rescaling_counter_size) - 1U;
}

/// @req 5.4.3.3.4.2 Equation (63).
///
/// @param[in] params coder parameters.
/// @return Gamma(0) = 2^gamma0.
[[nodiscard]] inline std::uint32_t initial_counter(const HybridCoderParams &params) noexcept {
    return std::uint32_t{1} << params.initial_count_exponent;
}

/// @req 5.4.3.3.4.4 Equation (65).
///
/// @param[in] params coder parameters.
/// @param[in] counter Gamma(t - 1), 1 to largest_counter().
/// @return Gamma(t).
[[nodiscard]] inline std::uint32_t next_counter(const HybridCoderParams &params,
                                                std::uint32_t counter) noexcept {
    assert_precondition(counter <= largest_counter(params));
    return counter < largest_counter(params) ? counter + 1U : (counter + 1U) >> 1U;
}

/// Gamma(t) without running through the steps before it, for the decoder, which goes backwards:
/// from equations (63) and (65), the counter first counts up from 2^gamma0, reaching 2^gamma* - 1,
/// and from t = 2^gamma* - 2^gamma0 on it repeats 2^(gamma* - 1) to 2^gamma* - 1.
/// @req 5.4.3.3.4.2 5.4.3.3.4.4
///
/// @param[in] params coder parameters.
/// @param[in] t sample index.
/// @return Gamma(t).
[[nodiscard]] inline std::uint32_t counter_at(const HybridCoderParams &params,
                                              std::uint64_t t) noexcept {
    const std::uint32_t half = std::uint32_t{1} << (params.rescaling_counter_size - 1U);
    const std::uint32_t first_period = 2U * half - initial_counter(params);
    if (t < first_period) {
        return initial_counter(params) + static_cast<std::uint32_t>(t);
    }
    return half + static_cast<std::uint32_t>((t - first_period) & (half - 1U));
}

/// @req 5.4.3.3.4.4 Equation (64).
///
/// @param[in] accumulator the high-resolution accumulator at t - 1, below accumulator_bound().
/// @param[in] index delta_z(t).
/// @param[in] rescale whether Gamma(t - 1) = 2^gamma* - 1.
/// @return the high-resolution accumulator at t.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of equation (64)
[[nodiscard]] inline std::uint64_t next_accumulator(std::uint64_t accumulator, std::uint32_t index,
                                                    bool rescale) noexcept {
    const std::uint64_t sum = accumulator + 4U * std::uint64_t{index};
    return rescale ? (sum + 1U) >> 1U : sum;
}

/// Equation (64) solved for the older value. With rescaling, the sum before the halving is even or
/// odd exactly as the older value is, because 4 delta is even; so that one bit, which the encoder
/// writes (5.4.3.3.5.1.2), is all that the halving lost.
/// @req 5.4.3.3.4.4 5.4.3.3.5.1.2
///
/// @param[in] accumulator the high-resolution accumulator at t, below accumulator_bound().
/// @param[in] index delta_z(t).
/// @param[in] rescale whether Gamma(t - 1) = 2^gamma* - 1.
/// @param[in] low_bit with rescale, the least significant bit of the accumulator at t - 1, else 0.
/// @return the high-resolution accumulator at t - 1; negative when no older value leads to
///         `accumulator`.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of equation (64)
[[nodiscard]] inline std::int64_t previous_accumulator(std::uint64_t accumulator,
                                                       std::uint32_t index, bool rescale,
                                                       std::uint32_t low_bit) noexcept {
    // In signed arithmetic throughout: the accumulator is below 2^45, and C++17 leaves the
    // conversion of a wrapped unsigned value to a signed type to the implementation.
    const auto current = static_cast<std::int64_t>(accumulator);
    const std::int64_t sum = rescale ? 2 * current - static_cast<std::int64_t>(low_bit) : current;
    return sum - 4 * static_cast<std::int64_t>(index);
}

/// The bound that every accumulator of a compressor satisfies, and that keeps the arithmetic of
/// the decoder in range with any input: Sigma(t) < Gamma(t) 2^(D + 2). It holds at t = 0, where
/// Sigma(0) < 2^(D + gamma0) (5.4.3.3.4.3), and equations (64) and (65) keep it, because every
/// delta is below 2^D.
///
/// @param[in] params coder parameters.
/// @param[in] counter Gamma(t).
/// @return Gamma(t) 2^(D + 2).
[[nodiscard]] inline std::uint64_t accumulator_bound(const HybridCoderParams &params,
                                                     std::uint32_t counter) noexcept {
    return std::uint64_t{counter} << (params.dynamic_range + 2U);
}

/// @req 5.4.3.3.5.4.3
///
/// @param[in] params coder parameters.
/// @return the width of a final accumulator value in the compressed image tail, 2 + D + gamma*.
[[nodiscard]] inline unsigned final_accumulator_bits(const HybridCoderParams &params) noexcept {
    return 2U + params.dynamic_range + params.rescaling_counter_size;
}

/// @req 5.4.3.3.5.1.4
///
/// @param[in] accumulator the high-resolution accumulator at t.
/// @param[in] counter Gamma(t).
/// @return whether delta_z(t) is a high-entropy mapped quantizer index: Sigma 2^14 >= T0 Gamma.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the standard
[[nodiscard]] inline bool is_high_entropy(std::uint64_t accumulator,
                                          std::uint32_t counter) noexcept {
    return (accumulator << 14U) >= std::uint64_t{counter} * kLowEntropyThreshold[0];
}

/// The code parameter of a high-entropy mapped quantizer index: the largest positive integer k,
/// at most max(D - 2, 2), with Gamma 2^(k + 2) <= Sigma + floor(49 Gamma / 2^5). For a
/// high-entropy index k = 2 always satisfies it (5.4.3.3.5.2, note), so the search ends there.
/// @req 5.4.3.3.5.2 Equation (66).
///
/// @param[in] params coder parameters.
/// @param[in] accumulator the high-resolution accumulator at t; is_high_entropy() must hold.
/// @param[in] counter Gamma(t).
/// @return k_z(t), 2 to 30.
[[nodiscard]] inline unsigned high_entropy_parameter(const HybridCoderParams &params,
                                                     std::uint64_t accumulator,
                                                     std::uint32_t counter) noexcept {
    assert_precondition(is_high_entropy(accumulator, counter));
    const std::uint64_t right = accumulator + ((49U * std::uint64_t{counter}) >> 5U);
    unsigned k = params.dynamic_range > 4U ? params.dynamic_range - 2U : 2U;
    while (k > 2U && (std::uint64_t{counter} << (k + 2U)) > right) { // at most 28 turns
        --k;
    }
    return k;
}

/// The low-entropy code of a low-entropy mapped quantizer index: the largest code index i with
/// Sigma 2^14 < Gamma T_i. Code 0 satisfies it for every such index, and T_i decreases with i.
/// @req 5.4.3.3.5.3.1
///
/// @param[in] accumulator the high-resolution accumulator at t; is_high_entropy() must not hold.
/// @param[in] counter Gamma(t).
/// @return i, 0 to 15.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the standard
[[nodiscard]] inline unsigned low_entropy_code(std::uint64_t accumulator,
                                               std::uint32_t counter) noexcept {
    assert_precondition(!is_high_entropy(accumulator, counter));
    const std::uint64_t left = accumulator << 14U;
    unsigned code = kLowEntropyCodeCount - 1U;
    while (code > 0U && left >= std::uint64_t{counter} * kLowEntropyThreshold[code]) {
        --code; // at most 15 turns
    }
    return code;
}

} // namespace ccsds123::internal

#endif // CCSDS123X0B2_CORE_HYBRID_STATISTICS_HPP
