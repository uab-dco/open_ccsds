// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_STATUS_HPP
#define CCSDS123X0B2_CORE_STATUS_HPP

// Hardware-ready core (C++17). The plain status values that the core returns. The software layer
// turns them into std::expected errors.

#include <cstdint>

namespace ccsds123 {

/// Result of a core operation.
enum class Status : std::uint8_t {
    Ok = 0,
    /// An image parameter is outside its range (section 3).
    InvalidImageParameter,
    /// A predictor parameter is outside its range or inconsistent with another one (section 4).
    InvalidPredictorParameter,
    /// An encoding parameter is outside its range or inconsistent with another one (section 5).
    InvalidEncodingParameter,
    /// A header option or a supplementary information table is invalid or inconsistent (3.5, 5.3).
    InvalidHeaderParameter,
    /// The parameters are valid for the standard but need a feature that this build of the core
    /// does not include (see config.hpp).
    UnsupportedByConfiguration,
    /// Memory provided by the caller is smaller than the parameters require.
    InsufficientMemory,
    /// An input sample is outside the range of the dynamic range (3.3).
    InvalidSample,
    /// An error limit value does not fit in its bit depth (4.8.2.2).
    InvalidErrorLimit,
    /// Compressed data that no compressor can produce.
    InvalidCodedData,
    /// Compressed data that ends too early.
    TruncatedData,
    /// The output buffer is too small for the compressed image.
    OutputOverflow,
    /// The header omits a table that is needed and the caller did not supply its values.
    MissingSideInformation,
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_STATUS_HPP
