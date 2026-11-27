// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_IMAGE_PARAMS_HPP
#define CCSDS123X0B2_CORE_IMAGE_PARAMS_HPP

// Hardware-ready core (C++17). The image of section 3: dimensions, dynamic range and sample type.

#include <ccsds123x0b2/core/integer_math.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/status.hpp>

#include <cstdint>

namespace ccsds123 {

/// A sample value, or any quantity of the same resolution (predicted value, representative,
/// reconstruction). Wide enough for signed and unsigned samples of up to 32 bits.
using Sample = std::int64_t;

/// Parameters of an image. @req 3.2 3.3
struct ImageParams {
    std::uint32_t nx = 1;            ///< width NX, 1 to 65536 (3.2.2)
    std::uint32_t ny = 1;            ///< height NY, 1 to 65536 (3.2.2)
    std::uint32_t nz = 1;            ///< number of spectral bands NZ, 1 to 65536 (3.2.2)
    std::uint8_t dynamic_range = 16; ///< D, 2 to 32 bits (3.3.1)
    bool signed_samples = false;     ///< sample type (3.2.1)
};

/// The limits of the sample values and the mid-range value. @req 3.3.2
struct SampleRange {
    Sample lower = 0;  ///< smin
    Sample upper = 0;  ///< smax
    Sample middle = 0; ///< smid
};

/// @req 3.3.2 Equations (9) and (10).
///
/// @param[in] image a valid image.
/// @return smin, smax and smid.
[[nodiscard]] inline SampleRange sample_range(const ImageParams &image) noexcept {
    const Sample half = internal::power_of_two(image.dynamic_range - 1U);
    if (image.signed_samples) {
        // NOLINTNEXTLINE(modernize-use-designated-initializers): C++17 core, which has none
        return SampleRange{-half, half - 1, 0};
    }
    // NOLINTNEXTLINE(modernize-use-designated-initializers): C++17 core, which has none
    return SampleRange{0, 2 * half - 1, half};
}

/// @param[in] value a dimension.
/// @return whether it is a valid value of NX, NY or NZ (3.2.2).
[[nodiscard]] inline bool is_valid_dimension(std::uint32_t value) noexcept {
    return value >= 1U && value <= kMaxDimension;
}

/// @req 3.2.2 3.3.1
///
/// @param[in] image the image parameters, with any values.
/// @return Status::Ok or Status::InvalidImageParameter.
[[nodiscard]] inline Status validate_image_params(const ImageParams &image) noexcept {
    if (!is_valid_dimension(image.nx) || !is_valid_dimension(image.ny) ||
        !is_valid_dimension(image.nz)) {
        return Status::InvalidImageParameter;
    }
    if (image.dynamic_range < kMinDynamicRange || image.dynamic_range > kMaxDynamicRange) {
        return Status::InvalidImageParameter;
    }
    return Status::Ok;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_IMAGE_PARAMS_HPP
