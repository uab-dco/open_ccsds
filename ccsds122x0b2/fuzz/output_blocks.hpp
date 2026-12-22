// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_blocks defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the structure of a block (tables 4-1 and 4-2),
// the order of the blocks (raster scan of the DC coefficients), and the gathering and scattering
// of segments, against a literal restatement of the tables. Input format: format_blocks.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_BLOCKS_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_BLOCKS_HPP

#include <ccsds122x0b2/core/segment_buffer.hpp>

#include "format_blocks.hpp"
#include "image_support.hpp"
#include "output_dwt2d.hpp"
#include "test_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// The offsets (row, column) of the members of a group of four of table 4-1, relative to the
/// first member's square: children, and the grandchildren groups Hi0 to Hi3.
inline constexpr std::array<std::array<std::array<unsigned, 2>, 4>, 5> kGroupOffsets = {{
    {{{0, 0}, {0, 1}, {1, 0}, {1, 1}}}, // Ci: (2r, 2c), (2r, 2c+1), (2r+1, 2c), (2r+1, 2c+1)
    {{{0, 0}, {0, 1}, {1, 0}, {1, 1}}}, // Hi0: (4r, 4c), (4r, 4c+1), (4r+1, 4c), (4r+1, 4c+1)
    {{{0, 2}, {0, 3}, {1, 2}, {1, 3}}}, // Hi1
    {{{2, 0}, {2, 1}, {3, 0}, {3, 1}}}, // Hi2
    {{{2, 2}, {2, 3}, {3, 2}, {3, 3}}}, // Hi3
}};

/// Table 4-2: the subband of origin by family (0 HL, 1 LH, 2 HH) and kind (0 parent, 1 child,
/// 2 grandchild).
inline constexpr std::array<std::array<const char *, 3>, 3> kOrigin = {
    {{"HL3", "HL2", "HL1"}, {"LH3", "LH2", "LH1"}, {"HH3", "HH2", "HH1"}}};

/// The expected within-subband position of coefficient `index` of the block with its DC
/// coefficient at (r, c), by tables 4-1 and 4-2 typed out here.
struct ExpectedPosition {
    std::string subband;
    unsigned row;
    unsigned column;
};

/// @param[in] index 0 to 63, in the order DC, p0 p1 p2, C0 C1 C2, H00 H01 H02 H03 H10 ... H23.
/// @param[in] r the row of the DC coefficient in LL3.
/// @param[in] c its column.
/// @return the subband, row and column.
inline ExpectedPosition expected_position(unsigned index, unsigned r, unsigned c) {
    if (index == 0) {
        return {"LL3", r, c};
    }
    if (index <= 3) {
        return {kOrigin[index - 1][0], r, c};
    }
    if (index <= 15) {
        const unsigned family = (index - 4) / 4;
        const unsigned member = (index - 4) % 4;
        return {kOrigin[family][1], 2 * r + kGroupOffsets[0][member][0],
                2 * c + kGroupOffsets[0][member][1]};
    }
    const unsigned family = (index - 16) / 16;
    const unsigned group = ((index - 16) % 16) / 4;
    const unsigned member = (index - 16) % 4;
    return {kOrigin[family][2], 4 * r + kGroupOffsets[1 + group][member][0],
            4 * c + kGroupOffsets[1 + group][member][1]};
}

/// Finds where an array position lies, by the places of figure 3-2 typed out in kBands.
///
/// @param[in] x the column.
/// @param[in] y the row.
/// @param[in] w the width of the array.
/// @param[in] h the height of the array.
/// @return the subband, row and column in the subband.
inline ExpectedPosition locate(std::size_t x, std::size_t y, std::size_t w, std::size_t h) {
    for (const ReferenceBand &band : kBands) {
        const std::size_t bw = w >> band.level;
        const std::size_t bh = h >> band.level;
        const std::size_t x0 = band.column_in_widths * bw;
        const std::size_t y0 = band.row_in_heights * bh;
        if (x >= x0 && x < x0 + bw && y >= y0 && y < y0 + bh) {
            return {band.name, static_cast<unsigned>(y - y0), static_cast<unsigned>(x - x0)};
        }
    }
    require(false);
    return {};
}

/// The layout of one block, and the checks that go with it.
///
/// @param[in] width the padded width.
/// @param[in] height the padded height.
/// @param[in] block the number of the block, in raster scan.
/// @return 64 lines "i: SUBBAND row column".
inline std::string layout_text(std::uint32_t width, std::uint32_t height, std::uint32_t block) {
    const ccsds122::ImageParams params = image_params(width, height, 8, false, true);
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(params);
    std::vector<std::int32_t> array(std::size_t{width} * height);
    // cppcheck-suppress useStlAlgorithm
    for (std::size_t i = 0; i < array.size(); ++i) {
        array[i] = static_cast<std::int32_t>(i);
    }
    std::vector<std::int32_t> storage(ccsds122::kBlockCoefficients);
    const ccsds122::ArrayView<std::int32_t> view(storage.data(), storage.size());
    const ccsds122::SegmentBuffer segment(view, 1);
    require(ccsds122::gather_segment(g, {array.data(), array.size()}, block, segment) ==
            ccsds122::Status::Ok);
    const unsigned r = block / g.blocks_per_row;
    const unsigned c = block % g.blocks_per_row;
    std::string text;
    for (unsigned i = 0; i < ccsds122::kBlockCoefficients; ++i) {
        const auto flat = static_cast<std::size_t>(segment.coefficient(0, i));
        const ExpectedPosition found = locate(flat % width, flat / width, width, height);
        const ExpectedPosition expected = expected_position(i, r, c);
        require(found.subband == expected.subband && found.row == expected.row &&
                found.column == expected.column);
        text += std::to_string(i) + ": " + found.subband + " " + std::to_string(found.row) + " " +
                std::to_string(found.column) + "\n";
    }
    return text;
}

/// Gathers an image in segments of S blocks and scatters them back; every position is covered once.
///
/// @param[in] width the padded width.
/// @param[in] height the padded height.
/// @param[in] segment_blocks S.
/// @param[in] seed the seed of the content.
/// @return "blocks B segments K last L".
inline std::string segments_text(std::uint32_t width, std::uint32_t height,
                                 std::uint32_t segment_blocks, std::uint32_t seed) {
    const ccsds122::ImageParams params = image_params(width, height, 8, false, true);
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(params);
    Seeded seeded(seed);
    std::vector<std::int32_t> array(std::size_t{width} * height);
    for (std::int32_t &value : array) {
        // cppcheck-suppress useStlAlgorithm
        value = static_cast<std::int32_t>(seeded.next());
    }
    std::vector<std::int32_t> rebuilt(array.size(), 0);
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(segment_blocks));
    const std::uint64_t count = ccsds122::segment_count(g.block_count, segment_blocks);
    require(count == (g.block_count + segment_blocks - 1) / segment_blocks);
    std::uint64_t first = 0;
    std::uint32_t last = 0;
    for (std::uint64_t index = 0; index < count; ++index) {
        const std::uint32_t blocks =
            ccsds122::blocks_in_segment(g.block_count, segment_blocks, index);
        require(blocks == (index + 1 < count ? segment_blocks : g.block_count - first));
        const ccsds122::ArrayView<std::int32_t> view(storage.data(), storage.size());
        const ccsds122::SegmentBuffer segment(view, blocks);
        require(ccsds122::gather_segment(g, {array.data(), array.size()}, first, segment) ==
                ccsds122::Status::Ok);
        for (std::uint32_t m = 0; m < blocks; ++m) { // each coefficient is the one the tables name
            const unsigned r = static_cast<unsigned>((first + m) / g.blocks_per_row);
            const unsigned c = static_cast<unsigned>((first + m) % g.blocks_per_row);
            for (unsigned i = 0; i < ccsds122::kBlockCoefficients; ++i) {
                const ExpectedPosition p = expected_position(i, r, c);
                std::size_t band = 0;
                while (std::string(kBands[band].name) != p.subband) {
                    ++band;
                }
                const std::size_t bw = width >> kBands[band].level;
                const std::size_t bh = height >> kBands[band].level;
                const std::size_t x = kBands[band].column_in_widths * bw + p.column;
                const std::size_t y = kBands[band].row_in_heights * bh + p.row;
                require(segment.coefficient(m, i) == array[y * width + x]);
            }
        }
        require(ccsds122::scatter_segment(g, segment, first, {rebuilt.data(), rebuilt.size()}) ==
                ccsds122::Status::Ok);
        first += blocks;
        last = blocks;
    }
    require(first == g.block_count);
    require(rebuilt == array); // every position was written, and with its own value
    // A segment past the end is refused.
    const ccsds122::ArrayView<std::int32_t> extra_view(storage.data(), storage.size());
    const ccsds122::SegmentBuffer extra(extra_view, 1);
    require(ccsds122::gather_segment(g, {array.data(), array.size()}, g.block_count, extra) ==
            ccsds122::Status::InvalidParameter);
    require(ccsds122::scatter_segment(g, extra, g.block_count, {rebuilt.data(), rebuilt.size()}) ==
            ccsds122::Status::InvalidParameter);
    require(ccsds122::gather_segment(g, {array.data(), array.size() - 1}, 0, extra) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::scatter_segment(g, extra, 0, {rebuilt.data(), rebuilt.size() - 1}) ==
            ccsds122::Status::InsufficientMemory);
    // First blocks beyond the end, and a segment that starts inside the image but ends outside.
    require(ccsds122::gather_segment(g, {array.data(), array.size()}, g.block_count + 1, extra) ==
            ccsds122::Status::InvalidParameter);
    require(
        ccsds122::scatter_segment(g, extra, g.block_count + 1, {rebuilt.data(), rebuilt.size()}) ==
        ccsds122::Status::InvalidParameter);
    std::vector<std::int32_t> pair_storage(2 * ccsds122::kBlockCoefficients);
    const ccsds122::ArrayView<std::int32_t> pair_view(pair_storage.data(), pair_storage.size());
    const ccsds122::SegmentBuffer pair(pair_view, 2);
    require(ccsds122::gather_segment(g, {array.data(), array.size()}, g.block_count - 1, pair) ==
            ccsds122::Status::InvalidParameter);
    require(
        ccsds122::scatter_segment(g, pair, g.block_count - 1, {rebuilt.data(), rebuilt.size()}) ==
        ccsds122::Status::InvalidParameter);
    return "blocks " + std::to_string(g.block_count) + " segments " + std::to_string(count) +
           " last " + std::to_string(last) + "\n";
}

/// The checks of the case of kind Every: the 64 positions of every block of every size are
/// different and together the blocks cover each position once; every layout and segmentation.
inline void check_everything_blocks() {
    for (std::uint32_t w = 24; w <= 64; w += 8) {
        for (std::uint32_t h = 24; h <= 64; h += 8) {
            const ccsds122::ImageParams params = image_params(w, h, 8, false, true);
            const ccsds122::ImageGeometry g = ccsds122::image_geometry(params);
            std::vector<unsigned> seen(std::size_t{w} * h, 0);
            for (std::uint32_t r = 0; r < g.blocks_per_column; ++r) {
                for (std::uint32_t c = 0; c < g.blocks_per_row; ++c) {
                    for (unsigned i = 0; i < ccsds122::kBlockCoefficients; ++i) {
                        ++seen[ccsds122::block_coefficient_index(g, i, r, c)];
                    }
                }
            }
            for (const unsigned count : seen) {
                require(count == 1);
            }
            for (std::uint64_t block = 0; block < g.block_count; block += 1 + g.block_count / 5) {
                static_cast<void>(layout_text(w, h, static_cast<std::uint32_t>(block)));
            }
            for (const std::uint32_t s :
                 {1U, 2U, 3U, 15U, 16U, 17U, static_cast<std::uint32_t>(g.block_count),
                  static_cast<std::uint32_t>(g.block_count) + 1U}) {
                static_cast<void>(segments_text(w, h, s, w * 1000 + h));
            }
        }
    }
    // Each position of the 64 is a different one of the tables: the layout has no repeats.
    const auto layout = ccsds122::block_layout();
    for (unsigned i = 0; i < ccsds122::kBlockCoefficients; ++i) {
        for (unsigned j = i + 1; j < ccsds122::kBlockCoefficients; ++j) {
            require(layout[i].subband != layout[j].subband ||
                    layout[i].row_offset != layout[j].row_offset ||
                    layout[i].column_offset != layout[j].column_offset);
        }
    }
    // Segment sizes of 4.1.
    require(ccsds122::is_valid_segment_size(16, false) &&
            !ccsds122::is_valid_segment_size(15, false) &&
            ccsds122::is_valid_segment_size(1, true) && !ccsds122::is_valid_segment_size(0, true) &&
            ccsds122::is_valid_segment_size(1U << 20, false) &&
            !ccsds122::is_valid_segment_size((1U << 20) + 1U, true));
}

/// @param[in] input the bytes of a case of fuzz_blocks.
/// @return the output of the case.
inline std::string blocks_output(std::span<const std::uint8_t> input) {
    const inputfmt::blocks::Input in = inputfmt::blocks::parse(input);
    if (in.every) {
        check_everything_blocks();
        return "all blocks consistent\n";
    }
    if (in.kind == inputfmt::blocks::Kind::Layout) {
        return layout_text(in.width, in.height, in.block);
    }
    return segments_text(in.width, in.height, in.segment_blocks, in.seed);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_BLOCKS_HPP
