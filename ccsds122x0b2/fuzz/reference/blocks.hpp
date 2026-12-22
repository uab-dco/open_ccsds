// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the blocks of the wavelet domain (4.1, tables 4-1 and 4-2,
// figure 4-1). A block is one DC coefficient of LL3 and its 63 AC coefficients in three families.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_BLOCKS_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_BLOCKS_HPP

#include "bits.hpp"
#include "dwt.hpp"
#include "tables.hpp"

#include <array>
#include <vector>

namespace testing122::reference {

/// One block, with the coefficient values after any rounding or weighting (4.1). Family i = 0, 1, 2
/// is the HL, LH, HH family of table 4-2.
struct Block {
    Int dc = 0;                                ///< the DC coefficient c_m
    std::array<Int, 3> parent{};               ///< p_i
    std::array<std::array<Int, 4>, 3> child{}; ///< C_i, in the order of table 4-1
    /// H_ij, i = family, j = group 0 to 3, then the four members in the order of table 4-1; G_i is
    /// the concatenation of H_i0 to H_i3.
    std::array<std::array<std::array<Int, 4>, 4>, 3> grand{};
};

/// Table 4-1: the offsets of the members of a group of grandchildren H_ij from (4r, 4c), as
/// (row offset, column offset), for j = 0 to 3 and the four members in order.
inline constexpr std::array<std::array<std::array<int, 2>, 4>, 4> kGrandOffset = {{
    {{{0, 0}, {0, 1}, {1, 0}, {1, 1}}}, // H_i0: (4r,4c) (4r,4c+1) (4r+1,4c) (4r+1,4c+1)
    {{{0, 2}, {0, 3}, {1, 2}, {1, 3}}}, // H_i1: (4r,4c+2) (4r,4c+3) (4r+1,4c+2) (4r+1,4c+3)
    {{{2, 0}, {2, 1}, {3, 0}, {3, 1}}}, // H_i2: (4r+2,4c) (4r+2,4c+1) (4r+3,4c) (4r+3,4c+1)
    {{{2, 2}, {2, 3}, {3, 2}, {3, 3}}}, // H_i3: (4r+2,4c+2) (4r+2,4c+3) (4r+3,4c+2) (4r+3,4c+3)
}};

/// Table 4-1: the offsets of the children C_i from (2r, 2c).
inline constexpr std::array<std::array<int, 2>, 4> kChildOffset = {
    {{0, 0}, {0, 1}, {1, 0}, {1, 1}}};

/// Position of the origin of a subband in an image of rows x cols after three levels (figure
/// 3-2): row and column of its upper left coefficient.
///
/// @param[in] sb the subband.
/// @param[in] rows rows of the image.
/// @param[in] cols columns of the image.
/// @return (row, column) of its upper left coefficient.
inline std::array<Size, 2> subband_origin(Subband sb, Size rows, Size cols) {
    switch (sb) {
    case kLL3:
        return {0, 0};
    case kHL3:
        return {0, cols >> 3};
    case kLH3:
        return {rows >> 3, 0};
    case kHH3:
        return {rows >> 3, cols >> 3};
    case kHL2:
        return {0, cols >> 2};
    case kLH2:
        return {rows >> 2, 0};
    case kHH2:
        return {rows >> 2, cols >> 2};
    case kHL1:
        return {0, cols >> 1};
    case kLH1:
        return {rows >> 1, 0};
    case kHH1:
        return {rows >> 1, cols >> 1};
    }
    fail("subband_origin: unknown subband");
}

/// 4.1: the block whose DC coefficient is at (r, c) of LL3.
///
/// @param[in] g the transformed and weighted image, after three levels.
/// @param[in] r row of the DC coefficient in LL3.
/// @param[in] c column of the DC coefficient in LL3.
/// @return the block.
inline Block extract_block(const Grid<Int> &g, Size r, Size c) {
    Block b;
    b.dc = g.at(r, c);
    for (Size i = 0; i < 3; ++i) {
        const auto po = subband_origin(static_cast<Subband>(kParentSubband[i]), g.rows, g.cols);
        const auto co = subband_origin(static_cast<Subband>(kChildSubband[i]), g.rows, g.cols);
        const auto go = subband_origin(static_cast<Subband>(kGrandSubband[i]), g.rows, g.cols);
        b.parent[i] = g.at(po[0] + r, po[1] + c);
        for (Size m = 0; m < 4; ++m) {
            b.child[i][m] = g.at(co[0] + 2 * r + static_cast<Size>(kChildOffset[m][0]),
                                 co[1] + 2 * c + static_cast<Size>(kChildOffset[m][1]));
            for (Size j = 0; j < 4; ++j) {
                b.grand[i][j][m] = g.at(go[0] + 4 * r + static_cast<Size>(kGrandOffset[j][m][0]),
                                        go[1] + 4 * c + static_cast<Size>(kGrandOffset[j][m][1]));
            }
        }
    }
    return b;
}

/// 4.1: all the blocks of a transformed image, in raster order of their DC coefficients (row by
/// row, each row from left to right).
///
/// @param[in] g the transformed and weighted image, after three levels.
/// @return the blocks.
inline std::vector<Block> extract_blocks(const Grid<Int> &g) {
    std::vector<Block> blocks;
    for (Size r = 0; r < (g.rows >> 3); ++r) {
        for (Size c = 0; c < (g.cols >> 3); ++c) {
            blocks.push_back(extract_block(g, r, c));
        }
    }
    return blocks;
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_BLOCKS_HPP
