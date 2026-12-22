// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_BLOCK_ADAPTIVE_STATUS_HPP
#define CCSDS123X0B2_BLOCK_ADAPTIVE_STATUS_HPP

// Hardware-ready code (C++17). The block-adaptive coder is the adaptive entropy coder of CCSDS
// 121.0-B-2, as far as CCSDS 123.0-B-2 uses it: preprocessor bypassed, no reference samples, no
// packets. The files of this directory are self-contained: they include only one another and C++
// standard headers, so that they can move to a CCSDS 121.0-B-2 project.

#include <cstdint>

namespace ccsds123::block_adaptive {

/// Result of an operation of the block-adaptive coder.
enum class Status : std::uint8_t {
    Ok = 0,
    /// A parameter is outside its range.
    InvalidParameter,
    /// Coded data that does not follow the format of CCSDS 121.0-B-2.
    InvalidCodedData,
    /// Coded data that ends too early.
    TruncatedData,
};

} // namespace ccsds123::block_adaptive

#endif // CCSDS123X0B2_BLOCK_ADAPTIVE_STATUS_HPP
