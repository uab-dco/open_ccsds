// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_DWT_2D_HPP
#define CCSDS122X0B2_CORE_DWT_2D_HPP

// Hardware-ready core (C++17). The integer 2-D DWT: one level (3.5), its inverse (3.6), three
// levels (3.7) and their inverse (3.8). The image is held by rows with a pitch (distance between
// rows) and transformed in place into the layout of figures 3-1(c) and 3-2: at every level the
// low-pass half goes to the left (rows) and to the top (columns), the high-pass half to the right
// and to the bottom, so that LL is at the top left, HL at the top right, HH at the bottom right
// and LH at the bottom left, and the next level transforms the LL quarter.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/dwt_int_1d.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/status.hpp>
#include <ccsds122x0b2/core/strided_view.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122::internal {

/// Asserts the contract of a single-level 2-D DWT on a region.
///
/// @param[in] width the columns of the region.
/// @param[in] height the rows of the region.
/// @param[in] pitch the distance between rows.
/// @param[in] scratch_size the elements of the scratch memory.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the numbers of a region in their order
constexpr void assert_dwt_region([[maybe_unused]] std::size_t width,
                                 [[maybe_unused]] std::size_t height,
                                 [[maybe_unused]] std::size_t pitch,
                                 [[maybe_unused]] std::size_t scratch_size) noexcept {
    assert(width % 2U == 0U && height % 2U == 0U && pitch >= width);
    assert(width >= 2U * kMinDwtHalfLength && height >= 2U * kMinDwtHalfLength);
    assert(scratch_size >= (width > height ? width : height));
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace ccsds122::internal

namespace ccsds122 {

/// @req 3.5 Single-level 2-D integer DWT of the top-left width x height region of an array: the
/// 1-D DWT of each row first (low-pass half to the left, high-pass half to the right), then the
/// 1-D DWT of each column of the whole region (low-pass half to the top, high-pass half to the
/// bottom). The row-first order matters, because the integer transform is not linear.
///
/// @param[in,out] data the array, by rows; holds at least (height - 1) * pitch + width elements.
/// @param[in] pitch distance between rows, at least width.
/// @param[in] width columns of the region: even, at least 2 * kMinDwtHalfLength.
/// @param[in] height rows of the region: even, at least 2 * kMinDwtHalfLength.
/// @param[in,out] scratch memory for one line: at least max(width, height) elements; its content
/// on return is unspecified.
inline void dwt2d_forward_level(ArrayView<std::int32_t> data, std::size_t pitch, std::size_t width,
                                std::size_t height, ArrayView<std::int32_t> scratch) noexcept {
    internal::assert_dwt_region(width, height, pitch, scratch.size());
    const ArrayView<const std::int32_t> line(scratch.data(), scratch.size());
    for (std::size_t row = 0U; row < height; ++row) {
        for (std::size_t i = 0U; i < width; ++i) {
            scratch[i] = data[row * pitch + i];
        }
        dwt_int_forward_1d(
            StridedView<const std::int32_t>(line, 0U, width, 1U),
            StridedView<std::int32_t>(data, row * pitch, width / 2U, 1U),
            StridedView<std::int32_t>(data, row * pitch + width / 2U, width / 2U, 1U));
    }
    for (std::size_t column = 0U; column < width; ++column) {
        for (std::size_t i = 0U; i < height; ++i) {
            scratch[i] = data[i * pitch + column];
        }
        dwt_int_forward_1d(
            StridedView<const std::int32_t>(line, 0U, height, 1U),
            StridedView<std::int32_t>(data, column, height / 2U, pitch),
            StridedView<std::int32_t>(data, (height / 2U) * pitch + column, height / 2U, pitch));
    }
}

/// @req 3.6 The inverse of dwt2d_forward_level: each column first (the top half is the low-pass,
/// the bottom half the high-pass part), then each row (left half low-pass, right half high-pass).
///
/// @param[in,out] data the array, by rows, holding the subbands of one level in the top-left
/// width x height region; receives the reconstructed region.
/// @param[in] pitch distance between rows, at least width.
/// @param[in] width columns of the region: even, at least 2 * kMinDwtHalfLength.
/// @param[in] height rows of the region: even, at least 2 * kMinDwtHalfLength.
/// @param[in,out] scratch memory for one line: at least max(width, height) elements; its content
/// on return is unspecified.
inline void dwt2d_inverse_level(ArrayView<std::int32_t> data, std::size_t pitch, std::size_t width,
                                std::size_t height, ArrayView<std::int32_t> scratch) noexcept {
    internal::assert_dwt_region(width, height, pitch, scratch.size());
    const ArrayView<const std::int32_t> line(scratch.data(), scratch.size());
    for (std::size_t column = 0U; column < width; ++column) {
        for (std::size_t i = 0U; i < height; ++i) {
            scratch[i] = data[i * pitch + column];
        }
        dwt_int_inverse_1d(StridedView<const std::int32_t>(line, 0U, height / 2U, 1U),
                           StridedView<const std::int32_t>(line, height / 2U, height / 2U, 1U),
                           StridedView<std::int32_t>(data, column, height, pitch));
    }
    for (std::size_t row = 0U; row < height; ++row) {
        for (std::size_t i = 0U; i < width; ++i) {
            scratch[i] = data[row * pitch + i];
        }
        dwt_int_inverse_1d(StridedView<const std::int32_t>(line, 0U, width / 2U, 1U),
                           StridedView<const std::int32_t>(line, width / 2U, width / 2U, 1U),
                           StridedView<std::int32_t>(data, row * pitch, width, 1U));
    }
}

/// @req 3.7 The three-level 2-D integer DWT of a padded image, in place: level 1 on the whole
/// image, level 2 on its LL1 quarter, level 3 on LL2. The result holds the ten subbands in the
/// layout of figure 3-2 (see subbands.hpp). The weights of 3.9 are not applied.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in,out] data padded_width * padded_height samples by rows (pitch = padded_width);
/// receives the coefficients. Each sample must be within the limits of table 3-1.
/// @param[in,out] scratch at least dwt_scratch_size(geometry) elements; unspecified on return.
/// @return Ok; InsufficientMemory when data or scratch is too small.
[[nodiscard]] inline Status dwt2d_forward(const ImageGeometry &geometry,
                                          ArrayView<std::int32_t> data,
                                          ArrayView<std::int32_t> scratch) noexcept {
    if (data.size() < padded_pixel_count(geometry) || scratch.size() < dwt_scratch_size(geometry)) {
        return Status::InsufficientMemory;
    }
    for (unsigned level = 0U; level < kDwtLevels; ++level) {
        dwt2d_forward_level(data, geometry.padded_width, geometry.padded_width >> level,
                            geometry.padded_height >> level, scratch);
    }
    return Status::Ok;
}

/// @req 3.8 The inverse of dwt2d_forward: level 3 first, on the LL3, LH3, HL3, HH3 corner, then
/// level 2, then level 1.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in,out] data padded_width * padded_height coefficients by rows; receives the padded
/// image.
/// @param[in,out] scratch at least dwt_scratch_size(geometry) elements; unspecified on return.
/// @return Ok; InsufficientMemory when data or scratch is too small.
[[nodiscard]] inline Status dwt2d_inverse(const ImageGeometry &geometry,
                                          ArrayView<std::int32_t> data,
                                          ArrayView<std::int32_t> scratch) noexcept {
    if (data.size() < padded_pixel_count(geometry) || scratch.size() < dwt_scratch_size(geometry)) {
        return Status::InsufficientMemory;
    }
    for (unsigned level = kDwtLevels; level > 0U; --level) {
        dwt2d_inverse_level(data, geometry.padded_width, geometry.padded_width >> (level - 1U),
                            geometry.padded_height >> (level - 1U), scratch);
    }
    return Status::Ok;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_DWT_2D_HPP
