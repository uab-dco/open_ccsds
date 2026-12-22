// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_ENCODING_PARAMS_HPP
#define CCSDS123X0B2_CORE_ENCODING_PARAMS_HPP

// Hardware-ready core (C++17). Every user-specified parameter of the encoder (section 5), with its
// valid range, and their validation. The numeric values of the enumerations are the codes of the
// header fields (5.3.2.2).

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/status.hpp>

#include <cstdint>

namespace ccsds123 {

/// Order of the entropy coder input sequence. @req 5.4.2
enum class SampleOrder : std::uint8_t {
    BandInterleaved = 0, ///< BI, which includes BIP and BIL (5.4.2.2)
    BandSequential = 1,  ///< BSQ (5.4.2.3)
};

/// Entropy coding method. @req 5.4.3
enum class EntropyCoderType : std::uint8_t {
    SampleAdaptive = 0,
    Hybrid = 1,
    BlockAdaptive = 2,
};

/// Parameters of the sample-adaptive entropy coder. @req 5.4.3.2
struct SampleAdaptiveParams {
    std::uint8_t unary_length_limit = 18;    ///< Umax, 8 to 32 (5.4.3.2.2.2)
    std::uint8_t rescaling_counter_size = 6; ///< gamma*, max(4, gamma0 + 1) to 11 (5.4.3.2.3.4)
    std::uint8_t initial_count_exponent = 1; ///< gamma0, 1 to 8 (5.4.3.2.3.2)
    /// Whether the accumulator initialization constant K is specified, in which case k''z = K for
    /// every band; else the values come from accumulator_table (5.4.3.2.3.3).
    bool use_accumulator_constant = true;
    std::uint8_t accumulator_constant = 0; ///< K, 0 to min(D - 2, 14)
    /// k''z of each band, each 0 to min(D - 2, 14); at least NZ entries when K is not specified.
    /// The caller owns the memory.
    ArrayView<const std::uint8_t> accumulator_table;
};

/// Parameters of the hybrid entropy coder. @req 5.4.3.3
struct HybridParams {
    std::uint8_t unary_length_limit = 18;    ///< Umax, 8 to 32 (5.4.3.3.3.2.2)
    std::uint8_t rescaling_counter_size = 6; ///< gamma*, max(4, gamma0 + 1) to 11 (5.4.3.3.4.5)
    std::uint8_t initial_count_exponent = 1; ///< gamma0, 1 to 8 (5.4.3.3.4.2)
    /// The initial high-resolution accumulator value of each band, each below 2^(D + gamma0); at
    /// least NZ entries (5.4.3.3.4.3). Needed for compression only: the values are not part of
    /// the compressed image. The caller owns the memory.
    ArrayView<const std::uint64_t> initial_accumulators;
};

/// Parameters of the block-adaptive entropy coder. @req 5.4.3.4
struct BlockAdaptiveParams {
    std::uint8_t block_size = 16;                   ///< J: 8, 16, 32 or 64 (5.4.3.4.2.4)
    std::uint16_t reference_sample_interval = 4096; ///< r, 1 to 4096 (5.4.3.4.2.5)
    /// Restricted set of code options instead of the Basic one (5.4.3.4.2.6). Only accepted when
    /// D <= 4, the only case in which the two sets differ and the header can record it
    /// (table 5-15).
    bool restricted_code_options = false;
};

/// All encoder parameters. Only the member of the selected coder is used. @req 5
struct EncodingParams {
    SampleOrder order = SampleOrder::BandInterleaved;
    /// Sub-frame interleaving depth M, 1 to NZ (5.4.2.2.1). Used with BI order only.
    std::uint32_t interleaving_depth = 1;
    std::uint8_t output_word_size = 1; ///< B in bytes, 1 to 8 (5.2.2)
    EntropyCoderType coder = EntropyCoderType::SampleAdaptive;
    SampleAdaptiveParams sample_adaptive;
    HybridParams hybrid;
    BlockAdaptiveParams block_adaptive;
};

/// @param[in] dynamic_range D, 2 to 32.
/// @return the largest accumulator initialization value, min(D - 2, 14) (5.4.3.2.3.3).
[[nodiscard]] inline unsigned max_accumulator_init_value(unsigned dynamic_range) noexcept {
    const unsigned by_range = dynamic_range - 2U;
    return by_range < kMaxAccumulatorInitValue ? by_range : kMaxAccumulatorInitValue;
}

namespace internal {

/// Validates the three parameters that the sample-adaptive and the hybrid coder share.
/// @req 5.4.3.2.2.2 5.4.3.2.3.2 5.4.3.2.3.4 5.4.3.3.3.2.2 5.4.3.3.4.2 5.4.3.3.4.5
///
/// @param[in] unary_limit Umax.
/// @param[in] counter_size gamma*.
/// @param[in] count_exponent gamma0.
/// @return whether they are valid.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline bool valid_adaptive_coding(unsigned unary_limit, unsigned counter_size,
                                                unsigned count_exponent) noexcept {
    if (unary_limit < kMinUnaryLengthLimit || unary_limit > kMaxUnaryLengthLimit) {
        return false;
    }
    if (count_exponent < kMinInitialCountExponent || count_exponent > kMaxInitialCountExponent) {
        return false;
    }
    return counter_size >= kMinRescalingCounterSize && counter_size >= count_exponent + 1U &&
           counter_size <= kMaxRescalingCounterSize;
}

/// @req 5.4.3.2
///
/// @param[in] image a valid image.
/// @param[in] params parameters with any values.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_sample_adaptive(const ImageParams &image,
                                                const SampleAdaptiveParams &params) noexcept {
    if (!valid_adaptive_coding(params.unary_length_limit, params.rescaling_counter_size,
                               params.initial_count_exponent)) {
        return false;
    }
    const unsigned largest = max_accumulator_init_value(image.dynamic_range);
    if (params.use_accumulator_constant) {
        return params.accumulator_constant <= largest;
    }
    if (params.accumulator_table.size() < image.nz) {
        return false;
    }
    bool valid = true;
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        valid = valid && params.accumulator_table[z] <= largest;
    }
    return valid;
}

/// @req 5.4.3.4
///
/// @param[in] image a valid image.
/// @param[in] params parameters with any values.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_block_adaptive(const ImageParams &image,
                                               const BlockAdaptiveParams &params) noexcept {
    const unsigned j = params.block_size;
    if (j != 8U && j != 16U && j != 32U && j != 64U) {
        return false;
    }
    if (params.reference_sample_interval < 1U ||
        params.reference_sample_interval > kMaxReferenceSampleInterval) {
        return false;
    }
    return !params.restricted_code_options || image.dynamic_range <= 4U;
}

/// @param[in] image a valid image.
/// @param[in] params parameters with any values.
/// @return whether the parameters of the selected coder are valid.
[[nodiscard]] inline bool valid_coder(const ImageParams &image,
                                      const EncodingParams &params) noexcept {
    switch (params.coder) {
    case EntropyCoderType::SampleAdaptive:
        return valid_sample_adaptive(image, params.sample_adaptive);
    case EntropyCoderType::Hybrid:
        return valid_adaptive_coding(params.hybrid.unary_length_limit,
                                     params.hybrid.rescaling_counter_size,
                                     params.hybrid.initial_count_exponent);
    case EntropyCoderType::BlockAdaptive:
        return valid_block_adaptive(image, params.block_adaptive);
    }
    return false; // not one of the three codes
}

} // namespace internal

/// Validates the encoder parameters and their consistency with the image and the predictor.
/// @req 4.8.2.4.4 5.2.2 5.4.2 5.4.3
///
/// The initial accumulator values of the hybrid coder are not checked here, because decompression
/// does not have them: see validate_hybrid_initial_accumulators.
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters.
/// @param[in] params encoder parameters with any values.
/// @return Status::Ok or Status::InvalidEncodingParameter.
[[nodiscard]] inline Status validate_encoding_params(const ImageParams &image,
                                                     const PredictorParams &predictor,
                                                     const EncodingParams &params) noexcept {
    if (params.output_word_size < kMinOutputWordSize ||
        params.output_word_size > kMaxOutputWordSize) {
        return Status::InvalidEncodingParameter;
    }
    if (params.order == SampleOrder::BandInterleaved) {
        if (params.interleaving_depth < 1U || params.interleaving_depth > image.nz) {
            return Status::InvalidEncodingParameter;
        }
    } else if (params.order != SampleOrder::BandSequential || predictor.fidelity.periodic_update) {
        return Status::InvalidEncodingParameter;
    }
    return internal::valid_coder(image, params) ? Status::Ok : Status::InvalidEncodingParameter;
}

/// Validates the initial high-resolution accumulator values, which compression with the hybrid
/// coder needs. @req 5.4.3.3.4.3
///
/// @param[in] image a valid image.
/// @param[in] params hybrid coder parameters whose gamma0 is valid.
/// @return Status::Ok or Status::InvalidEncodingParameter.
[[nodiscard]] inline Status
validate_hybrid_initial_accumulators(const ImageParams &image,
                                     const HybridParams &params) noexcept {
    if (params.initial_accumulators.size() < image.nz) {
        return Status::InvalidEncodingParameter;
    }
    const unsigned limit_bits = unsigned{image.dynamic_range} + params.initial_count_exponent;
    const std::uint64_t limit = std::uint64_t{1} << limit_bits;
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        if (params.initial_accumulators[z] >= limit) {
            return Status::InvalidEncodingParameter;
        }
    }
    return Status::Ok;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_ENCODING_PARAMS_HPP
