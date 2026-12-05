// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_SUBBANDS_HPP
#define CCSDS122X0B2_CORE_SUBBANDS_HPP

// Hardware-ready core (C++17). Where the ten subbands lie in the transformed image (figure 3-2),
// the scaling of the subbands by their weights (3.9), and the structure of a block: the position
// of each of its 64 coefficients (4.1, tables 4-1 and 4-2).
//
// Layout of the transformed array, padded width W and padded height H. The level-l subbands have
// W / 2^l columns and H / 2^l rows. HL_l (horizontally high-pass) starts at column W / 2^l, row 0;
// LH_l at column 0, row H / 2^l; HH_l at column W / 2^l, row H / 2^l; LL3 at the origin.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// A rectangle of the transformed array.
struct SubbandRegion {
    std::uint32_t column = 0; ///< first column
    std::uint32_t row = 0;    ///< first row
    std::uint32_t width = 0;  ///< columns
    std::uint32_t height = 0; ///< rows
};

/// @req 3.7 The level of decomposition of a subband.
///
/// @param[in] subband a subband.
/// @return 1 for HH1, HL1 and LH1; 2 for HH2, HL2 and LH2; 3 for the level-3 subbands and LL3.
[[nodiscard]] constexpr unsigned subband_level(Subband subband) noexcept {
    // In the order HH1 HL1 LH1 HH2 HL2 LH2 HH3 HL3 LH3 LL3.
    constexpr std::array<unsigned, kSubbandCount> kLevels = {1U, 1U, 1U, 2U, 2U,
                                                             2U, 3U, 3U, 3U, 3U};
    return kLevels[subband_index(subband)];
}

/// @req 3.5, 3.7 figure 3-2 The place of a subband in the transformed array.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in] subband the subband.
/// @return its rectangle: W / 2^l by H / 2^l, at the origin for LL3, to the right for HL, below
/// for LH and diagonal for HH.
[[nodiscard]] constexpr SubbandRegion subband_region(const ImageGeometry &geometry,
                                                     Subband subband) noexcept {
    // Whether the subband is horizontally high-pass (to the right of the LL quarter of its level)
    // and whether it is vertically high-pass (below it), in the order HH1 HL1 LH1 HH2 HL2 LH2 HH3
    // HL3 LH3 LL3: HL is high-pass horizontally, LH vertically, HH both ways, LL3 neither.
    constexpr std::array<bool, kSubbandCount> kRight = {true,  true, false, true,  true,
                                                        false, true, true,  false, false};
    constexpr std::array<bool, kSubbandCount> kBelow = {true, false, true,  true, false,
                                                        true, true,  false, true, false};
    const unsigned level = subband_level(subband);
    SubbandRegion region;
    region.width = geometry.padded_width >> level;
    region.height = geometry.padded_height >> level;
    region.column = kRight[subband_index(subband)] ? region.width : 0U;
    region.row = kBelow[subband_index(subband)] ? region.height : 0U;
    return region;
}

/// @req 3.9.2 Multiplies every coefficient by the weight of its subband, in place.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in] weights the weights (standard_weights() for the standard ones).
/// @param[in,out] data padded_width * padded_height coefficients by rows, the output of the 3-level
/// integer DWT; each product must fit in 32 bits, as the limits of table 3-1 assure.
inline void scale_subbands(const ImageGeometry &geometry, const SubbandWeights &weights,
                           ArrayView<std::int32_t> data) noexcept {
    internal::assert_precondition(data.size() >= padded_pixel_count(geometry));
    for (std::size_t s = 0U; s < kSubbandCount; ++s) {
        const SubbandRegion r = subband_region(geometry, static_cast<Subband>(s));
        for (std::uint32_t y = 0U; y < r.height; ++y) {
            for (std::uint32_t x = 0U; x < r.width; ++x) {
                std::int32_t &value =
                    data[std::size_t{r.row + y} * geometry.padded_width + r.column + x];
                value = apply_weight(value, weights.exponent[s]);
            }
        }
    }
}

/// @req 3.9.2 Undoes scale_subbands: divides every coefficient by the weight of its subband.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in] weights the weights used to scale.
/// @param[in,out] data padded_width * padded_height weighted coefficients by rows.
inline void unscale_subbands(const ImageGeometry &geometry, const SubbandWeights &weights,
                             ArrayView<std::int32_t> data) noexcept {
    internal::assert_precondition(data.size() >= padded_pixel_count(geometry));
    for (std::size_t s = 0U; s < kSubbandCount; ++s) {
        const SubbandRegion r = subband_region(geometry, static_cast<Subband>(s));
        for (std::uint32_t y = 0U; y < r.height; ++y) {
            for (std::uint32_t x = 0U; x < r.width; ++x) {
                std::int32_t &value =
                    data[std::size_t{r.row + y} * geometry.padded_width + r.column + x];
                value = remove_weight(value, weights.exponent[s]);
            }
        }
    }
}

/// Where one coefficient of a block lies, relative to the DC coefficient at (r, c) of LL3: in the
/// subband `subband`, at row scale * r + row_offset and column scale * c + column_offset.
struct BlockPosition {
    Subband subband = Subband::LL3; ///< subband of origin
    std::uint8_t scale = 1;         ///< 1 (LL3 and the parents), 2 (children) or 4 (grandchildren)
    std::uint8_t row_offset = 0;    ///< 0 to scale - 1
    std::uint8_t column_offset = 0; ///< 0 to scale - 1
};

/// @req 4.1 table 4-2 The subband of origin of the parent, a child or a grandchild of a family.
///
/// @param[in] family 0 (HL), 1 (LH) or 2 (HH).
/// @param[in] level 3 for the parent, 2 for the children, 1 for the grandchildren.
/// @return the subband.
[[nodiscard]] constexpr Subband family_subband(unsigned family, unsigned level) noexcept {
    internal::assert_in_range(family, 0U, 2U);
    internal::assert_in_range(level, 1U, 3U);
    constexpr std::array<Subband, 9> kTable = {Subband::HL1, Subband::LH1, Subband::HH1,
                                               Subband::HL2, Subband::LH2, Subband::HH2,
                                               Subband::HL3, Subband::LH3, Subband::HH3};
    return kTable[(level - 1U) * 3U + family];
}

/// @req 4.1 table 4-1, 4.5.4.2 The position of coefficient `index` of a block. The coefficients are
/// numbered in the order of the standard: 0 is the DC coefficient; 1 to 3 are p0, p1, p2; 4 to 15
/// are the members of C0, C1, C2 (four each); 16 to 63 are the members of H00, H01, H02, H03, H10,
/// ..., H23 (four each). The members of Ci and Hij follow the order of table 4-1: for a group of
/// four, member m lies at row offset m / 2 and column offset m % 2 of the 2 x 2 square.
///
/// @param[in] index 0 to 63.
/// @return the position.
[[nodiscard]] constexpr BlockPosition block_position(unsigned index) noexcept {
    internal::assert_precondition(index < kBlockCoefficients);
    BlockPosition p;
    if (index == 0U) {
        return p;
    }
    if (index <= 3U) { // parents p0, p1, p2
        p.subband = family_subband(index - 1U, 3U);
        return p;
    }
    if (index <= 15U) { // children C_i
        const unsigned offset = index - 4U;
        p.subband = family_subband(offset / 4U, 2U);
        p.scale = 2U;
        p.row_offset = static_cast<std::uint8_t>((offset % 4U) / 2U);
        p.column_offset = static_cast<std::uint8_t>(offset % 2U);
        return p;
    }
    const unsigned offset = index - 16U; // grandchildren H_ij, member m
    const unsigned group = (offset % 16U) / 4U;
    const unsigned member = offset % 4U;
    p.subband = family_subband(offset / 16U, 1U);
    p.scale = 4U;
    p.row_offset = static_cast<std::uint8_t>(2U * (group / 2U) + member / 2U);
    p.column_offset = static_cast<std::uint8_t>(2U * (group % 2U) + member % 2U);
    return p;
}

/// @req 4.1 The 64 positions of a block, indexed as in block_position.
///
/// @return the table.
[[nodiscard]] constexpr std::array<BlockPosition, kBlockCoefficients> block_layout() noexcept {
    std::array<BlockPosition, kBlockCoefficients> layout{};
    for (unsigned i = 0U; i < kBlockCoefficients; ++i) {
        layout[i] = block_position(i);
    }
    return layout;
}

/// @req 4.1 The index in the transformed array of coefficient `index` of the block whose DC
/// coefficient is at (row, column) of LL3.
///
/// @param[in] geometry the geometry of a valid image.
/// @param[in] index 0 to 63.
/// @param[in] row the row of the DC coefficient in LL3, below blocks_per_column.
/// @param[in] column the column of the DC coefficient in LL3, below blocks_per_row.
/// @return the index into the padded_width * padded_height array.
[[nodiscard]] constexpr std::size_t
block_coefficient_index(const ImageGeometry &geometry,
                        // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                        unsigned index, std::uint32_t row, std::uint32_t column) noexcept {
    internal::assert_precondition(row < geometry.blocks_per_column);
    internal::assert_precondition(column < geometry.blocks_per_row);
    const BlockPosition p = block_position(index);
    const SubbandRegion r = subband_region(geometry, p.subband);
    const std::size_t y = std::size_t{r.row} + std::size_t{p.scale} * row + p.row_offset;
    const std::size_t x = std::size_t{r.column} + std::size_t{p.scale} * column + p.column_offset;
    return y * geometry.padded_width + x;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_SUBBANDS_HPP
