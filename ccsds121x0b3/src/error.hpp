// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_ERROR_HPP
#define CCSDS121X0B3_ERROR_HPP

// Software library (C++23). The errors that the library returns as values (std::expected).

#include <ccsds121x0b3/core/status.hpp>

#include <cstdint>

namespace ccsds121 {

/// Why an operation of the library failed.
enum class Error : std::uint8_t {
    InvalidParameter, ///< parameters (3.1.6, 4.3, 5.2.1, 6.3.3, 7.2) that the standard does not
                      ///< allow
    InvalidSamples,   ///< sample octets that do not hold whole samples of the right range
    OutputOverflow,   ///< an output given by the caller is too small
    InvalidCodedData, ///< bits that no compressor produces
    TruncatedData,    ///< the coded data ends too early
    Unsupported,      ///< a value that the standard leaves to the application or the mission
};

/// @param[in] status what a reader or a decoder of the core returned, other than Status::Ok and
///            Status::InvalidParameter (the library checks parameters itself, before it calls them).
/// @return the matching error.
[[nodiscard]] constexpr Error to_error(Status status) noexcept {
    if (status == Status::TruncatedData) {
        return Error::TruncatedData;
    }
    if (status == Status::Unsupported) {
        return Error::Unsupported;
    }
    return Error::InvalidCodedData;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_ERROR_HPP
