// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_PREDICTOR_HPP
#define CCSDS123X0B2_CORE_PREDICTOR_HPP

// Hardware-ready core (C++17). The predictor of section 4, in both directions. This class holds
// the parameters and runs the stages of predictor_math.hpp on one sample at a time; what grows
// with the image is in the caller's memories (predictor_memory.hpp).
//
// For each sample:
//   predict()          neighbor fetch, local sum, local differences, prediction, maximum error
//                      (4.4 to 4.7 and 4.8.2). The same in both directions.
//   compress()         quantizer and mapping (4.8.1, 4.11)
//   decompress()       inverse mapping (4.11)
//   update_state()     bin center, sample representative, central local difference, weight
//                      initialization or update (4.9, 4.5.1, 4.6.3, 4.10). The same in both.

#include <ccsds123x0b2/core/config.hpp>
#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/neighborhood.hpp>
#include <ccsds123x0b2/core/predictor_math.hpp>
#include <ccsds123x0b2/core/predictor_memory.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/sample_values.hpp>
#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds123 {

/// The predictor. Samples are processed one at a time, in the order of the entropy coder input
/// sequence (5.4.2): any BI order if initialized with SampleOrder::BandInterleaved, BSQ order if
/// initialized with SampleOrder::BandSequential. In both, the samples of each band come in
/// increasing t, and sample (z, y, x) after the samples (z', y, x) of the bands z' < z.
template <typename Config = AllFeatures> class Predictor {
  public:
    /// Prepares the predictor for one image.
    ///
    /// @param[in] image the image parameters, with any values.
    /// @param[in] params the predictor parameters, with any values. The per-band table that they
    ///            point to must stay valid and unchanged while the predictor is in use.
    /// @param[in] order the processing order.
    /// @param[in] memory memories of at least the sizes that make_predictor_memory_layout()
    ///            gives for (image, P, order). They must stay valid while the predictor is in use.
    ///            Their contents need no initialization.
    /// @return Status::Ok, Status::InvalidImageParameter, Status::InvalidPredictorParameter
    ///         (also for periodic error limit updating with BSQ order, 4.8.2.4.4),
    ///         Status::UnsupportedByConfiguration or Status::InsufficientMemory. The other member
    ///         functions may be called only after Status::Ok.
    [[nodiscard]] Status init(const ImageParams &image, const PredictorParams &params,
                              SampleOrder order, const PredictorMemory &memory) noexcept {
        const Status status = check_parameters(image, params, order);
        if (status != Status::Ok) {
            return status;
        }
        const PredictorMemoryLayout layout =
            make_predictor_memory_layout(image, params.prediction_bands, order);
        if (!memory_suffices(memory, layout)) {
            return Status::InsufficientMemory;
        }
        image_ = image;
        params_ = params;
        range_ = sample_range(image);
        layout_ = layout;
        memory_ = memory;
        load_fixed_error_limits();
        return Status::Ok;
    }

    /// Loads a periodically updated error limit value (4.8.2.4). With periodic updating, the
    /// values of an update period are loaded before the first sample of its first frame (5.4.2.2);
    /// without it, init() loads the values of the parameters and this function is not called.
    ///
    /// @param[in] kind SlotKind::AbsoluteErrorLimit or SlotKind::RelativeErrorLimit, of a kind
    ///            that the fidelity control method uses.
    /// @param[in] z the band for band-dependent limits (below NZ), else 0.
    /// @param[in] value any value.
    /// @return Status::Ok, or Status::InvalidErrorLimit when value does not fit in DA or DR bits
    ///         (4.8.2.2; nothing is loaded then).
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): z, then the value, as in the sequence
    [[nodiscard]] Status set_error_limit(SlotKind kind, std::uint32_t z,
                                         std::uint32_t value) noexcept {
        const bool absolute = kind == SlotKind::AbsoluteErrorLimit;
        const FidelityParams &fidelity = params_.fidelity;
        const ErrorLimitParams &settings = absolute ? fidelity.absolute : fidelity.relative;
        internal::assert_precondition(kind != SlotKind::MappedIndex);
        internal::assert_precondition(fidelity.periodic_update);
        internal::assert_precondition(absolute ? uses_absolute_limits(fidelity.method)
                                               : uses_relative_limits(fidelity.method));
        internal::assert_precondition(
            z < (settings.assignment == ErrorLimitAssignment::BandDependent ? image_.nz : 1U));
        if (value > max_unsigned_of_width(settings.bit_depth)) {
            return Status::InvalidErrorLimit;
        }
        ErrorLimitPair &entry = memory_.error_limits[z];
        if (absolute) {
            entry.absolute = static_cast<std::uint16_t>(value);
        } else {
            entry.relative = static_cast<std::uint16_t>(value);
        }
        return Status::Ok;
    }

    /// Compression of one sample: prediction, quantization, mapping and state update.
    ///
    /// @param[in] at coordinates of the sample; inside the image, in processing order.
    /// @param[in] sample sz(t), any value.
    /// @param[out] values every value computed for the sample; values.mapped_index is delta_z(t).
    ///             Not meaningful when the result is not Status::Ok.
    /// @return Status::Ok, or Status::InvalidSample when sample is outside [smin, smax] (the
    ///         predictor state is unchanged then).
    [[nodiscard]] Status compress(const Position &at, Sample sample,
                                  SampleValues &values) noexcept {
        assert_inside_image(at);
        if (sample < range_.lower || sample > range_.upper) {
            return Status::InvalidSample;
        }
        LocalDifferences differences;
        values.prediction = predict(at, differences);
        const Prediction &prediction = values.prediction;
        const Sample residual = sample - prediction.predicted; // equation (40)
        if constexpr (Config::kNearLossless) {
            values.quantizer_index = quantize(residual, prediction.max_error);
        } else {
            values.quantizer_index = residual;
        }
        values.mapped_index =
            map_index(values.quantizer_index, prediction.double_resolution, limits_of(prediction));
        update_state(at, differences, values);
        return Status::Ok;
    }

    /// Decompression of one sample: prediction, inverse mapping, reconstruction and state update.
    ///
    /// @param[in] at coordinates of the sample; inside the image, in processing order.
    /// @param[in] mapped_index delta_z(t), any value.
    /// @param[out] values every value computed for the sample; values.reconstructed is the
    ///             reconstructed sample s'z(t). Not meaningful when the result is not Status::Ok.
    /// @return Status::Ok, or Status::InvalidCodedData when no sample value has that mapped
    ///         index (the predictor state is unchanged then).
    [[nodiscard]] Status decompress(const Position &at, std::uint32_t mapped_index,
                                    SampleValues &values) noexcept {
        assert_inside_image(at);
        LocalDifferences differences;
        values.prediction = predict(at, differences);
        if (!unmap_index(mapped_index, values.prediction.double_resolution,
                         limits_of(values.prediction), values.quantizer_index)) {
            return Status::InvalidCodedData;
        }
        values.mapped_index = mapped_index;
        update_state(at, differences, values);
        return Status::Ok;
    }

    /// @return the layout of the memories in use.
    [[nodiscard]] const PredictorMemoryLayout &layout() const noexcept { return layout_; }

  private:
    /// @param[in] image the image parameters, with any values.
    /// @param[in] params the predictor parameters, with any values.
    /// @param[in] order the processing order.
    /// @return the status that init() returns for them, memory apart.
    [[nodiscard]] static Status check_parameters(const ImageParams &image,
                                                 const PredictorParams &params,
                                                 SampleOrder order) noexcept {
        if (validate_image_params(image) != Status::Ok) {
            return Status::InvalidImageParameter;
        }
        if (validate_predictor_params(image, params) != Status::Ok) {
            return Status::InvalidPredictorParameter;
        }
        if (order == SampleOrder::BandSequential) {
            if (params.fidelity.periodic_update) {
                return Status::InvalidPredictorParameter;
            }
        } else if (order != SampleOrder::BandInterleaved) {
            return Status::InvalidPredictorParameter;
        }
        return config_supports<Config>(params) ? Status::Ok : Status::UnsupportedByConfiguration;
    }

    /// Loads the error limits that hold for the whole image; with periodic updating the entries
    /// are set to zero until the first values arrive. @req 4.8.2.3
    void load_fixed_error_limits() noexcept {
        const FidelityParams &fidelity = params_.fidelity;
        const bool absolute = !fidelity.periodic_update && uses_absolute_limits(fidelity.method);
        const bool relative = !fidelity.periodic_update && uses_relative_limits(fidelity.method);
        for (std::uint32_t z = 0; z < image_.nz; ++z) {
            const BandParams &band = params_.bands[z];
            ErrorLimitPair entry;
            if (absolute) {
                entry.absolute = fidelity.absolute.assignment == ErrorLimitAssignment::BandDependent
                                     ? band.absolute_error_limit
                                     : fidelity.absolute.constant;
            }
            if (relative) {
                entry.relative = fidelity.relative.assignment == ErrorLimitAssignment::BandDependent
                                     ? band.relative_error_limit
                                     : fidelity.relative.constant;
            }
            memory_.error_limits[z] = entry;
        }
    }

    /// @param[in] z a band.
    /// @return az and rz of the band, as currently in force. @req 4.8.2.3
    [[nodiscard]] ErrorLimitPair limits_in_force(std::uint32_t z) const noexcept {
        const FidelityParams &fidelity = params_.fidelity;
        const std::uint32_t absolute_entry =
            fidelity.absolute.assignment == ErrorLimitAssignment::BandDependent ? z : 0U;
        const std::uint32_t relative_entry =
            fidelity.relative.assignment == ErrorLimitAssignment::BandDependent ? z : 0U;
        ErrorLimitPair limits;
        limits.absolute = memory_.error_limits[absolute_entry].absolute;
        limits.relative = memory_.error_limits[relative_entry].relative;
        return limits;
    }

    /// @param[in] at coordinates of a sample.
    void assert_inside_image([[maybe_unused]] const Position &at) const noexcept {
        internal::assert_precondition(at.z < image_.nz);
        internal::assert_precondition(at.y < image_.ny);
        internal::assert_precondition(at.x < image_.nx);
    }

    /// @param[in] prediction the prediction of a sample.
    /// @return the limits of its quantizer index, equation (56).
    [[nodiscard]] IndexLimits limits_of(const Prediction &prediction) const noexcept {
        if constexpr (Config::kNearLossless) {
            return index_limits(prediction.predicted, range_, prediction.max_error);
        } else {
            return index_limits(prediction.predicted, range_, 0U);
        }
    }

    /// @param[in] z band index.
    /// @param[in] y frame.
    /// @param[in] x position in the line.
    /// @return the stored sample representative s''z,y,x.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): z, y, x as in the standard
    [[nodiscard]] Sample representative_at(std::uint32_t z, std::uint32_t y,
                                           std::uint32_t x) const noexcept {
        Position there;
        there.z = z;
        there.y = y;
        there.x = x;
        return memory_.representatives[window_index(layout_.representatives, layout_.nx, there)];
    }

    /// The prediction of the first sample of a band. @req 4.7.3 4.7.4 Equation (38).
    ///
    /// @param[in] z band index.
    /// @return the prediction of sample (z, 0, 0).
    [[nodiscard]] Prediction predict_first_sample(std::uint32_t z) const noexcept {
        Prediction prediction;
        // The first sample of band z - 1 is its own representative, equation (46).
        prediction.double_resolution = params_.prediction_bands > 0U && z > 0U
                                           ? 2 * representative_at(z - 1U, 0U, 0U)
                                           : 2 * range_.middle;
        prediction.predicted = predicted_sample(prediction.double_resolution);
        return prediction;
    }

    /// Builds the local difference vector Uz(t) of a sample with t > 0. @req 4.5.2 4.5.3
    ///
    /// @param[in] at coordinates of the sample.
    /// @param[in] around its neighborhood.
    /// @param[in] sigma its local sum.
    /// @param[out] differences Uz(t); all zero on entry.
    void gather_differences(const Position &at, const Neighborhood &around, Sample sigma,
                            LocalDifferences &differences) const noexcept {
        if constexpr (Config::kFullPredictionMode) {
            if (params_.mode == PredictionMode::Full) {
                differences.directional = directional_differences(around, sigma);
            }
        }
        // cppcheck-suppress [knownConditionTrueFalse, unsignedLessThanZero] ; per instantiation
        if constexpr (Config::kMaxPredictionBands > 0U) {
            const unsigned previous = previous_bands(params_.prediction_bands, at.z);
            // cppcheck-suppress unsignedLessThanZero ; zero in a build without inter-band
            // prediction
            for (unsigned i = 0; i < Config::kMaxPredictionBands; ++i) {
                if (i < previous) {
                    Position there = at;
                    there.z = at.z - i - 1U;
                    differences.central[i] = memory_.central_differences[window_index(
                        layout_.central_differences, layout_.nx, there)];
                }
            }
        }
    }

    /// Everything that is known about a sample before its value or mapped index.
    ///
    /// @param[in] at coordinates of the sample.
    /// @param[out] differences Uz(t), for the weight update; all zero on entry and left so at
    ///             t = 0.
    /// @return the prediction and the maximum error.
    [[nodiscard]] Prediction predict(const Position &at,
                                     LocalDifferences &differences) const noexcept {
        if (at.y == 0U && at.x == 0U) {
            return predict_first_sample(at.z);
        }
        const Neighborhood around = read_neighborhood(memory_, layout_, at);
        Prediction prediction;
        prediction.local_sum = local_sum(params_.local_sum_type, around, range_.middle);
        gather_differences(at, around, prediction.local_sum, differences);
        prediction.predicted_central_difference = predicted_central_difference<Config>(
            memory_.weights[at.z & layout_.weight_mask], differences);
        prediction.high_resolution = high_resolution_prediction(
            prediction.predicted_central_difference, prediction.local_sum, range_,
            params_.weight_resolution, params_.register_size);
        prediction.double_resolution =
            double_resolution_prediction(prediction.high_resolution, params_.weight_resolution);
        prediction.predicted = predicted_sample(prediction.double_resolution);
        if constexpr (Config::kNearLossless) {
            prediction.max_error = maximum_error(params_.fidelity.method, limits_in_force(at.z),
                                                 prediction.predicted, image_.dynamic_range);
        }
        return prediction;
    }

    /// @param[in] z band index.
    /// @return the initial weight vector Wz(1). @req 4.6.3
    [[nodiscard]] WeightVector initial_weights(std::uint32_t z) const noexcept {
        const unsigned previous = previous_bands(params_.prediction_bands, z);
        if (params_.weight_init_method == WeightInitMethod::Custom) {
            return custom_initial_weights(params_, params_.bands[z], previous);
        }
        return default_initial_weights(params_.weight_resolution, previous);
    }

    /// @param[in] z band index.
    /// @param[in] values the values of a sample of the band with t > 0, up to its bin center.
    /// @return its sample representative. @req 4.9
    [[nodiscard]] Sample representative_of(std::uint32_t z,
                                           const SampleValues &values) const noexcept {
        const BandParams &band = params_.bands[z];
        RepresentativeInputs in;
        in.bin_center = values.reconstructed;
        in.index = values.quantizer_index;
        in.max_error = values.prediction.max_error;
        in.high_resolution = values.prediction.high_resolution;
        in.damping = band.damping;
        in.offset = band.offset;
        in.resolution = params_.representative_resolution;
        in.weight_resolution = params_.weight_resolution;
        return sample_representative(in);
    }

    /// The weight update of a sample with t > 0. @req 4.10
    ///
    /// @param[in] at coordinates of the sample.
    /// @param[in] differences Uz(t).
    /// @param[in] error ez(t).
    void update_weights(const Position &at, const LocalDifferences &differences,
                        Sample error) noexcept {
        const BandParams &band = params_.bands[at.z];
        UpdateScaling scaling;
        scaling.initial = params_.update_exponent_initial;
        scaling.final = params_.update_exponent_final;
        scaling.interval_log2 = params_.update_interval_log2;
        scaling.nx = image_.nx;
        scaling.dynamic_range = image_.dynamic_range;
        scaling.weight_resolution = params_.weight_resolution;
        const int rho = update_scaling_exponent(scaling, std::uint64_t{at.y} * image_.nx + at.x);
        const Sample error_sign = internal::sign_plus(error);
        const WeightLimits limits = weight_limits(params_.weight_resolution);
        // NOLINTNEXTLINE(misc-const-correctness): written unless the build leaves out every weight
        WeightVector &weights = memory_.weights[at.z & layout_.weight_mask];
        if constexpr (Config::kFullPredictionMode) {
            if (params_.mode == PredictionMode::Full) {
                for (unsigned i = 0; i < kDirectionalDifferences; ++i) {
                    weights.directional[i] = updated_weight(
                        weights.directional[i], differences.directional[i], error_sign,
                        rho + static_cast<int>(band.intra_band_offset), limits);
                }
            }
        }
        // cppcheck-suppress [knownConditionTrueFalse, unsignedLessThanZero] ; per instantiation
        if constexpr (Config::kMaxPredictionBands > 0U) {
            const unsigned previous = previous_bands(params_.prediction_bands, at.z);
            // cppcheck-suppress unsignedLessThanZero ; zero in a build without inter-band
            // prediction
            for (unsigned i = 0; i < Config::kMaxPredictionBands; ++i) {
                if (i < previous) {
                    weights.central[i] =
                        updated_weight(weights.central[i], differences.central[i], error_sign,
                                       rho + static_cast<int>(band.inter_band_offset[i]), limits);
                }
            }
        }
    }

    /// What both directions do once the quantizer index is known: the reconstructed sample and
    /// the sample representative are computed and stored, and the state of the band advances.
    ///
    /// @param[in] at coordinates of the sample.
    /// @param[in] differences Uz(t).
    /// @param[in,out] values the prediction and the quantizer index on entry; the reconstructed
    ///                sample and the representative are added.
    void update_state(const Position &at, const LocalDifferences &differences,
                      SampleValues &values) noexcept {
        const bool first = at.y == 0U && at.x == 0U;
        const Prediction &prediction = values.prediction;
        values.reconstructed = clipped_bin_center(prediction.predicted, values.quantizer_index,
                                                  prediction.max_error, range_);
        values.representative =
            first ? values.reconstructed : representative_of(at.z, values); // equation (46)
        internal::assert_precondition(values.representative >= range_.lower);
        internal::assert_precondition(values.representative <= range_.upper);
        memory_.representatives[window_index(layout_.representatives, layout_.nx, at)] =
            values.representative;
        if (first) {
            // There is no central local difference and no weight update at t = 0.
            memory_.weights[at.z & layout_.weight_mask] = initial_weights(at.z);
            return;
        }
        memory_.central_differences[window_index(layout_.central_differences, layout_.nx, at)] =
            local_difference(values.representative, prediction.local_sum);
        update_weights(at, differences,
                       prediction_error(values.reconstructed, prediction.double_resolution));
    }

    ImageParams image_;
    PredictorParams params_;
    SampleRange range_;
    PredictorMemoryLayout layout_;
    PredictorMemory memory_;
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_PREDICTOR_HPP
