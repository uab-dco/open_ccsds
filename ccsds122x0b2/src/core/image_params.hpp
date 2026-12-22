// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_IMAGE_PARAMS_HPP
#define CCSDS122X0B2_CORE_IMAGE_PARAMS_HPP

// Hardware-ready core (C++17). The parameters of an input image and the sizes derived from them:
// padding to a multiple of eight (3.2.5) and the number of blocks (4.1).

#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/status.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>

namespace ccsds122 {

/// The input image.
struct ImageParams {
    std::uint32_t width = 0;     ///< columns, kMinImageWidth to kMaxImageWidth
    std::uint32_t height = 0;    ///< rows, kMinImageHeight to kMaxImageHeight
    std::uint32_t bit_depth = 0; ///< R, kMinPixelBitDepth to the limit of table 3-1
    bool signed_pixels = false;  ///< signed (either representation) or unsigned pixels
    bool integer_dwt = true;     ///< the integer DWT (3.3.2) or the float DWT (3.3.1)
};

/// Sizes derived from an ImageParams.
struct ImageGeometry {
    std::uint32_t padded_width = 0;      ///< width rounded up to a multiple of 8
    std::uint32_t padded_height = 0;     ///< height rounded up to a multiple of 8
    std::uint32_t pad_columns = 0;       ///< columns appended at the right edge, 0 to 7
    std::uint32_t pad_rows = 0;          ///< rows appended at the bottom edge, 0 to 7 (PadRows)
    std::uint32_t blocks_per_row = 0;    ///< columns of LL3: padded_width / 8
    std::uint32_t blocks_per_column = 0; ///< rows of LL3: padded_height / 8
    std::uint64_t block_count = 0; ///< blocks in the image: blocks_per_row * blocks_per_column
};

/// @req 3.2.5 Rounds a dimension up to the next multiple of 8, the minimum padding.
///
/// @param[in] size a dimension; at most kMaxImageHeight.
/// @return the smallest multiple of 8 that is not below size.
[[nodiscard]] constexpr std::uint32_t pad_to_multiple_of_eight(std::uint32_t size) noexcept {
    internal::assert_precondition(size <= kMaxImageHeight);
    return (size + (kPaddingMultiple - 1U)) / kPaddingMultiple * kPaddingMultiple;
}

/// @req 3.2.1 table 3-1 The largest pixel bit depth for a kind of DWT and pixel.
///
/// @param[in] integer_dwt whether the integer DWT is used.
/// @param[in] signed_pixels whether pixels are signed.
/// @return the largest R.
[[nodiscard]] constexpr std::uint32_t max_pixel_bit_depth(bool integer_dwt,
                                                          bool signed_pixels) noexcept {
    if (integer_dwt) {
        return kMaxPixelBitDepthInteger;
    }
    return signed_pixels ? kMaxPixelBitDepthFloatSigned : kMaxPixelBitDepthFloatUnsigned;
}

/// @req 3.2.1, 3.2.4 Checks the parameters of an image.
///
/// @param[in] params the image.
/// @return Ok, or InvalidParameter when the width, height or bit depth is outside its range.
[[nodiscard]] constexpr Status validate_image_params(const ImageParams &params) noexcept {
    const bool width_ok = params.width >= kMinImageWidth && params.width <= kMaxImageWidth;
    const bool height_ok = params.height >= kMinImageHeight && params.height <= kMaxImageHeight;
    const bool depth_ok =
        params.bit_depth >= kMinPixelBitDepth &&
        params.bit_depth <= max_pixel_bit_depth(params.integer_dwt, params.signed_pixels);
    return (width_ok && height_ok && depth_ok) ? Status::Ok : Status::InvalidParameter;
}

/// Largest number of coefficients of a padded image that a target can address, with room for the
/// eight bytes of the largest element (the float DWT): for a target whose std::size_t is narrower
/// than 64 bits, the arrays of larger images could not be indexed or allocated. No image allowed by
/// the standard reaches this limit with a 64-bit std::size_t.
inline constexpr std::uint64_t kMaxAddressableCoefficients =
    std::uint64_t{std::numeric_limits<std::size_t>::max()} / 8U;

/// Whether this target has narrower addresses than 64 bits, so that some images allowed by the
/// standard cannot be handled (see kMaxAddressableCoefficients).
inline constexpr bool kNarrowAddresses = sizeof(std::size_t) < sizeof(std::uint64_t);

/// @req 3.2.5, 4.1 The padded size and the block structure of an image.
///
/// @param[in] params a valid image (validate_image_params gives Ok).
/// @return the geometry.
[[nodiscard]] constexpr ImageGeometry image_geometry(const ImageParams &params) noexcept {
    internal::assert_precondition(validate_image_params(params) == Status::Ok);
    ImageGeometry g;
    g.padded_width = pad_to_multiple_of_eight(params.width);
    g.padded_height = pad_to_multiple_of_eight(params.height);
    g.pad_columns = g.padded_width - params.width;
    g.pad_rows = g.padded_height - params.height;
    g.blocks_per_row = g.padded_width / kPaddingMultiple;
    g.blocks_per_column = g.padded_height / kPaddingMultiple;
    g.block_count = std::uint64_t{g.blocks_per_row} * g.blocks_per_column;
    return g;
}

/// @req 3.2.3 The image height as a decoder infers it: from the number of blocks of all the
/// segments of the image, the width, and PadRows of the last segment.
///
/// @param[in] width the image width (Part 4), kMinImageWidth to kMaxImageWidth.
/// @param[in] block_count the sum of S over the segments of the image.
/// @param[in] pad_rows PadRows of the last segment, 0 to 7.
/// @param[out] height the image height when Ok; unchanged otherwise.
/// @return Ok; InvalidParameter when the width or pad_rows is outside its range, when the blocks
/// do not fill whole block rows, or when the height is outside kMinImageHeight to kMaxImageHeight.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): width, blocks and PadRows are conventional
[[nodiscard]] constexpr Status image_height_from_blocks(std::uint32_t width,
                                                        std::uint64_t block_count,
                                                        std::uint32_t pad_rows,
                                                        std::uint32_t &height) noexcept {
    if (width < kMinImageWidth || width > kMaxImageWidth || pad_rows >= kPaddingMultiple) {
        return Status::InvalidParameter;
    }
    const std::uint64_t blocks_per_row = pad_to_multiple_of_eight(width) / kPaddingMultiple;
    if (block_count % blocks_per_row != 0U) {
        return Status::InvalidParameter;
    }
    const std::uint64_t block_rows = block_count / blocks_per_row;
    if (block_rows > kMaxImageHeight / kPaddingMultiple) {
        return Status::InvalidParameter;
    }
    const std::uint64_t padded_height = block_rows * kPaddingMultiple;
    if (padded_height < pad_rows || padded_height - pad_rows < kMinImageHeight) {
        return Status::InvalidParameter;
    }
    height = static_cast<std::uint32_t>(padded_height - pad_rows);
    return Status::Ok;
}

/// @req 3.5 to 3.8 Number of 32-bit elements of the scratch line that the DWT needs: the larger
/// of the padded width and the padded height.
///
/// @param[in] geometry the geometry of a valid image.
/// @return the number of elements.
[[nodiscard]] constexpr std::size_t dwt_scratch_size(const ImageGeometry &geometry) noexcept {
    return geometry.padded_width > geometry.padded_height ? geometry.padded_width
                                                          : geometry.padded_height;
}

/// @param[in] geometry the geometry of a valid image.
/// @return the number of coefficients of the whole padded image: padded width times padded height.
[[nodiscard]] constexpr std::uint64_t padded_pixel_count(const ImageGeometry &geometry) noexcept {
    return std::uint64_t{geometry.padded_width} * geometry.padded_height;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_IMAGE_PARAMS_HPP
