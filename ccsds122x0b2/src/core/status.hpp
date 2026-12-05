// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_STATUS_HPP
#define CCSDS122X0B2_CORE_STATUS_HPP

// Hardware-ready core (C++17). The plain status values that the core returns. The software layer
// turns them into std::expected errors.

#include <cstdint>

namespace ccsds122 {

/// Result of a core operation.
enum class Status : std::uint8_t {
    Ok = 0,
    /// An image parameter or coding parameter that the standard does not allow.
    InvalidParameter,
    /// Memory provided by the caller is smaller than the parameters require.
    InsufficientMemory,
    /// Coded data (a segment header) that no compressor can produce.
    InvalidCodedData,
    /// Coded data that ends too early.
    TruncatedData,
};

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_STATUS_HPP
