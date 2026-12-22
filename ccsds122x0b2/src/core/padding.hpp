// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_PADDING_HPP
#define CCSDS122X0B2_CORE_PADDING_HPP

// Hardware-ready core (C++17). Padding of the image to a multiple of eight in both dimensions
// (3.2.5) and its removal after decompression (3.2.6). The padded image is stored by rows with a
// pitch (distance between rows) equal to the padded width.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/status.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// @req 3.2.5 a) 2), b) 2) The source coordinate of a pixel of the padded image: appended columns
/// copy the right-most column and appended rows copy the last row.
///
/// @param[in] index a column or row of the padded image.
/// @param[in] size the width or height of the unpadded image; at least 1.
/// @return index when it is inside the image, size - 1 otherwise.
[[nodiscard]] constexpr std::uint32_t padded_source_index(std::uint32_t index,
                                                          std::uint32_t size) noexcept {
    internal::assert_precondition(size >= 1U);
    return index < size ? index : size - 1U;
}

/// @req 3.2.5 Builds the padded image from the input image.
///
/// @param[in] params a valid image.
/// @param[in] source width * height samples, row by row.
/// @param[out] padded padded_width * padded_height samples, row by row, receives the image with
/// the appended columns at the right edge and the appended rows at the bottom edge.
/// @return Ok; InsufficientMemory when source or padded is smaller than needed.
[[nodiscard]] inline Status pad_image(const ImageParams &params,
                                      ArrayView<const std::int32_t> source,
                                      ArrayView<std::int32_t> padded) noexcept {
    internal::assert_precondition(validate_image_params(params) == Status::Ok);
    const ImageGeometry g = image_geometry(params);
    if (source.size() < std::uint64_t{params.width} * params.height ||
        padded.size() < padded_pixel_count(g)) {
        return Status::InsufficientMemory;
    }
    for (std::uint32_t row = 0; row < g.padded_height; ++row) {
        const std::size_t from =
            std::size_t{padded_source_index(row, params.height)} * params.width;
        const std::size_t to = std::size_t{row} * g.padded_width;
        for (std::uint32_t column = 0; column < g.padded_width; ++column) {
            padded[to + column] = source[from + padded_source_index(column, params.width)];
        }
    }
    return Status::Ok;
}

/// @req 3.2.6 Discards the rows and columns added for padding.
///
/// @param[in] params a valid image.
/// @param[in] padded padded_width * padded_height samples, row by row.
/// @param[out] image width * height samples, row by row.
/// @return Ok; InsufficientMemory when padded or image is smaller than needed.
[[nodiscard]] inline Status unpad_image(const ImageParams &params,
                                        ArrayView<const std::int32_t> padded,
                                        ArrayView<std::int32_t> image) noexcept {
    internal::assert_precondition(validate_image_params(params) == Status::Ok);
    const ImageGeometry g = image_geometry(params);
    if (padded.size() < padded_pixel_count(g) ||
        image.size() < std::uint64_t{params.width} * params.height) {
        return Status::InsufficientMemory;
    }
    for (std::uint32_t row = 0; row < params.height; ++row) {
        for (std::uint32_t column = 0; column < params.width; ++column) {
            image[std::size_t{row} * params.width + column] =
                padded[std::size_t{row} * g.padded_width + column];
        }
    }
    return Status::Ok;
}

/// @req 3.2.6, 4.2.5.2.7 Discards the rows and columns added for padding and transposes, for
/// TransposeImg 1: the sample at (row, column) of the coded image goes to (column, row).
///
/// @param[in] params a valid image: the coded one.
/// @param[in] padded padded_width * padded_height samples, row by row.
/// @param[out] image params.height samples a row, params.width rows.
/// @return Ok; InsufficientMemory when padded or image is smaller than needed.
[[nodiscard]] inline Status unpad_image_transposed(const ImageParams &params,
                                                   ArrayView<const std::int32_t> padded,
                                                   ArrayView<std::int32_t> image) noexcept {
    internal::assert_precondition(validate_image_params(params) == Status::Ok);
    const ImageGeometry g = image_geometry(params);
    if (padded.size() < padded_pixel_count(g) ||
        image.size() < std::uint64_t{params.width} * params.height) {
        return Status::InsufficientMemory;
    }
    for (std::uint32_t row = 0; row < params.height; ++row) {
        for (std::uint32_t column = 0; column < params.width; ++column) {
            image[std::size_t{column} * params.height + row] =
                padded[std::size_t{row} * g.padded_width + column];
        }
    }
    return Status::Ok;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_PADDING_HPP
