// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CUBE_ERROR_HPP
#define CCSDS122X1B1_CUBE_ERROR_HPP

// Library (C++23). Why an operation of the cube coder failed. Errors are values (std::expected).

#include <ccsds122x1b1/core/status.hpp>

#include <cstdint>

namespace ccsds122x1 {

/// Why an operation of the library failed.
enum class Error : std::uint8_t {
    InvalidParameter,   ///< parameters, samples or a policy that the standard does not allow
    InsufficientMemory, ///< a caller array is smaller than the parameters need
    OutputOverflow,     ///< the output (or the staging area of the coded bands) is too small
    InvalidCodedData,   ///< a header or data that no compressor can produce, or that contradicts
                        ///< the parameters
    TruncatedData,      ///< the compressed data ends before the first header is whole
    SampleRange,    ///< a sample of T-down does not fit the pixel depth of the 2D coder: the
                    ///< standard gives no rule for it, so the cube is refused, never clipped
    InvalidSamples, ///< a raw volume (raw_cube.hpp) that is not NX x NY x NZ samples of its format,
                    ///< or has a sample outside the n bits of the input
};

/// @param[in] status a core status other than Ok.
/// @return the matching error.
[[nodiscard]] constexpr Error to_error(Status status) noexcept {
    switch (status) {
    case Status::InsufficientMemory:
        return Error::InsufficientMemory;
    case Status::InvalidCodedData:
        return Error::InvalidCodedData;
    case Status::TruncatedData:
        return Error::TruncatedData;
    case Status::Ok:
    default: // Status::InvalidParameter
        break;
    }
    return Error::InvalidParameter;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CUBE_ERROR_HPP
