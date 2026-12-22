// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_LIMITS_HPP
#define CCSDS123X0B2_CORE_LIMITS_HPP

// Hardware-ready core (C++17). Ranges of the user-specified parameters of CCSDS 123.0-B-2, each
// with the clause that sets it. Bounds that depend on another parameter are written as functions
// next to the parameter they bound, in the *_params.hpp headers.

#include <cstdint>

namespace ccsds123 {

// Image (section 3).

/// @req 3.2.2 Largest value of each of NX, NY and NZ; the smallest is 1.
inline constexpr std::uint32_t kMaxDimension = 65536U;
/// @req 3.3.1 Smallest dynamic range D, in bits.
inline constexpr unsigned kMinDynamicRange = 2U;
/// @req 3.3.1 Largest dynamic range D, in bits.
inline constexpr unsigned kMaxDynamicRange = 32U;

// Supplementary information tables (3.5).

/// @req 3.5.2.1 Largest number of supplementary information tables, tau.
inline constexpr unsigned kMaxSupplementaryTables = 15U;
/// @req 3.5.2.2 Largest table purpose value (table 3-1).
inline constexpr unsigned kMaxTablePurpose = 15U;
/// @req 3.5.2.2 First reserved table purpose value (table 3-1).
inline constexpr unsigned kFirstReservedTablePurpose = 5U;
/// @req 3.5.2.2 Last reserved table purpose value (table 3-1).
inline constexpr unsigned kLastReservedTablePurpose = 9U;
/// @req 3.5.2.3.1 Largest integer table bit depth DI; the smallest is 1.
inline constexpr unsigned kMaxTableBitDepth = 32U;
/// @req 3.5.2.3.3 Largest float table significand bit depth DF; the smallest is 1.
inline constexpr unsigned kMaxSignificandBitDepth = 23U;
/// @req 3.5.2.3.3 Smallest float table exponent bit depth DE.
inline constexpr unsigned kMinExponentBitDepth = 2U;
/// @req 3.5.2.3.3 Largest float table exponent bit depth DE.
inline constexpr unsigned kMaxExponentBitDepth = 8U;

// Predictor (section 4).

/// @req 4.2 Largest number of bands used for prediction, P; the smallest is 0.
inline constexpr unsigned kMaxPredictionBands = 15U;
/// @req 4.3.2 Number of directional local differences of full prediction mode (N, W, NW).
inline constexpr unsigned kDirectionalDifferences = 3U;
/// @req 4.6.1.2 Smallest weight resolution Omega.
inline constexpr unsigned kMinWeightResolution = 4U;
/// @req 4.6.1.2 Largest weight resolution Omega.
inline constexpr unsigned kMaxWeightResolution = 19U;
/// @req 4.6.3.3.2 Smallest weight initialization resolution Q; the largest is Omega + 3.
inline constexpr unsigned kMinWeightInitResolution = 3U;
/// @req 4.7.2 Smallest register size R whatever D and Omega are.
inline constexpr unsigned kMinRegisterSize = 32U;
/// @req 4.7.2 Largest register size R.
inline constexpr unsigned kMaxRegisterSize = 64U;
/// @req 4.8.2.2 Largest error limit bit depth DA or DR; also at most D - 1. The smallest is 1.
inline constexpr unsigned kMaxErrorLimitBitDepth = 16U;
/// @req 4.8.2.4.2 Largest error limit update period exponent u; the smallest is 0.
inline constexpr unsigned kMaxUpdatePeriodExponent = 9U;
/// @req 4.9.1 Largest sample representative resolution Theta; the smallest is 0.
inline constexpr unsigned kMaxRepresentativeResolution = 4U;
/// @req 4.10.2 Smallest value of vmin and vmax.
inline constexpr int kMinUpdateScalingExponent = -6;
/// @req 4.10.2 Largest value of vmin and vmax.
inline constexpr int kMaxUpdateScalingExponent = 9;
/// @req 4.10.2 Smallest log2 of the weight update scaling exponent change interval tinc.
inline constexpr unsigned kMinUpdateIntervalLog2 = 4U;
/// @req 4.10.2 Largest log2 of the weight update scaling exponent change interval tinc.
inline constexpr unsigned kMaxUpdateIntervalLog2 = 11U;
/// @req 4.10.4 Smallest weight exponent offset.
inline constexpr int kMinWeightExponentOffset = -6;
/// @req 4.10.4 Largest weight exponent offset.
inline constexpr int kMaxWeightExponentOffset = 5;

// Encoder (section 5).

/// @req 5.2.2 Smallest output word size B, in bytes.
inline constexpr unsigned kMinOutputWordSize = 1U;
/// @req 5.2.2 Largest output word size B, in bytes.
inline constexpr unsigned kMaxOutputWordSize = 8U;
/// @req 5.4.3.2.2.2 5.4.3.3.3.2.2 Smallest unary length limit Umax.
inline constexpr unsigned kMinUnaryLengthLimit = 8U;
/// @req 5.4.3.2.2.2 5.4.3.3.3.2.2 Largest unary length limit Umax.
inline constexpr unsigned kMaxUnaryLengthLimit = 32U;
/// @req 5.4.3.2.3.2 5.4.3.3.4.2 Smallest initial count exponent gamma0.
inline constexpr unsigned kMinInitialCountExponent = 1U;
/// @req 5.4.3.2.3.2 5.4.3.3.4.2 Largest initial count exponent gamma0.
inline constexpr unsigned kMaxInitialCountExponent = 8U;
/// @req 5.4.3.2.3.4 5.4.3.3.4.5 Smallest rescaling counter size gamma*; also at least gamma0 + 1.
inline constexpr unsigned kMinRescalingCounterSize = 4U;
/// @req 5.4.3.2.3.4 5.4.3.3.4.5 Largest rescaling counter size gamma*.
inline constexpr unsigned kMaxRescalingCounterSize = 11U;
/// @req 5.4.3.2.3.3 Largest accumulator initialization value k''z; also at most D - 2.
inline constexpr unsigned kMaxAccumulatorInitValue = 14U;
/// @req 5.4.3.4.2.5 Largest reference sample interval r of the block-adaptive coder; at least 1.
inline constexpr unsigned kMaxReferenceSampleInterval = 4096U;

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_LIMITS_HPP
