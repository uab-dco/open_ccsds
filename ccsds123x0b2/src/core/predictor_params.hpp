// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_PREDICTOR_PARAMS_HPP
#define CCSDS123X0B2_CORE_PREDICTOR_PARAMS_HPP

// Hardware-ready core (C++17). Every user-specified parameter of the predictor (section 4), with
// its valid range, the quantities derived from them, and their validation.
//
// The numeric values of the enumerations are the codes of the header fields (5.3.3).

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/status.hpp>

#include <array>
#include <cstdint>

namespace ccsds123 {

/// Prediction mode. @req 4.3
enum class PredictionMode : std::uint8_t {
    Full = 0,
    Reduced = 1,
};

/// Type of local sum. @req 4.4
enum class LocalSumType : std::uint8_t {
    WideNeighbor = 0,
    NarrowNeighbor = 1,
    WideColumn = 2,
    NarrowColumn = 3,
};

/// Weight initialization method. @req 4.6.3
enum class WeightInitMethod : std::uint8_t {
    Default = 0,
    Custom = 1,
};

/// Quantizer fidelity control method. @req 4.8.2.1
enum class FidelityMethod : std::uint8_t {
    Lossless = 0,
    AbsoluteOnly = 1,
    RelativeOnly = 2,
    AbsoluteAndRelative = 3,
};

/// Error limit assignment method. @req 4.8.2.3
enum class ErrorLimitAssignment : std::uint8_t {
    BandIndependent = 0,
    BandDependent = 1,
};

/// The settings of one kind of error limit, absolute or relative. Ignored when the fidelity
/// control method does not use that kind.
struct ErrorLimitParams {
    std::uint8_t bit_depth = 1; ///< DA or DR, 1 to min(D - 1, 16) (4.8.2.2)
    ErrorLimitAssignment assignment = ErrorLimitAssignment::BandIndependent; ///< 4.8.2.3
    /// A* or R*, 0 to 2^bit_depth - 1 (4.8.2.3). Used with band-independent assignment without
    /// periodic updating.
    std::uint16_t constant = 0;
};

/// Quantizer fidelity settings. @req 4.8.2
struct FidelityParams {
    FidelityMethod method = FidelityMethod::Lossless; ///< 4.8.2.1
    ErrorLimitParams absolute;                        ///< absolute error limits
    ErrorLimitParams relative;                        ///< relative error limits
    /// Periodic error limit updating (4.8.2.4); only when method is not Lossless, and never with
    /// BSQ order (4.8.2.4.4). The values then travel in the body, not in the parameters.
    bool periodic_update = false;
    std::uint8_t update_period_exponent = 0; ///< u, 0 to 9 (4.8.2.4.2); used when periodic
};

/// The user-specified values that may differ from band to band. A value that the other
/// parameters leave unused is ignored (not validated).
struct BandParams {
    /// az, 0 to 2^DA - 1 (4.8.2.2.1). Used with band-dependent absolute limits without periodic
    /// updating.
    std::uint16_t absolute_error_limit = 0;
    /// rz, 0 to 2^DR - 1 (4.8.2.2.2). Used with band-dependent relative limits without periodic
    /// updating.
    std::uint16_t relative_error_limit = 0;
    std::uint8_t damping = 0; ///< phi_z, 0 to 2^Theta - 1 (4.9.1.1)
    std::uint8_t offset = 0;  ///< psi_z, 0 to 2^Theta - 1; 0 with lossless fidelity (4.9.1.2)
    /// Intra-band weight exponent offset (varsigma*_z), -6 to 5, applied to the three directional
    /// weights. Used in full prediction mode (4.10.4).
    std::int8_t intra_band_offset = 0;
    /// Inter-band weight exponent offsets (varsigma_z^(i)), -6 to 5. Entry i - 1 belongs to the
    /// weight of band z - i; entries 0 to P*z - 1 are used (4.10.4).
    std::array<std::int8_t, kMaxPredictionBands> inter_band_offset = {};
    /// Components of the weight initialization vector Lambda_z for the N, W and NW weights, in
    /// that order (4.6.3.3); Q-bit signed integers. Used with custom initialization in full mode.
    std::array<std::int32_t, kDirectionalDifferences> directional_weight_init = {};
    /// Components of Lambda_z for the weights of bands z - 1 (entry 0) to z - P*z; Q-bit signed
    /// integers. Used with custom initialization.
    std::array<std::int32_t, kMaxPredictionBands> central_weight_init = {};
};

/// All predictor parameters. @req 4
struct PredictorParams {
    std::uint8_t prediction_bands = 0;             ///< P, 0 to 15 (4.2)
    PredictionMode mode = PredictionMode::Reduced; ///< Reduced when NX = 1 (4.3.1)
    /// Column-oriented when NX = 1 (4.4.1).
    LocalSumType local_sum_type = LocalSumType::WideColumn;
    std::uint8_t weight_resolution = 14;      ///< Omega, 4 to 19 (4.6.1.2)
    std::uint8_t register_size = 64;          ///< R, max(32, D + Omega + 2) to 64 (4.7.2)
    std::uint8_t update_interval_log2 = 6;    ///< log2(tinc), 4 to 11 (4.10.2)
    std::int8_t update_exponent_initial = -1; ///< vmin, -6 to vmax (4.10.2)
    std::int8_t update_exponent_final = 3;    ///< vmax, vmin to 9 (4.10.2)
    WeightInitMethod weight_init_method = WeightInitMethod::Default; ///< 4.6.3.1
    /// Q, 3 to Omega + 3 (4.6.3.3.2). Used with custom initialization.
    std::uint8_t weight_init_resolution = 0;
    std::uint8_t representative_resolution = 0; ///< Theta, 0 to 4 (4.9.1)
    FidelityParams fidelity;                    ///< 4.8.2
    /// One entry per band, in increasing band order; at least NZ entries. The caller owns the
    /// memory.
    ArrayView<const BandParams> bands;
};

/// @param[in] method a fidelity control method.
/// @return whether it uses absolute error limits (4.8.2.1).
[[nodiscard]] inline bool uses_absolute_limits(FidelityMethod method) noexcept {
    return method == FidelityMethod::AbsoluteOnly || method == FidelityMethod::AbsoluteAndRelative;
}

/// @param[in] method a fidelity control method.
/// @return whether it uses relative error limits (4.8.2.1).
[[nodiscard]] inline bool uses_relative_limits(FidelityMethod method) noexcept {
    return method == FidelityMethod::RelativeOnly || method == FidelityMethod::AbsoluteAndRelative;
}

/// @param[in] type a local sum type.
/// @return whether it is column-oriented (4.4.1).
[[nodiscard]] inline bool is_column_oriented(LocalSumType type) noexcept {
    return type == LocalSumType::WideColumn || type == LocalSumType::NarrowColumn;
}

/// @param[in] type a local sum type.
/// @return whether it is narrow (4.4.1).
[[nodiscard]] inline bool is_narrow(LocalSumType type) noexcept {
    return type == LocalSumType::NarrowNeighbor || type == LocalSumType::NarrowColumn;
}

/// P*z, the number of previous bands used for prediction in band z. @req 4.2 Equation (18).
///
/// @param[in] prediction_bands P.
/// @param[in] z band index.
/// @return min(z, P).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): min(z, P), either order gives the same
[[nodiscard]] inline unsigned previous_bands(unsigned prediction_bands, std::uint32_t z) noexcept {
    return z < prediction_bands ? static_cast<unsigned>(z) : prediction_bands;
}

/// Cz, the number of local differences used for prediction. @req 4.3.2 Equation (19).
///
/// @param[in] mode prediction mode.
/// @param[in] previous P*z.
/// @return P*z, plus 3 in full prediction mode.
[[nodiscard]] inline unsigned local_difference_count(PredictionMode mode,
                                                     unsigned previous) noexcept {
    return mode == PredictionMode::Full ? previous + kDirectionalDifferences : previous;
}

/// @req 4.7.2
///
/// @param[in] dynamic_range D.
/// @param[in] weight_resolution Omega.
/// @return the smallest valid register size, max(32, D + Omega + 2).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): only their sum matters
[[nodiscard]] inline unsigned min_register_size(unsigned dynamic_range,
                                                unsigned weight_resolution) noexcept {
    const unsigned needed = dynamic_range + weight_resolution + 2U;
    return needed > kMinRegisterSize ? needed : kMinRegisterSize;
}

/// @param[in] bits a number of bits, 0 to 32.
/// @return the largest unsigned integer of that many bits, 2^bits - 1.
[[nodiscard]] inline std::uint32_t max_unsigned_of_width(unsigned bits) noexcept {
    return static_cast<std::uint32_t>((std::uint64_t{1} << bits) - 1U);
}

/// @param[in] value a signed integer.
/// @param[in] bits a number of bits, 1 to 32.
/// @return whether value is a `bits`-bit two's complement integer.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] inline bool fits_signed_width(std::int64_t value, unsigned bits) noexcept {
    const std::int64_t half = internal::power_of_two(bits - 1U);
    return value >= -half && value < half;
}

/// @param[in] value a weight exponent offset.
/// @return whether it is in its range (4.10.4).
[[nodiscard]] inline bool is_valid_weight_offset(int value) noexcept {
    return value >= kMinWeightExponentOffset && value <= kMaxWeightExponentOffset;
}

namespace internal {

/// Validates P, the prediction mode and the local sum type. @req 4.2 4.3.1 4.4.1
///
/// @param[in] image a valid image.
/// @param[in] params predictor parameters with any values.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_prediction_structure(const ImageParams &image,
                                                     const PredictorParams &params) noexcept {
    if (params.prediction_bands > kMaxPredictionBands ||
        static_cast<unsigned>(params.mode) > static_cast<unsigned>(PredictionMode::Reduced) ||
        static_cast<unsigned>(params.local_sum_type) >
            static_cast<unsigned>(LocalSumType::NarrowColumn)) {
        return false;
    }
    if (image.nx == 1U) {
        return params.mode == PredictionMode::Reduced && is_column_oriented(params.local_sum_type);
    }
    return true;
}

/// Validates the weight resolution, the register size and the weight update parameters.
/// @req 4.6.1.2 4.7.2 4.10.2
///
/// @param[in] image a valid image.
/// @param[in] params predictor parameters with any values.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_weight_arithmetic(const ImageParams &image,
                                                  const PredictorParams &params) noexcept {
    const unsigned omega = params.weight_resolution;
    if (omega < kMinWeightResolution || omega > kMaxWeightResolution) {
        return false;
    }
    if (params.register_size < min_register_size(image.dynamic_range, omega) ||
        params.register_size > kMaxRegisterSize) {
        return false;
    }
    if (params.update_interval_log2 < kMinUpdateIntervalLog2 ||
        params.update_interval_log2 > kMaxUpdateIntervalLog2) {
        return false;
    }
    return params.update_exponent_initial >= kMinUpdateScalingExponent &&
           params.update_exponent_initial <= params.update_exponent_final &&
           params.update_exponent_final <= kMaxUpdateScalingExponent;
}

/// Validates the weight initialization method and Q. @req 4.6.3
///
/// @param[in] params predictor parameters whose weight resolution is valid.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_weight_init_method(const PredictorParams &params) noexcept {
    if (params.weight_init_method == WeightInitMethod::Default) {
        return true; // Q is not used
    }
    return params.weight_init_method == WeightInitMethod::Custom &&
           params.weight_init_resolution >= kMinWeightInitResolution &&
           params.weight_init_resolution <= params.weight_resolution + 3U;
}

/// Validates the settings of one kind of error limit that is in use. @req 4.8.2.2 4.8.2.3
///
/// @param[in] image a valid image.
/// @param[in] limits settings with any values.
/// @param[in] periodic whether periodic error limit updating is used.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_error_limit_params(const ImageParams &image,
                                                   const ErrorLimitParams &limits,
                                                   bool periodic) noexcept {
    const unsigned depth_limit = image.dynamic_range - 1U < kMaxErrorLimitBitDepth
                                     ? image.dynamic_range - 1U
                                     : kMaxErrorLimitBitDepth;
    if (limits.bit_depth < 1U || limits.bit_depth > depth_limit) {
        return false;
    }
    if (limits.assignment == ErrorLimitAssignment::BandDependent) {
        return true; // the values are per band
    }
    return limits.assignment == ErrorLimitAssignment::BandIndependent &&
           (periodic || limits.constant <= max_unsigned_of_width(limits.bit_depth));
}

/// Validates the fidelity settings that are not per band. @req 4.8.2
///
/// @param[in] image a valid image.
/// @param[in] fidelity settings with any values.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_fidelity_params(const ImageParams &image,
                                                const FidelityParams &fidelity) noexcept {
    if (static_cast<unsigned>(fidelity.method) >
        static_cast<unsigned>(FidelityMethod::AbsoluteAndRelative)) {
        return false;
    }
    if (fidelity.periodic_update && (fidelity.method == FidelityMethod::Lossless ||
                                     fidelity.update_period_exponent > kMaxUpdatePeriodExponent)) {
        return false;
    }
    if (uses_absolute_limits(fidelity.method) &&
        !valid_error_limit_params(image, fidelity.absolute, fidelity.periodic_update)) {
        return false;
    }
    return !uses_relative_limits(fidelity.method) ||
           valid_error_limit_params(image, fidelity.relative, fidelity.periodic_update);
}

/// Validates the damping and offset of one band. @req 4.9.1
///
/// @param[in] params predictor parameters whose representative resolution is valid.
/// @param[in] band the values of the band.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_band_representative(const PredictorParams &params,
                                                    const BandParams &band) noexcept {
    const unsigned limit = 1U << params.representative_resolution;
    if (band.damping >= limit || band.offset >= limit) {
        return false;
    }
    return params.fidelity.method != FidelityMethod::Lossless || band.offset == 0U;
}

/// Validates the weight exponent offsets of one band. @req 4.10.4
///
/// @param[in] params predictor parameters.
/// @param[in] band the values of the band.
/// @param[in] previous P*z of the band.
/// @return whether the offsets in use are valid.
[[nodiscard]] inline bool valid_band_weight_offsets(const PredictorParams &params,
                                                    const BandParams &band,
                                                    unsigned previous) noexcept {
    if (params.mode == PredictionMode::Full && !is_valid_weight_offset(band.intra_band_offset)) {
        return false;
    }
    bool valid = true;
    for (unsigned i = 0; i < kMaxPredictionBands; ++i) {
        valid = valid && (i >= previous || is_valid_weight_offset(band.inter_band_offset[i]));
    }
    return valid;
}

/// Validates the custom weight initialization vector of one band. @req 4.6.3.3.1
///
/// @param[in] params predictor parameters with custom initialization and a valid Q.
/// @param[in] band the values of the band.
/// @param[in] previous P*z of the band.
/// @return whether every component in use is a Q-bit signed integer.
[[nodiscard]] inline bool valid_band_weight_init(const PredictorParams &params,
                                                 const BandParams &band,
                                                 unsigned previous) noexcept {
    const unsigned q = params.weight_init_resolution;
    bool valid = true;
    for (unsigned i = 0; i < kDirectionalDifferences; ++i) {
        valid = valid && (params.mode != PredictionMode::Full ||
                          fits_signed_width(band.directional_weight_init[i], q));
    }
    for (unsigned i = 0; i < kMaxPredictionBands; ++i) {
        valid = valid && (i >= previous || fits_signed_width(band.central_weight_init[i], q));
    }
    return valid;
}

/// Validates the error limits of one band, which are used with band-dependent assignment and no
/// periodic updating. @req 4.8.2.2
///
/// @param[in] fidelity valid fidelity settings.
/// @param[in] band the values of the band.
/// @return whether the limits in use fit their bit depths.
[[nodiscard]] inline bool valid_band_error_limits(const FidelityParams &fidelity,
                                                  const BandParams &band) noexcept {
    if (fidelity.periodic_update) {
        return true;
    }
    if (uses_absolute_limits(fidelity.method) &&
        fidelity.absolute.assignment == ErrorLimitAssignment::BandDependent &&
        band.absolute_error_limit > max_unsigned_of_width(fidelity.absolute.bit_depth)) {
        return false;
    }
    return !uses_relative_limits(fidelity.method) ||
           fidelity.relative.assignment != ErrorLimitAssignment::BandDependent ||
           band.relative_error_limit <= max_unsigned_of_width(fidelity.relative.bit_depth);
}

/// Validates everything about one band.
///
/// @param[in] params predictor parameters whose other values are valid.
/// @param[in] band the values of the band.
/// @param[in] z band index.
/// @return whether the values in use are valid.
[[nodiscard]] inline bool valid_band(const PredictorParams &params, const BandParams &band,
                                     std::uint32_t z) noexcept {
    const unsigned previous = previous_bands(params.prediction_bands, z);
    if (!valid_band_representative(params, band) ||
        !valid_band_weight_offsets(params, band, previous)) {
        return false;
    }
    if (params.weight_init_method == WeightInitMethod::Custom &&
        !valid_band_weight_init(params, band, previous)) {
        return false;
    }
    return valid_band_error_limits(params.fidelity, band);
}

} // namespace internal

/// Validates all predictor parameters, including the values of every band.
/// @req 4.2 4.3 4.4 4.6 4.7.2 4.8.2 4.9.1 4.10.2 4.10.4
///
/// The condition that periodic error limit updating excludes BSQ order (4.8.2.4.4) involves the
/// encoding order and is checked by validate_encoding_params.
///
/// @param[in] image a valid image.
/// @param[in] params predictor parameters with any values.
/// @return Status::Ok or Status::InvalidPredictorParameter.
[[nodiscard]] inline Status validate_predictor_params(const ImageParams &image,
                                                      const PredictorParams &params) noexcept {
    if (!internal::valid_prediction_structure(image, params) ||
        !internal::valid_weight_arithmetic(image, params) ||
        !internal::valid_weight_init_method(params) ||
        params.representative_resolution > kMaxRepresentativeResolution ||
        !internal::valid_fidelity_params(image, params.fidelity) ||
        params.bands.size() < image.nz) {
        return Status::InvalidPredictorParameter;
    }
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        if (!internal::valid_band(params, params.bands[z], z)) {
            return Status::InvalidPredictorParameter;
        }
    }
    return Status::Ok;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_PREDICTOR_PARAMS_HPP
