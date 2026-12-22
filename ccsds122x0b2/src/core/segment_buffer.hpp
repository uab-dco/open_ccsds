// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_SEGMENT_BUFFER_HPP
#define CCSDS122X0B2_CORE_SEGMENT_BUFFER_HPP

// Hardware-ready core (C++17). The coefficients of a segment, S blocks of 64 coefficients, in
// caller memory (4.1); the split of an image into segments; and the gathering of blocks from the
// transformed image and their scattering back. Blocks are taken in the raster scan of their DC
// coefficients in LL3 (4.1): block number m has its DC at row m / blocks_per_row and column
// m % blocks_per_row.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/status.hpp>
#include <ccsds122x0b2/core/subbands.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// @req 4.1 Memory needed for a segment.
///
/// @param[in] blocks the number of blocks S, 1 to kMaxSegmentBlocks.
/// @return 64 * S coefficients.
[[nodiscard]] constexpr std::size_t segment_buffer_size(std::uint32_t blocks) noexcept {
    return std::size_t{blocks} * kBlockCoefficients;
}

/// @req 4.1 Whether S is a valid size for a segment.
///
/// @param[in] blocks the number of blocks S.
/// @param[in] last_segment whether the segment is the last of its image.
/// @return true when 16 <= S <= 2^20, or 1 <= S <= 2^20 for the last segment.
[[nodiscard]] constexpr bool is_valid_segment_size(std::uint32_t blocks,
                                                   bool last_segment) noexcept {
    const std::uint32_t smallest = last_segment ? kMinLastSegmentBlocks : kMinSegmentBlocks;
    return blocks >= smallest && blocks <= kMaxSegmentBlocks;
}

/// @req 4.1 The number of segments of an image of block_count blocks coded with S blocks per
/// segment: all segments have S blocks except the last, which has the rest.
///
/// @param[in] block_count blocks of the image, at least 1.
/// @param[in] segment_blocks S, kMinSegmentBlocks to kMaxSegmentBlocks.
/// @return ceil(block_count / S).
[[nodiscard]] constexpr std::uint64_t segment_count(std::uint64_t block_count,
                                                    std::uint32_t segment_blocks) noexcept {
    internal::assert_precondition(block_count >= 1U);
    internal::assert_precondition(segment_blocks >= 1U);
    return (block_count + segment_blocks - 1U) / segment_blocks;
}

/// @req 4.1 The number of blocks of segment number `index` (counted from 0).
///
/// @param[in] block_count blocks of the image, at least 1.
/// @param[in] segment_blocks S.
/// @param[in] index below segment_count(block_count, segment_blocks).
/// @return S, or the remaining blocks for the last segment.
[[nodiscard]] constexpr std::uint32_t blocks_in_segment(std::uint64_t block_count,
                                                        std::uint32_t segment_blocks,
                                                        std::uint64_t index) noexcept {
    internal::assert_precondition(index < segment_count(block_count, segment_blocks));
    const std::uint64_t first = index * segment_blocks;
    const std::uint64_t remaining = block_count - first;
    return remaining < segment_blocks ? static_cast<std::uint32_t>(remaining) : segment_blocks;
}

/// The coefficients of the blocks of a segment, block after block, each in the order of
/// block_position (DC, p0 to p2, C0 to C2, H00 to H23).
class SegmentBuffer {
  public:
    /// A segment of `blocks` blocks in caller memory.
    ///
    /// @param[in] storage at least segment_buffer_size(blocks) elements; the buffer uses the first
    /// ones.
    /// @param[in] blocks the number of blocks S, 1 to kMaxSegmentBlocks.
    SegmentBuffer(ArrayView<std::int32_t> storage, std::uint32_t blocks) noexcept
        : storage_(storage.data(), segment_buffer_size(blocks)), blocks_(blocks) {
        internal::assert_in_range(blocks, 1U, kMaxSegmentBlocks);
        internal::assert_precondition(storage.size() >= segment_buffer_size(blocks));
    }

    /// @return the number of blocks S.
    [[nodiscard]] std::uint32_t block_count() const noexcept { return blocks_; }

    /// @param[in] block the block, below block_count().
    /// @param[in] index the coefficient of the block, 0 to 63.
    /// @return the coefficient.
    [[nodiscard]] std::int32_t &coefficient(std::uint32_t block, unsigned index) const noexcept {
        internal::assert_precondition(block < blocks_);
        internal::assert_precondition(index < kBlockCoefficients);
        return storage_[std::size_t{block} * kBlockCoefficients + index];
    }

  private:
    ArrayView<std::int32_t> storage_;
    std::uint32_t blocks_;
};

/// @req 4.1 Reads the blocks of a segment from the transformed image.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in] data padded_width * padded_height coefficients by rows, after the 3-level DWT (and
/// the scaling of 3.9, if used).
/// @param[in] first_block the number of the first block of the segment, in raster scan.
/// @param[out] segment receives block_count() blocks, those numbered first_block onward.
/// @return Ok; InvalidParameter when the segment goes past the last block of the image;
/// InsufficientMemory when data is too small.
[[nodiscard]] inline Status gather_segment(const ImageGeometry &geometry,
                                           ArrayView<const std::int32_t> data,
                                           std::uint64_t first_block,
                                           const SegmentBuffer &segment) noexcept {
    if (data.size() < padded_pixel_count(geometry)) {
        return Status::InsufficientMemory;
    }
    if (first_block > geometry.block_count ||
        segment.block_count() > geometry.block_count - first_block) {
        return Status::InvalidParameter;
    }
    for (std::uint32_t m = 0U; m < segment.block_count(); ++m) {
        const std::uint64_t number = first_block + m;
        const auto row = static_cast<std::uint32_t>(number / geometry.blocks_per_row);
        const auto column = static_cast<std::uint32_t>(number % geometry.blocks_per_row);
        for (unsigned i = 0U; i < kBlockCoefficients; ++i) {
            segment.coefficient(m, i) = data[block_coefficient_index(geometry, i, row, column)];
        }
    }
    return Status::Ok;
}

/// @req 4.1 Writes the blocks of a segment into the transformed image (the inverse of
/// gather_segment); coefficients of other blocks are not touched.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in] segment the blocks.
/// @param[in] first_block the number of the first block of the segment, in raster scan.
/// @param[in,out] data padded_width * padded_height coefficients by rows.
/// @return Ok; InvalidParameter when the segment goes past the last block of the image;
/// InsufficientMemory when data is too small.
[[nodiscard]] inline Status scatter_segment(const ImageGeometry &geometry,
                                            const SegmentBuffer &segment, std::uint64_t first_block,
                                            ArrayView<std::int32_t> data) noexcept {
    if (data.size() < padded_pixel_count(geometry)) {
        return Status::InsufficientMemory;
    }
    if (first_block > geometry.block_count ||
        segment.block_count() > geometry.block_count - first_block) {
        return Status::InvalidParameter;
    }
    for (std::uint32_t m = 0U; m < segment.block_count(); ++m) {
        const std::uint64_t number = first_block + m;
        const auto row = static_cast<std::uint32_t>(number / geometry.blocks_per_row);
        const auto column = static_cast<std::uint32_t>(number % geometry.blocks_per_row);
        for (unsigned i = 0U; i < kBlockCoefficients; ++i) {
            data[block_coefficient_index(geometry, i, row, column)] = segment.coefficient(m, i);
        }
    }
    return Status::Ok;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_SEGMENT_BUFFER_HPP
