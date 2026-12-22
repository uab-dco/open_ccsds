// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_STATUS_HPP
#define CCSDS124X0B1_CORE_STATUS_HPP

// Hardware-ready core (C++17). The plain status values that the core returns. The software layer
// turns them into std::expected errors.

#include <cstdint>

namespace ccsds124 {

/// Result of a core operation.
enum class Status : std::uint8_t {
    Ok = 0,
    /// A vector length (3.2) or a compression parameter (3.3) that the standard does not allow.
    InvalidParameter,
    /// Memory provided by the caller is smaller than the vector length requires.
    InsufficientMemory,
    /// Compressed data that no compressor can produce.
    InvalidCodedData,
    /// Compressed data that ends too early.
    TruncatedData,
};

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_STATUS_HPP
