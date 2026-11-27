// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_PREDICTOR_MATH_HPP
#define CCSDS123X0B2_CORE_PREDICTOR_MATH_HPP

// Hardware-ready core (C++17). The calculation stages of section 4, one function each, in the
// order in which they are applied to a sample. All of them are pure: they see no stored state,
// only their arguments. Equation numbers are those of CCSDS 123.0-B-2.
//
// Widths (all intermediate values fit in 64 bits for every valid parameter set): samples need at
// most 33 bits with sign, local sums 35, local differences 35, weights 22 (Omega + 3), the
// predicted central local difference 61, and the numerator of equation (47) 59.

#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/integer_math.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/neighborhood.hpp>
#include <ccsds123x0b2/core/predictor_memory.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>

#include <array>
#include <cstdint>

namespace ccsds123 {

/// The local difference vector Uz(t) (4.5.3), kept in the same two parts as the weight vector.
/// Components that the mode or the band does not use are zero.
struct LocalDifferences {
    std::array<Sample, kDirectionalDifferences> directional = {}; ///< dN, dW, dNW
    /// Entry i - 1 is the central local difference dz-i(t) of band z - i.
    std::array<Sample, kMaxPredictionBands> central = {};
};

/// Local sum of wide neighbor-oriented type. @req 4.4.2 Equation (20).
///
/// @param[in] around the neighborhood of a sample with t > 0, in an image with NX > 1.
/// @return sigma.
[[nodiscard]] inline Sample local_sum_wide_neighbor(const Neighborhood &around) noexcept {
    const Edges &at = around.edges;
    if (at.first_row) {
        return 4 * around.west;
    }
    if (at.first_column) {
        return 2 * (around.north + around.north_east);
    }
    if (at.last_column) {
        return around.west + around.north_west + 2 * around.north;
    }
    return around.west + around.north_west + around.north + around.north_east;
}

/// Local sum of narrow neighbor-oriented type. @req 4.4.2 Equation (21).
///
/// @param[in] around the neighborhood of a sample with t > 0, in an image with NX > 1.
/// @param[in] middle smid.
/// @return sigma.
[[nodiscard]] inline Sample local_sum_narrow_neighbor(const Neighborhood &around,
                                                      Sample middle) noexcept {
    const Edges &at = around.edges;
    if (at.first_row) {
        return at.first_band ? 4 * middle : 4 * around.previous_band_west;
    }
    if (at.first_column) {
        return 2 * (around.north + around.north_east);
    }
    if (at.last_column) {
        return 2 * (around.north_west + around.north);
    }
    return around.north_west + 2 * around.north + around.north_east;
}

/// Local sum of the two column-oriented types. @req 4.4.2 Equations (22) and (23).
///
/// @param[in] around the neighborhood of a sample with t > 0.
/// @param[in] narrow whether the narrow type is used.
/// @param[in] middle smid.
/// @return sigma.
[[nodiscard]] inline Sample local_sum_column(const Neighborhood &around, bool narrow,
                                             Sample middle) noexcept {
    if (!around.edges.first_row) {
        return 4 * around.north;
    }
    if (!narrow) {
        return 4 * around.west;
    }
    return around.edges.first_band ? 4 * middle : 4 * around.previous_band_west;
}

/// The local sum sigma_z(t). @req 4.4
///
/// @param[in] type the local sum type; column-oriented when NX = 1.
/// @param[in] around the neighborhood of a sample with t > 0.
/// @param[in] middle smid.
/// @return sigma.
[[nodiscard]] inline Sample local_sum(LocalSumType type, const Neighborhood &around,
                                      Sample middle) noexcept {
    switch (type) {
    case LocalSumType::WideNeighbor:
        return local_sum_wide_neighbor(around);
    case LocalSumType::NarrowNeighbor:
        return local_sum_narrow_neighbor(around, middle);
    case LocalSumType::WideColumn:
        return local_sum_column(around, false, middle);
    default: // LocalSumType::NarrowColumn
        break;
    }
    return local_sum_column(around, true, middle);
}

/// A local difference: four times a sample representative, minus the local sum. With the
/// representative of the sample itself this is the central local difference dz(t).
/// @req 4.5.1 Equation (24).
///
/// @param[in] representative s''.
/// @param[in] sigma the local sum of the sample.
/// @return 4 s'' - sigma.
[[nodiscard]] inline Sample local_difference(Sample representative, Sample sigma) noexcept {
    return 4 * representative - sigma;
}

/// The three directional local differences. @req 4.5.2 Equations (25) to (27).
///
/// @param[in] around the neighborhood of a sample with t > 0.
/// @param[in] sigma the local sum of the sample.
/// @return dN, dW and dNW.
[[nodiscard]] inline std::array<Sample, kDirectionalDifferences>
directional_differences(const Neighborhood &around, Sample sigma) noexcept {
    std::array<Sample, kDirectionalDifferences> result = {};
    if (around.edges.first_row) {
        return result;
    }
    const bool first_column = around.edges.first_column;
    result[0] = local_difference(around.north, sigma);
    result[1] = local_difference(first_column ? around.north : around.west, sigma);
    result[2] = local_difference(first_column ? around.north : around.north_west, sigma);
    return result;
}

/// The predicted central local difference, the inner product of Wz(t) and Uz(t).
/// @req 4.7.1 Equation (36).
///
/// @param[in] weights Wz(t); unused components are zero.
/// @param[in] differences Uz(t); unused components are zero.
/// @return d-hat_z(t); zero when the band uses no local difference.
template <typename Config>
[[nodiscard]] Sample predicted_central_difference(const WeightVector &weights,
                                                  const LocalDifferences &differences) noexcept {
    // NOLINTNEXTLINE(misc-const-correctness): written unless the build leaves out every term
    Sample sum = 0;
    if constexpr (Config::kFullPredictionMode) {
        for (unsigned i = 0; i < kDirectionalDifferences; ++i) {
            sum += Sample{weights.directional[i]} * differences.directional[i];
        }
    }
    // cppcheck-suppress [knownConditionTrueFalse, unsignedLessThanZero] ; per instantiation
    if constexpr (Config::kMaxPredictionBands > 0U) {
        // cppcheck-suppress unsignedLessThanZero ; zero in a build without inter-band prediction
        for (unsigned i = 0; i < Config::kMaxPredictionBands; ++i) {
            sum += Sample{weights.central[i]} * differences.central[i];
        }
    }
    return sum;
}

/// The high-resolution predicted sample value. @req 4.7.2 Equation (37).
///
/// @param[in] difference d-hat_z(t).
/// @param[in] sigma the local sum.
/// @param[in] range smin, smax and smid.
/// @param[in] weight_resolution Omega.
/// @param[in] register_size R.
/// @return s-breve_z(t).
// NOLINTBEGIN(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline Sample high_resolution_prediction(Sample difference, Sample sigma,
                                                       const SampleRange &range,
                                                       unsigned weight_resolution,
                                                       unsigned register_size) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const Sample unit = internal::power_of_two(weight_resolution);
    const Sample wrapped =
        internal::wrap_to_register(difference + unit * (sigma - 4 * range.middle), register_size);
    const Sample quarter = 4 * unit; // 2^(Omega + 2)
    const Sample half = 2 * unit;    // 2^(Omega + 1)
    // With R < 64 the wrapped value is below 2^62 in magnitude, and with R = 64 it is the exact
    // sum, below 2^61: adding the offsets cannot overflow.
    return internal::clip(wrapped + quarter * range.middle + half, quarter * range.lower,
                          quarter * range.upper + half);
}

/// The double-resolution predicted sample value for t > 0. @req 4.7.3 Equation (38).
///
/// @param[in] high_resolution s-breve_z(t).
/// @param[in] weight_resolution Omega.
/// @return s-tilde_z(t).
[[nodiscard]] inline Sample double_resolution_prediction(Sample high_resolution,
                                                         unsigned weight_resolution) noexcept {
    return internal::floor_shift_right(high_resolution, weight_resolution + 1U);
}

/// The predicted sample value. @req 4.7.4 Equation (39).
///
/// @param[in] double_resolution s-tilde_z(t).
/// @return s-hat_z(t).
[[nodiscard]] inline Sample predicted_sample(Sample double_resolution) noexcept {
    return internal::floor_shift_right(double_resolution, 1U);
}

/// The maximum error mz(t) for t > 0. @req 4.8.2.1 Equations (42) to (45).
///
/// @param[in] method the fidelity control method.
/// @param[in] limits az and rz of the band; a limit that the method does not use is ignored.
/// @param[in] predicted s-hat_z(t).
/// @param[in] dynamic_range D.
/// @return mz(t), below 2^16.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline std::uint32_t maximum_error(FidelityMethod method,
                                                 const ErrorLimitPair &limits, Sample predicted,
                                                 unsigned dynamic_range) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    if (method == FidelityMethod::Lossless) {
        return 0U;
    }
    if (method == FidelityMethod::AbsoluteOnly) {
        return limits.absolute;
    }
    // rz < 2^16 and |s-hat| < 2^32: the product fits, and the quotient is below rz.
    const std::uint64_t product =
        std::uint64_t{limits.relative} * static_cast<std::uint64_t>(internal::absolute(predicted));
    const auto relative = static_cast<std::uint32_t>(product >> dynamic_range);
    if (method == FidelityMethod::RelativeOnly) {
        return relative;
    }
    return relative < limits.absolute ? relative : std::uint32_t{limits.absolute};
}

/// The quantizer index. With max_error = 0 it is the prediction residual itself, which is also
/// the definition for t = 0. @req 4.8.1 Equation (41).
///
/// @param[in] residual Delta_z(t) = sz(t) - s-hat_z(t), equation (40).
/// @param[in] max_error mz(t); 0 for t = 0.
/// @return qz(t).
[[nodiscard]] inline Sample quantize(Sample residual, std::uint32_t max_error) noexcept {
    const Sample step = 2 * Sample{max_error} + 1;
    const Sample magnitude = (internal::absolute(residual) + Sample{max_error}) / step;
    return internal::sign(residual) * magnitude;
}

/// The extremes of the quantizer index: every residual of a sample in [smin, smax] gives an index
/// in [-below, above]. theta_z(t) of 4.11 is the smaller of the two.
struct IndexLimits {
    Sample below = 0; ///< floor((s-hat - smin + m) / (2m + 1))
    Sample above = 0; ///< floor((smax - s-hat + m) / (2m + 1))
};

/// @req 4.11 Equation (56); with max_error = 0 it is also its first line, for t = 0.
///
/// @param[in] predicted s-hat_z(t), in [smin, smax].
/// @param[in] range smin and smax.
/// @param[in] max_error mz(t); 0 for t = 0.
/// @return the two quotients of equation (56).
[[nodiscard]] inline IndexLimits index_limits(Sample predicted, const SampleRange &range,
                                              std::uint32_t max_error) noexcept {
    const Sample step = 2 * Sample{max_error} + 1;
    IndexLimits limits;
    limits.below = (predicted - range.lower + Sample{max_error}) / step;
    limits.above = (range.upper - predicted + Sample{max_error}) / step;
    return limits;
}

/// @param[in] double_resolution s-tilde_z(t).
/// @return (-1) to the power of s-tilde_z(t), the sign factor of equation (55).
[[nodiscard]] inline Sample parity_sign(Sample double_resolution) noexcept {
    return (static_cast<std::uint64_t>(double_resolution) & 1U) == 0U ? 1 : -1;
}

/// The mapped quantizer index. @req 4.11 Equation (55).
///
/// @param[in] index qz(t), in [-limits.below, limits.above].
/// @param[in] double_resolution s-tilde_z(t).
/// @param[in] limits the limits of the quantizer index for this sample.
/// @return delta_z(t), below 2^D.
[[nodiscard]] inline std::uint32_t map_index(Sample index, Sample double_resolution,
                                             const IndexLimits &limits) noexcept {
    internal::assert_precondition(index >= -limits.below);
    internal::assert_precondition(index <= limits.above);
    const Sample theta = internal::minimum(limits.below, limits.above);
    const Sample magnitude = internal::absolute(index);
    Sample mapped = 2 * magnitude - 1;
    if (magnitude > theta) {
        mapped = magnitude + theta;
    } else if (parity_sign(double_resolution) * index >= 0) {
        mapped = 2 * magnitude; // the upper bound of the condition holds since |q| <= theta
    }
    return static_cast<std::uint32_t>(mapped);
}

/// The inverse of map_index(). @req 4.11 Equation (55).
///
/// @param[in] mapped delta_z(t), any value.
/// @param[in] double_resolution s-tilde_z(t).
/// @param[in] limits the limits of the quantizer index for this sample.
/// @param[out] index qz(t), when the result is true.
/// @return false when no quantizer index in [-limits.below, limits.above] maps to `mapped`.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of equation (55)
[[nodiscard]] inline bool unmap_index(std::uint32_t mapped, Sample double_resolution,
                                      const IndexLimits &limits, Sample &index) noexcept {
    const Sample theta = internal::minimum(limits.below, limits.above);
    const Sample value = mapped;
    if (value > 2 * theta) {
        // |q| > theta, which only the side with the larger limit can reach.
        const Sample magnitude = value - theta;
        const bool positive = limits.above > limits.below;
        index = positive ? magnitude : -magnitude;
        return magnitude <= (positive ? limits.above : limits.below);
    }
    // |q| <= theta, so q and -q are both possible indices: even values of delta take the sign of
    // (-1)^s-tilde, odd values the other one.
    const Sample magnitude = (value + 1) / 2;
    const Sample sign = parity_sign(double_resolution);
    index = (mapped & 1U) == 0U ? sign * magnitude : -sign * magnitude;
    return true;
}

/// The clipped quantizer bin center s'z(t): the reconstructed sample. With max_error = 0 and an
/// index of the compressor it is the sample itself. @req 4.9.2 Equation (48).
///
/// @param[in] predicted s-hat_z(t).
/// @param[in] index qz(t).
/// @param[in] max_error mz(t); 0 for t = 0.
/// @param[in] range smin and smax.
/// @return s'z(t).
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the order of equation (48)
[[nodiscard]] inline Sample clipped_bin_center(Sample predicted, Sample index,
                                               std::uint32_t max_error,
                                               const SampleRange &range) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    return internal::clip(predicted + index * (2 * Sample{max_error} + 1), range.lower,
                          range.upper);
}

/// What the sample representative of a sample with t > 0 depends on.
struct RepresentativeInputs {
    Sample bin_center = 0;          ///< s'z(t)
    Sample index = 0;               ///< qz(t)
    std::uint32_t max_error = 0;    ///< mz(t)
    Sample high_resolution = 0;     ///< s-breve_z(t)
    unsigned damping = 0;           ///< phi_z
    unsigned offset = 0;            ///< psi_z
    unsigned resolution = 0;        ///< Theta
    unsigned weight_resolution = 4; ///< Omega
};

/// The sample representative s''z(t) for t > 0. @req 4.9.2 Equations (46) and (47).
///
/// @param[in] in the quantities of equation (47).
/// @return s''z(t), in [smin, smax].
[[nodiscard]] inline Sample sample_representative(const RepresentativeInputs &in) noexcept {
    const Sample unit = internal::power_of_two(in.weight_resolution); // 2^Omega
    const Sample correction = internal::sign(in.index) * Sample{in.max_error} * Sample{in.offset} *
                              internal::power_of_two(in.weight_resolution - in.resolution);
    const Sample kept = internal::power_of_two(in.resolution) - Sample{in.damping};
    const Sample numerator = 4 * kept * (in.bin_center * unit - correction) +
                             Sample{in.damping} * in.high_resolution -
                             Sample{in.damping} * (2 * unit);
    const Sample doubled = internal::floor_shift_right(
        numerator, in.weight_resolution + in.resolution + 1U); // equation (47)
    return internal::floor_shift_right(doubled + 1, 1U);       // equation (46)
}

/// The double-resolution prediction error. @req 4.10.1 Equation (49).
///
/// @param[in] bin_center s'z(t).
/// @param[in] double_resolution s-tilde_z(t).
/// @return ez(t).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of equation (49)
[[nodiscard]] inline Sample prediction_error(Sample bin_center, Sample double_resolution) noexcept {
    return 2 * bin_center - double_resolution;
}

/// What the weight update scaling exponent depends on.
struct UpdateScaling {
    std::int8_t initial = 0;        ///< vmin
    std::int8_t final = 0;          ///< vmax
    unsigned interval_log2 = 4;     ///< log2(tinc)
    std::uint32_t nx = 1;           ///< NX
    unsigned dynamic_range = 2;     ///< D
    unsigned weight_resolution = 4; ///< Omega
};

/// The weight update scaling exponent rho(t). @req 4.10.2 Equation (50).
///
/// @param[in] scaling the parameters of equation (50).
/// @param[in] t the sample index within its band, above 0.
/// @return rho(t).
[[nodiscard]] inline int update_scaling_exponent(const UpdateScaling &scaling,
                                                 std::uint64_t t) noexcept {
    // t - NX is negative in the first frame, and the quotient rounds toward minus infinity.
    const Sample steps = internal::floor_shift_right(static_cast<Sample>(t) - Sample{scaling.nx},
                                                     scaling.interval_log2);
    const Sample clipped = internal::clip(scaling.initial + steps, scaling.initial, scaling.final);
    return static_cast<int>(clipped) + static_cast<int>(scaling.dynamic_range) -
           static_cast<int>(scaling.weight_resolution);
}

/// The limits of a weight value. @req 4.6.1.3 Equation (30).
struct WeightLimits {
    Sample lower = 0; ///< omega_min
    Sample upper = 0; ///< omega_max
};

/// @req 4.6.1.3 Equation (30).
///
/// @param[in] weight_resolution Omega.
/// @return omega_min and omega_max.
[[nodiscard]] inline WeightLimits weight_limits(unsigned weight_resolution) noexcept {
    const Sample bound = internal::power_of_two(weight_resolution + 2U);
    WeightLimits limits;
    limits.lower = -bound;
    limits.upper = bound - 1;
    return limits;
}

/// The new value of one weight. @req 4.10.3 Equations (51) to (54).
///
/// @param[in] weight the weight at t.
/// @param[in] difference the component of Uz(t) that the weight multiplies.
/// @param[in] error_sign sgn+(ez(t)), 1 or -1.
/// @param[in] exponent rho(t) plus the weight exponent offset of the weight, -29 to 42.
/// @param[in] limits omega_min and omega_max.
/// @return the weight at t + 1.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the order of equation (51)
[[nodiscard]] inline std::int32_t updated_weight(std::int32_t weight, Sample difference,
                                                 Sample error_sign, int exponent,
                                                 const WeightLimits &limits) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    // floor((x + 1) / 2) with x = sgn+(e) 2^-exponent d equals floor((floor(x) + 1) / 2) (note
    // after 4.10.4). For negative exponents |d| 2^-exponent stays below 2^(14 + Omega).
    const Sample signed_difference = error_sign * difference;
    const Sample scaled =
        exponent >= 0
            ? internal::floor_shift_right(signed_difference, static_cast<unsigned>(exponent))
            : signed_difference * internal::power_of_two(static_cast<unsigned>(-exponent));
    const Sample increment = internal::floor_shift_right(scaled + 1, 1U);
    return static_cast<std::int32_t>(
        internal::clip(Sample{weight} + increment, limits.lower, limits.upper));
}

/// The initial weight vector Wz(1) of default initialization. @req 4.6.3.2 Equations (33), (34).
///
/// @param[in] weight_resolution Omega.
/// @param[in] previous P*z.
/// @return Wz(1).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline WeightVector default_initial_weights(unsigned weight_resolution,
                                                          unsigned previous) noexcept {
    WeightVector weights; // the directional weights start at zero, equation (34)
    // (7 / 8) 2^Omega is an integer because Omega >= 4.
    auto value = static_cast<std::int32_t>(7 * internal::power_of_two(weight_resolution - 3U));
    for (unsigned i = 0; i < kMaxPredictionBands; ++i) {
        if (i < previous) {
            weights.central[i] = value;
            value /= 8; // not negative, so the division floors
        }
    }
    return weights;
}

/// One component of Wz(1) under custom initialization. @req 4.6.3.3.3 Equation (35).
///
/// @param[in] component the component of Lambda_z, a Q-bit signed integer.
/// @param[in] init_resolution Q.
/// @param[in] weight_resolution Omega.
/// @return the initial weight.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline std::int32_t custom_initial_weight(std::int32_t component,
                                                        unsigned init_resolution,
                                                        unsigned weight_resolution) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const unsigned shift = weight_resolution + 3U - init_resolution;
    // ceil(2^(Omega + 2 - Q) - 1) is 2^(shift - 1) - 1, and for shift = 0 it is ceil(-1 / 2) = 0.
    const Sample rounding = shift == 0U ? 0 : internal::power_of_two(shift - 1U) - 1;
    return static_cast<std::int32_t>(Sample{component} * internal::power_of_two(shift) + rounding);
}

/// The initial weight vector Wz(1) of custom initialization. @req 4.6.3.3
///
/// @param[in] params predictor parameters with custom initialization.
/// @param[in] band the values of the band.
/// @param[in] previous P*z.
/// @return Wz(1).
[[nodiscard]] inline WeightVector custom_initial_weights(const PredictorParams &params,
                                                         const BandParams &band,
                                                         unsigned previous) noexcept {
    WeightVector weights;
    for (unsigned i = 0; i < kDirectionalDifferences; ++i) {
        if (params.mode == PredictionMode::Full) {
            weights.directional[i] =
                custom_initial_weight(band.directional_weight_init[i],
                                      params.weight_init_resolution, params.weight_resolution);
        }
    }
    for (unsigned i = 0; i < kMaxPredictionBands; ++i) {
        if (i < previous) {
            weights.central[i] =
                custom_initial_weight(band.central_weight_init[i], params.weight_init_resolution,
                                      params.weight_resolution);
        }
    }
    return weights;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_PREDICTOR_MATH_HPP
