// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_dwt2d defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the three-level 2-D integer DWT of the core
// against a reference built from the 1-D reference of reference_dwt.hpp (rows first, then
// columns, at each level on the LL quarter), the placement of the ten subbands, the weights, and
// perfect reconstruction. The output lists, for each of the ten subbands in the order of Part 4,
// the smallest and the largest weighted coefficient and their sum. Input format: format_dwt2d.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_DWT2D_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_DWT2D_HPP

#include <ccsds122x0b2/core/dwt_2d.hpp>
#include <ccsds122x0b2/core/subbands.hpp>

#include "format_dwt2d.hpp"
#include "image_support.hpp"
#include "reference_dwt.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

using Matrix = std::vector<reference122::Vec>;

/// One level of the reference 2-D transform on the top-left w x h corner of a matrix.
///
/// @param[in,out] m the matrix.
/// @param[in] w columns of the corner.
/// @param[in] h rows of the corner.
inline void reference_forward_level(Matrix &m, std::size_t w, std::size_t h) {
    for (std::size_t y = 0; y < h; ++y) { // 3.5 a): rows first
        const reference122::Vec row(m[y].begin(), m[y].begin() + static_cast<std::ptrdiff_t>(w));
        const reference122::Coefficients c = reference122::forward_mirrored(row);
        for (std::size_t i = 0; i < w / 2; ++i) {
            m[y][i] = c.low[i];
            m[y][w / 2 + i] = c.high[i];
        }
    }
    for (std::size_t x = 0; x < w; ++x) { // 3.5 b): then columns
        reference122::Vec column;
        for (std::size_t y = 0; y < h; ++y) {
            column.push_back(m[y][x]);
        }
        const reference122::Coefficients c = reference122::forward_mirrored(column);
        for (std::size_t i = 0; i < h / 2; ++i) {
            m[i][x] = c.low[i];
            m[h / 2 + i][x] = c.high[i];
        }
    }
}

/// One level of the reference inverse (3.6: columns first, then rows).
///
/// @param[in,out] m the matrix.
/// @param[in] w columns of the corner.
/// @param[in] h rows of the corner.
inline void reference_inverse_level(Matrix &m, std::size_t w, std::size_t h) {
    for (std::size_t x = 0; x < w; ++x) {
        reference122::Coefficients c;
        for (std::size_t i = 0; i < h / 2; ++i) {
            c.low.push_back(m[i][x]);
            c.high.push_back(m[h / 2 + i][x]);
        }
        const reference122::Vec column = reference122::inverse_mirrored(c);
        for (std::size_t y = 0; y < h; ++y) {
            m[y][x] = column[y];
        }
    }
    for (std::size_t y = 0; y < h; ++y) {
        reference122::Coefficients c;
        for (std::size_t i = 0; i < w / 2; ++i) {
            c.low.push_back(m[y][i]);
            c.high.push_back(m[y][w / 2 + i]);
        }
        const reference122::Vec row = reference122::inverse_mirrored(c);
        for (std::size_t x = 0; x < w; ++x) {
            m[y][x] = row[x];
        }
    }
}

/// The names and places of the subbands of figure 3-2, typed out: column, row, width and height as
/// fractions of the padded image (the divisor is the power of two 2^level).
struct ReferenceBand {
    const char *name;
    unsigned column_in_widths; ///< first column, in units of W / 2^level
    unsigned row_in_heights;   ///< first row, in units of H / 2^level
    unsigned level;
};

/// The ten subbands in the order of the custom weights of Part 4 (4.2.5.2.10).
inline constexpr std::array<ReferenceBand, 10> kBands = {{{"HH1", 1, 1, 1},
                                                          {"HL1", 1, 0, 1},
                                                          {"LH1", 0, 1, 1},
                                                          {"HH2", 1, 1, 2},
                                                          {"HL2", 1, 0, 2},
                                                          {"LH2", 0, 1, 2},
                                                          {"HH3", 1, 1, 3},
                                                          {"HL3", 1, 0, 3},
                                                          {"LH3", 0, 1, 3},
                                                          {"LL3", 0, 0, 3}}};

/// The value range of a pixel depth.
///
/// @param[in] depth 1 to 25.
/// @param[in] is_signed signed or unsigned.
/// @param[out] smallest the smallest value.
/// @param[out] largest the largest value.
inline void depth_range(unsigned depth, bool is_signed, std::int64_t &smallest,
                        std::int64_t &largest) {
    smallest = is_signed ? -(std::int64_t{1} << (depth - 1)) : 0;
    largest = is_signed ? (std::int64_t{1} << (depth - 1)) - 1 : (std::int64_t{1} << depth) - 1;
}

/// The pixel of a case.
///
/// @param[in] in the case.
/// @param[in] x the column.
/// @param[in] y the row.
/// @return its value, inside the range of the depth.
inline std::int32_t pixel_of(const inputfmt::dwt2d::Input &in, std::uint32_t x, std::uint32_t y) {
    using inputfmt::dwt2d::Pattern;
    std::int64_t smallest = 0;
    std::int64_t largest = 0;
    depth_range(in.depth, in.signed_pixels, smallest, largest);
    std::int64_t value = 0;
    switch (in.pattern) {
    case Pattern::Samples:
        if (!in.samples.empty()) {
            const std::uint32_t raw =
                in.samples[(std::size_t{y} * in.width + x) % in.samples.size()];
            value = smallest + static_cast<std::int64_t>(raw % (largest - smallest + 1));
        }
        break;
    case Pattern::Constant:
        value = in.c;
        break;
    case Pattern::Linear:
        value = std::int64_t{in.a} * x + std::int64_t{in.b} * y + in.c;
        break;
    case Pattern::Checkerboard:
        value = ((x + y) % 2 == 0) ? smallest : largest;
        break;
    case Pattern::Rows:
        value = (y % 2 == 0) ? smallest : largest;
        break;
    case Pattern::Columns:
        value = (x % 2 == 0) ? smallest : largest;
        break;
    }
    return static_cast<std::int32_t>(std::clamp(value, smallest, largest));
}

/// Runs a case through the core and the reference and returns the output.
///
/// @param[in] in a case that is not Every.
/// @param[in] weights the exponents of the weights of the subbands, in the order of Part 4.
/// @return the output text.
inline std::string dwt2d_case(const inputfmt::dwt2d::Input &in,
                              const ccsds122::SubbandWeights &weights) {
    const ccsds122::ImageParams params =
        image_params(in.width, in.height, in.depth, in.signed_pixels, true);
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(params);
    require(g.pad_columns == 0 && g.pad_rows == 0);
    const std::size_t w = in.width;
    const std::size_t h = in.height;
    std::vector<std::int32_t> data(w * h);
    Matrix reference(h, reference122::Vec(w));
    for (std::uint32_t y = 0; y < in.height; ++y) {
        for (std::uint32_t x = 0; x < in.width; ++x) {
            data[y * w + x] = pixel_of(in, x, y);
            reference[y][x] = data[y * w + x];
        }
    }
    const std::vector<std::int32_t> original = data;
    std::vector<std::int32_t> scratch(ccsds122::dwt_scratch_size(g));
    require(ccsds122::dwt2d_forward(g, {data.data(), data.size()},
                                    {scratch.data(), scratch.size()}) == ccsds122::Status::Ok);
    for (unsigned level = 0; level < 3; ++level) {
        reference_forward_level(reference, w >> level, h >> level);
    }
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            require(data[y * w + x] == reference[y][x]);
        }
    }
    // The ten subbands, at the places of figure 3-2, weighted.
    ccsds122::scale_subbands(g, weights, {data.data(), data.size()});
    std::string text;
    std::size_t covered = 0;
    for (std::size_t s = 0; s < kBands.size(); ++s) {
        const ReferenceBand &band = kBands[s];
        const std::size_t bw = w >> band.level;
        const std::size_t bh = h >> band.level;
        const std::size_t x0 = band.column_in_widths * bw;
        const std::size_t y0 = band.row_in_heights * bh;
        const ccsds122::SubbandRegion region =
            ccsds122::subband_region(g, static_cast<ccsds122::Subband>(s));
        require(region.column == x0 && region.row == y0 && region.width == bw &&
                region.height == bh);
        std::int64_t smallest = INT64_MAX;
        std::int64_t largest = INT64_MIN;
        std::int64_t sum = 0;
        for (std::size_t y = y0; y < y0 + bh; ++y) {
            for (std::size_t x = x0; x < x0 + bw; ++x) {
                const std::int64_t expected =
                    reference[y][x] * (std::int64_t{1} << weights.exponent[s]);
                require(data[y * w + x] == expected);
                smallest = std::min(smallest, expected);
                largest = std::max(largest, expected);
                sum += expected;
            }
        }
        covered += bw * bh;
        text += std::string(band.name) + " " + std::to_string(smallest) + " " +
                std::to_string(largest) + " " + std::to_string(sum) + "\n";
    }
    require(covered == w * h); // the subbands tile the image
    ccsds122::unscale_subbands(g, weights, {data.data(), data.size()});
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            require(data[y * w + x] == reference[y][x]);
        }
    }
    // Perfect reconstruction, by the core and by the reference.
    require(ccsds122::dwt2d_inverse(g, {data.data(), data.size()},
                                    {scratch.data(), scratch.size()}) == ccsds122::Status::Ok);
    require(data == original);
    for (unsigned level = 3; level > 0; --level) {
        reference_inverse_level(reference, w >> (level - 1), h >> (level - 1));
    }
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            require(reference[y][x] == original[y * w + x]);
        }
    }
    // Memory that is too small is refused.
    std::vector<std::int32_t> small(w * h - 1);
    require(ccsds122::dwt2d_forward(g, {small.data(), small.size()},
                                    {scratch.data(), scratch.size()}) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::dwt2d_inverse(g, {data.data(), data.size()},
                                    {scratch.data(), scratch.size() - 1}) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::dwt2d_forward(g, {data.data(), data.size()},
                                    {scratch.data(), scratch.size() - 1}) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::dwt2d_inverse(g, {small.data(), small.size()},
                                    {scratch.data(), scratch.size()}) ==
            ccsds122::Status::InsufficientMemory);
    return text;
}

/// The checks of the case of kind Every: every size, the extremes of the largest depths (which must
/// fit in 32 bits, 3.2.1), and custom weights.
inline void check_everything_dwt2d() {
    using inputfmt::dwt2d::Pattern;
    for (std::uint32_t w = 24; w <= 64; w += 8) {
        for (std::uint32_t h = 24; h <= 64; h += 8) {
            for (const bool is_signed : {false, true}) {
                for (const Pattern pattern :
                     {Pattern::Checkerboard, Pattern::Rows, Pattern::Columns}) {
                    inputfmt::dwt2d::Input in;
                    in.pattern = pattern;
                    in.width = w;
                    in.height = h;
                    in.depth = 25;
                    in.signed_pixels = is_signed;
                    static_cast<void>(dwt2d_case(in, ccsds122::standard_weights()));
                }
            }
            inputfmt::dwt2d::Input in;
            in.width = w;
            in.height = h;
            in.depth = 8;
            in.pattern = Pattern::Samples;
            Seeded seeded(w * 100 + h);
            for (unsigned i = 0; i < 40; ++i) {
                in.samples.push_back(static_cast<std::uint32_t>(seeded.next()));
            }
            static_cast<void>(dwt2d_case(in, ccsds122::standard_weights()));
            ccsds122::SubbandWeights custom;
            for (std::size_t s = 0; s < custom.exponent.size(); ++s) {
                custom.exponent[s] = static_cast<std::uint8_t>(seeded.next() % 4U);
            }
            static_cast<void>(dwt2d_case(in, custom));
            static_cast<void>(dwt2d_case(in, ccsds122::unit_weights()));
        }
    }
}

/// @param[in] input the bytes of a case of fuzz_dwt2d.
/// @return the output of the case.
inline std::string dwt2d_output(std::span<const std::uint8_t> input) {
    const inputfmt::dwt2d::Input in = inputfmt::dwt2d::parse(input);
    if (in.every) {
        check_everything_dwt2d();
        return "all sizes reconstruct\n";
    }
    return dwt2d_case(in, ccsds122::standard_weights());
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_DWT2D_HPP
