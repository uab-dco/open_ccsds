// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_CONFIG_HPP
#define CCSDS123X0B2_CORE_CONFIG_HPP

// Hardware-ready core (C++17). Build-time feature selection. A configuration is a type with the
// constants below; the predictor takes it as a template parameter, and the logic of a feature
// that is left out is removed by `if constexpr`. Parameters that need a feature that was left out
// are rejected with Status::UnsupportedByConfiguration; for all others the results do not depend
// on the configuration.

#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>

namespace ccsds123 {

/// Everything that CCSDS 123.0-B-2 allows in the predictor.
struct AllFeatures {
    /// Largest P (4.2): the number of multipliers of the inter-band part of the prediction.
    static constexpr unsigned kMaxPredictionBands = ::ccsds123::kMaxPredictionBands;
    /// Full prediction mode (4.3): the directional local differences and their weights.
    static constexpr bool kFullPredictionMode = true;
    /// Quantizer fidelity control other than lossless (4.8): error limits, maximum error and the
    /// division of the quantizer.
    static constexpr bool kNearLossless = true;
};

/// @param[in] params predictor parameters.
/// @return whether a core built with configuration Config can process them.
template <typename Config>
[[nodiscard]] bool config_supports(const PredictorParams &params) noexcept {
    // cppcheck-suppress unsignedPositive ; the constant of the configuration varies
    static_assert(Config::kMaxPredictionBands <= ::ccsds123::kMaxPredictionBands);
    if (params.prediction_bands > Config::kMaxPredictionBands) {
        return false;
    }
    if constexpr (!Config::kFullPredictionMode) {
        if (params.mode == PredictionMode::Full) {
            return false;
        }
    }
    if constexpr (!Config::kNearLossless) {
        return params.fidelity.method == FidelityMethod::Lossless;
    } else {
        return true;
    }
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_CONFIG_HPP
