// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// A constructor of the image parameters of the core for the harnesses. Test code, not library code.
#ifndef CCSDS122X0B2_FUZZ_IMAGE_SUPPORT_HPP
#define CCSDS122X0B2_FUZZ_IMAGE_SUPPORT_HPP

#include <ccsds122x0b2/core/image_params.hpp>

#include <cstdint>

namespace testing122 {

/// @param[in] width the width.
/// @param[in] height the height.
/// @param[in] bit_depth the bit depth.
/// @param[in] is_signed whether pixels are signed.
/// @param[in] integer whether the integer DWT is used.
/// @return the parameters, valid or not.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of the image in their order
inline ccsds122::ImageParams image_params(std::uint32_t width, std::uint32_t height,
                                          std::uint32_t bit_depth, bool is_signed, bool integer) {
    return {.width = width,
            .height = height,
            .bit_depth = bit_depth,
            .signed_pixels = is_signed,
            .integer_dwt = integer};
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_IMAGE_SUPPORT_HPP
