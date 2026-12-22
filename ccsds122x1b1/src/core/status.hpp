// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_STATUS_HPP
#define CCSDS122X1B1_CORE_STATUS_HPP

// Hardware-ready core (C++17). The plain status values that the core returns. The software layer
// turns them into std::expected errors.

#include <cstdint>

namespace ccsds122x1 {

/// Result of a core operation.
enum class Status : std::uint8_t {
    Ok = 0,
    /// A parameter of the standard (a size, a depth, a shift, a collection constraint) outside
    /// the range or the relation that CCSDS 122.1-B-1 sets.
    InvalidParameter,
    /// Memory that the caller provided is smaller than the operation needs.
    InsufficientMemory,
    /// Coded data (a header) that a compressor following the standard cannot produce: a reserved
    /// bit that is not zero, a field outside its range, nonzero padding, a refused combination.
    InvalidCodedData,
    /// Coded data that ends before the part being read does.
    TruncatedData,
};

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_STATUS_HPP
