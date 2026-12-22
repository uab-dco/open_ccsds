// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_FRAME_TRANSFORM_HPP
#define CCSDS122X0B2_CORE_FRAME_TRANSFORM_HPP

// Hardware-ready core (C++17). The integer decorrelation of a whole frame (3.2 to 3.9): padding,
// the three-level 2-D DWT and the subband weights, and the inverse path (weights removed, inverse
// DWT, padding discarded). The float DWT is not here (it is in the software layer,
// src/dwt_float.hpp).

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/dwt_2d.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/padding.hpp>
#include <ccsds122x0b2/core/status.hpp>
#include <ccsds122x0b2/core/subbands.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// @req 3.2.1 table 3-1 Whether a sample is a pixel of the image: R bits, unsigned (0 to 2^R - 1)
/// or signed (-2^(R-1) to 2^(R-1) - 1).
///
/// @param[in] params a valid image.
/// @param[in] sample any value.
/// @return whether it fits.
[[nodiscard]] constexpr bool is_pixel_of_image(const ImageParams &params,
                                               std::int32_t sample) noexcept {
    const std::int64_t half = power_of_two(params.bit_depth - 1U);
    const std::int64_t low = params.signed_pixels ? -half : 0;
    const std::int64_t high = params.signed_pixels ? half - 1 : 2 * half - 1;
    return sample >= low && sample <= high;
}

/// @req 3.2.1, 3.2.5 Whether samples are those of a padded image: every one a pixel of the image,
/// the added columns copies of the right-most column and the added rows copies of the bottom row.
/// The inverse integer DWT of a lossless stream of a compressor gives such samples.
///
/// @param[in] params a valid image.
/// @param[in] padded padded_width * padded_height samples by rows.
/// @return whether they are.
[[nodiscard]] inline bool is_padded_image(const ImageParams &params,
                                          ArrayView<const std::int32_t> padded) noexcept {
    const ImageGeometry g = image_geometry(params);
    internal::assert_precondition(padded.size() >= padded_pixel_count(g));
    for (std::uint32_t y = 0U; y < g.padded_height; ++y) {
        const std::uint32_t row = y < params.height ? y : params.height - 1U;
        for (std::uint32_t x = 0U; x < g.padded_width; ++x) {
            const std::uint32_t column = x < params.width ? x : params.width - 1U;
            const std::int32_t sample = padded[std::size_t{y} * g.padded_width + x];
            if (sample != padded[std::size_t{row} * g.padded_width + column] ||
                !is_pixel_of_image(params, sample)) {
                return false;
            }
        }
    }
    return true;
}

/// @req 3.2 to 3.9 Pads an image, transforms it with the three-level integer DWT and applies the
/// weights: what the segments are made of.
///
/// @param[in] params a valid image with the integer DWT.
/// @param[in] weights the weights (standard_weights() or the custom ones).
/// @param[in] pixels width * height samples by rows, each a pixel of the image.
/// @param[out] coefficients padded_width * padded_height weighted coefficients by rows
/// (subbands as in figure 3-2).
/// @param[in,out] scratch dwt_scratch_size(geometry) elements, unspecified on return.
/// @return Ok; InvalidParameter when the image is not valid or not for the integer DWT or a
/// sample is not a pixel of the image; InsufficientMemory when an array is too small.
[[nodiscard]] inline Status analyze_frame(const ImageParams &params, const SubbandWeights &weights,
                                          ArrayView<const std::int32_t> pixels,
                                          ArrayView<std::int32_t> coefficients,
                                          ArrayView<std::int32_t> scratch) noexcept {
    if (validate_image_params(params) != Status::Ok || !params.integer_dwt) {
        return Status::InvalidParameter;
    }
    const std::uint64_t count = std::uint64_t{params.width} * params.height;
    if (pixels.size() < count) {
        return Status::InsufficientMemory;
    }
    for (std::uint64_t i = 0U; i < count; ++i) {
        if (!is_pixel_of_image(params, pixels[static_cast<std::size_t>(i)])) {
            return Status::InvalidParameter;
        }
    }
    const ImageGeometry geometry = image_geometry(params);
    Status status = pad_image(params, pixels, coefficients);
    if (status == Status::Ok) {
        status = dwt2d_forward(geometry, coefficients, scratch);
    }
    if (status == Status::Ok) {
        scale_subbands(geometry, weights, coefficients);
    }
    return status;
}

/// @req 3.2.6, 3.4.2, 3.6, 3.8, 3.9.2 The inverse of analyze_frame: removes the weights, applies
/// the inverse DWT and discards the padding. The coefficients must be ones that the forward path
/// can produce (the inverse transform computes in 64 bits and stores 32-bit results).
///
/// @param[in] params a valid image with the integer DWT.
/// @param[in] weights the weights.
/// @param[in,out] coefficients padded_width * padded_height weighted coefficients by rows;
/// unspecified on return.
/// @param[out] image width * height samples by rows.
/// @param[in,out] scratch dwt_scratch_size(geometry) elements, unspecified on return.
/// @return Ok; InvalidParameter when the image is not valid or not for the integer DWT;
/// InsufficientMemory when an array is too small.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the arrays of the inverse path
[[nodiscard]] inline Status synthesize_frame(const ImageParams &params,
                                             const SubbandWeights &weights,
                                             ArrayView<std::int32_t> coefficients,
                                             ArrayView<std::int32_t> image,
                                             ArrayView<std::int32_t> scratch) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    if (validate_image_params(params) != Status::Ok || !params.integer_dwt) {
        return Status::InvalidParameter;
    }
    const ImageGeometry geometry = image_geometry(params);
    if (coefficients.size() < padded_pixel_count(geometry)) {
        return Status::InsufficientMemory;
    }
    unscale_subbands(geometry, weights, coefficients);
    Status status = dwt2d_inverse(geometry, coefficients, scratch);
    if (status == Status::Ok) {
        const ArrayView<const std::int32_t> padded(coefficients.data(), coefficients.size());
        status = unpad_image(params, padded, image);
    }
    return status;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_FRAME_TRANSFORM_HPP
