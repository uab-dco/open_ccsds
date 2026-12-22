// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_PARAMS_HPP
#define CCSDS121X0B3_CORE_PARAMS_HPP

// Hardware-ready core (C++17). The user parameters of CCSDS 121.0-B-3 and the check of every
// range. The number of samples N and the packet or file packaging are not parameters of the core.

#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/status.hpp>

#include <cstdint>

namespace ccsds121 {

/// @req 4.4 Data sense: how the n-bit samples are read.
enum class Sense : std::uint8_t {
    Unsigned = 0, ///< 0 to 2^n - 1 (the "positive" sense of 6.3.3.5.2.2 e)
    Signed = 1,   ///< -2^(n-1) to 2^(n-1) - 1, two's complement
};

/// @req 4.1 to 4.2.6 The preprocessor.
enum class PreprocessorMode : std::uint8_t {
    Absent = 0,    ///< no preprocessor: the samples go straight to the entropy coder (4.1.1)
    Bypass = 1,    ///< bypass predictor, predicted value 0, mapper kept (4.2.3)
    UnitDelay = 2, ///< unit-delay predictor and mapper, with reference samples (4.2.5, 4.2.6)
};

/// The parameters of a compression run.
struct Params {
    std::uint32_t resolution = 8U;         ///< n, bits per sample, 1 to 32
    std::uint32_t block_size = 16U;        ///< J, samples per block: 8, 16, 32 or 64
    std::uint32_t reference_interval = 1U; ///< r, blocks per reference sample interval, 1 to 4096
    bool restricted = false;               ///< Restricted set of code options (5.2.1.1)
    Sense sense = Sense::Unsigned;
    PreprocessorMode preprocessor = PreprocessorMode::UnitDelay;
};

/// @req 3.1.6 Checks a block size.
///
/// @param[in] block_size J.
/// @return whether J is 8, 16, 32 or 64.
[[nodiscard]] constexpr bool is_valid_block_size(std::uint32_t block_size) noexcept {
    return block_size == 8U || block_size == 16U || block_size == 32U || block_size == 64U;
}

/// The single point that says which data senses go with which preprocessor modes.
///
/// 6.3.3.5.2.2 e says that the "positive" sense is mandatory "if preprocessor is bypassed or
/// preprocessor absent". 4.2.3 keeps the mapper after a bypass predictor to map negative samples,
/// which need the two's complement sense. The interpretation taken here: only an absent
/// preprocessor, which has no mapper, requires the
/// positive sense. To take the other one, change this function.
///
/// @req 6.3.3.5.2.2 e
/// @param[in] mode a preprocessor mode.
/// @param[in] sense a data sense.
/// @return whether the pair is allowed.
[[nodiscard]] constexpr bool is_sense_allowed(PreprocessorMode mode, Sense sense) noexcept {
    return mode != PreprocessorMode::Absent || sense == Sense::Unsigned;
}

/// @req 4.2.6 Whether the preprocessor uses reference samples: when, and only when, it predicts
/// from earlier samples, which only the unit-delay predictor does here.
///
/// @param[in] mode a preprocessor mode.
/// @return true for the unit-delay predictor.
[[nodiscard]] constexpr bool uses_reference_samples(PreprocessorMode mode) noexcept {
    return mode == PreprocessorMode::UnitDelay;
}

/// Checks every range of the parameters. A raw value outside an enumeration (a value that was
/// cast to the enumeration type) is refused too.
///
/// The restricted flag is accepted for every n. The standard defines the Restricted set for
/// n <= 4 (5.2.1.1) but gives the columns of table 5-1 for larger n as well, the same as the Basic
/// ones; the flag then changes nothing.
///
/// @req 3.1.6, 4.3, 5.2.1.1
/// @param[in] params the parameters.
/// @return Status::Ok, or Status::InvalidParameter when n is outside 1 to 32, J is not 8, 16, 32
///         or 64, r is outside 1 to 4096, an enumeration holds no defined value, or the sense does
///         not go with the preprocessor mode (is_sense_allowed).
[[nodiscard]] constexpr Status validate_params(const Params &params) noexcept {
    if (params.resolution < kMinResolution || params.resolution > kMaxResolution) {
        return Status::InvalidParameter;
    }
    if (!is_valid_block_size(params.block_size)) {
        return Status::InvalidParameter;
    }
    if (params.reference_interval < kMinReferenceInterval ||
        params.reference_interval > kMaxReferenceInterval) {
        return Status::InvalidParameter;
    }
    if (params.sense != Sense::Unsigned && params.sense != Sense::Signed) {
        return Status::InvalidParameter;
    }
    if (params.preprocessor != PreprocessorMode::Absent &&
        params.preprocessor != PreprocessorMode::Bypass &&
        params.preprocessor != PreprocessorMode::UnitDelay) {
        return Status::InvalidParameter;
    }
    if (!is_sense_allowed(params.preprocessor, params.sense)) {
        return Status::InvalidParameter;
    }
    return Status::Ok;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_PARAMS_HPP
