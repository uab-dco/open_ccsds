// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_STATUS_HPP
#define CCSDS121X0B3_CORE_STATUS_HPP

// Hardware-ready core (C++17). The plain status values that the core returns. The software layer
// turns them into std::expected errors.

#include <cstdint>

namespace ccsds121 {

/// Result of a core operation.
enum class Status : std::uint8_t {
    Ok = 0,
    /// A parameter (3.1.6, 4.3, 5.2.1) that the standard does not allow.
    InvalidParameter,
    /// Coded data that no encoder can produce.
    InvalidCodedData,
    /// Coded data that ends too early.
    TruncatedData,
    /// A field of a header (CIP or file) with a value that the standard defines but leaves to the
    /// application or the mission: an application-specific predictor, mapper or block size.
    Unsupported,
};

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_STATUS_HPP
