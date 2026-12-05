// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_params defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the image parameters and their limits (3.2),
// the padded geometry and the block count (3.2.5, 4.1), the padding and its removal (3.2.5,
// 3.2.6), the height a decoder infers (3.2.3), the subband weights (3.9) and the floor of the
// equations. Input format: format_params.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_PARAMS_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_PARAMS_HPP

#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/integer_math.hpp>
#include <ccsds122x0b2/core/padding.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include "format_params.hpp"
#include "image_support.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// Table 3-1 as printed.
///
/// @param[in] integer_dwt integer or float DWT.
/// @param[in] signed_pixels signed or unsigned pixels.
/// @return the largest bit depth.
inline std::uint32_t literal_max_depth(bool integer_dwt, bool signed_pixels) {
    if (integer_dwt) {
        return 25;
    }
    return signed_pixels ? 28 : 27;
}

/// The limits of 3.2.1 and 3.2.4 as printed.
///
/// @param[in] in an image.
/// @return whether it is valid.
inline bool literal_valid(const ccsds122::ImageParams &in) {
    return in.width >= 17 && in.width <= (1U << 20) && in.height >= 17 &&
           in.height <= 0xFFFFFFF8U && in.bit_depth >= 1 &&
           in.bit_depth <= literal_max_depth(in.integer_dwt, in.signed_pixels);
}

/// @param[in] value any dimension.
/// @return the smallest multiple of 8 not below it, in 64 bits.
inline std::uint64_t literal_pad(std::uint64_t value) { return (value + 7) / 8 * 8; }

/// The pixel of the input image of a padding case.
///
/// @param[in] in the case.
/// @param[in] x the column.
/// @param[in] y the row.
/// @return the value.
inline std::int32_t input_pixel(const inputfmt::params::Input &in, std::uint32_t x,
                                std::uint32_t y) {
    if (in.pixels.empty()) {
        return static_cast<std::int32_t>(in.seed % 100000U) + static_cast<std::int32_t>(x) +
               100 * static_cast<std::int32_t>(y);
    }
    return in.pixels[(std::size_t{y} * in.width + x) % in.pixels.size()];
}

/// Checks the geometry of one image against the literal rules.
///
/// @param[in] image a valid image.
inline void check_geometry(const ccsds122::ImageParams &image) {
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(image);
    require(g.padded_width == literal_pad(image.width) &&
            g.padded_height == literal_pad(image.height));
    require(g.padded_width % 8 == 0 && g.padded_height % 8 == 0);
    require(g.pad_columns == g.padded_width - image.width && g.pad_columns < 8);
    require(g.pad_rows == g.padded_height - image.height && g.pad_rows < 8);
    require(g.blocks_per_row == g.padded_width / 8 && g.blocks_per_column == g.padded_height / 8);
    require(g.block_count == std::uint64_t{g.blocks_per_row} * g.blocks_per_column);
    require(ccsds122::padded_pixel_count(g) == std::uint64_t{g.padded_width} * g.padded_height);
    require(ccsds122::dwt_scratch_size(g) == std::max(g.padded_width, g.padded_height));
    // A decoder infers the height from the blocks and PadRows.
    std::uint32_t height = 0;
    require(ccsds122::image_height_from_blocks(image.width, g.block_count, g.pad_rows, height) ==
            ccsds122::Status::Ok);
    require(height == image.height);
}

/// The padded image of a padding case, by the rule of 3.2.5, and its removal.
///
/// @param[in] in the case.
/// @return the text of the output.
inline std::string padding_output(const inputfmt::params::Input &in) {
    const ccsds122::ImageParams image = image_params(in.width, in.height, 8, true, true);
    const ccsds122::ImageGeometry g = ccsds122::image_geometry(image);
    std::vector<std::int32_t> source(std::size_t{in.width} * in.height);
    for (std::uint32_t y = 0; y < in.height; ++y) {
        for (std::uint32_t x = 0; x < in.width; ++x) {
            source[std::size_t{y} * in.width + x] = input_pixel(in, x, y);
        }
    }
    std::vector<std::int32_t> padded(ccsds122::padded_pixel_count(g));
    require(ccsds122::pad_image(image, {source.data(), source.size()},
                                {padded.data(), padded.size()}) == ccsds122::Status::Ok);
    std::string text = std::to_string(in.width) + "x" + std::to_string(in.height) + " -> " +
                       std::to_string(g.padded_width) + "x" + std::to_string(g.padded_height) +
                       "\n";
    for (std::uint32_t y = 0; y < g.padded_height; ++y) {
        for (std::uint32_t x = 0; x < g.padded_width; ++x) {
            // 3.2.5: appended columns copy the right-most column, appended rows the last row.
            const std::int32_t expected =
                input_pixel(in, std::min(x, in.width - 1), std::min(y, in.height - 1));
            require(padded[std::size_t{y} * g.padded_width + x] == expected);
            text += (x == 0 ? "" : " ") + std::to_string(expected);
        }
        text += "\n";
    }
    std::vector<std::int32_t> back(source.size());
    require(ccsds122::unpad_image(image, {padded.data(), padded.size()},
                                  {back.data(), back.size()}) == ccsds122::Status::Ok);
    require(back == source);
    // Memory that is too small is refused, whatever the content.
    std::vector<std::int32_t> small(padded.size() - 1);
    require(
        ccsds122::pad_image(image, {source.data(), source.size()}, {small.data(), small.size()}) ==
        ccsds122::Status::InsufficientMemory);
    require(ccsds122::unpad_image(image, {padded.data(), padded.size() - 1},
                                  {back.data(), back.size()}) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::pad_image(image, {source.data(), source.size() - 1},
                                {padded.data(), padded.size()}) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::unpad_image(image, {padded.data(), padded.size()},
                                  {back.data(), back.size() - 1}) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::unpad_image_transposed(image, {padded.data(), padded.size() - 1},
                                             {back.data(), back.size()}) ==
            ccsds122::Status::InsufficientMemory);
    require(ccsds122::unpad_image_transposed(image, {padded.data(), padded.size()},
                                             {back.data(), back.size() - 1}) ==
            ccsds122::Status::InsufficientMemory);
    return text;
}

/// The checks that run over small ranges for the input of kind Every.
inline void check_everything_params() {
    for (std::uint32_t depth = 0; depth < 32; ++depth) {
        for (const bool is_signed : {false, true}) {
            for (const bool integer : {false, true}) {
                const ccsds122::ImageParams image = image_params(17, 17, depth, is_signed, integer);
                require((ccsds122::validate_image_params(image) == ccsds122::Status::Ok) ==
                        literal_valid(image));
            }
        }
    }
    for (std::uint32_t width = 0; width < 70; ++width) {
        for (const std::uint32_t height : {0U, 16U, 17U, 18U, 40U}) {
            const ccsds122::ImageParams image = image_params(width, height, 8, false, true);
            require((ccsds122::validate_image_params(image) == ccsds122::Status::Ok) ==
                    literal_valid(image));
        }
    }
    for (std::uint32_t width = 17; width <= 64; ++width) {
        for (std::uint32_t height = 17; height <= 64; ++height) {
            check_geometry(image_params(width, height, 8, false, true));
        }
    }
    for (const std::uint32_t edge :
         {1U << 20, (1U << 20) - 1U, 0xFFFFFFF8U, 0xFFFFFFF7U, 0xFFFFFFF1U}) {
        check_geometry(image_params(std::min(edge, 1U << 20), std::max(edge, 17U), 25, true, true));
    }
    for (std::uint32_t size = 0; size < 200; ++size) {
        require(ccsds122::pad_to_multiple_of_eight(size) == literal_pad(size));
    }
    // The floor of the equations, against the floor of the real numbers.
    for (std::int64_t value = -1100; value <= 1100; ++value) {
        for (unsigned shift = 0; shift <= 11; ++shift) {
            const long double exact = std::floor(static_cast<long double>(value) /
                                                 static_cast<long double>(1ULL << shift));
            require(ccsds122::floor_div_pow2(value, shift) == static_cast<std::int64_t>(exact));
        }
    }
    // Table 3-4: HH1 2^0; HL1, LH1 2^1; HH2 2^1; HL2, LH2 2^2; HH3 2^2; HL3, LH3 2^3; LL3 2^3.
    using ccsds122::Subband;
    const ccsds122::SubbandWeights standard = ccsds122::standard_weights();
    constexpr std::array<std::pair<Subband, unsigned>, 10> kTable34 = {{{Subband::HH1, 0},
                                                                        {Subband::HL1, 1},
                                                                        {Subband::LH1, 1},
                                                                        {Subband::HH2, 1},
                                                                        {Subband::HL2, 2},
                                                                        {Subband::LH2, 2},
                                                                        {Subband::HH3, 2},
                                                                        {Subband::HL3, 3},
                                                                        {Subband::LH3, 3},
                                                                        {Subband::LL3, 3}}};
    for (const auto &[band, exponent] : kTable34) {
        require(ccsds122::bit_shift(standard, band) == exponent);
        require(ccsds122::bit_shift(ccsds122::unit_weights(), band) == 0);
    }
    // The order of the subbands in Part 4: HH1 HL1 LH1 HH2 HL2 LH2 HH3 HL3 LH3 LL3.
    for (std::size_t i = 0; i < kTable34.size(); ++i) {
        require(ccsds122::subband_index(kTable34[i].first) == i);
    }
    for (unsigned exponent = 0; exponent <= 3; ++exponent) {
        for (std::int32_t value = -300; value <= 300; ++value) {
            const std::int32_t weighted = ccsds122::apply_weight(value, exponent);
            require(weighted == value * (1 << exponent));
            require(ccsds122::remove_weight(weighted, exponent) == value);
        }
    }
}

/// @param[in] input the bytes of a case of fuzz_params.
/// @return the output of the case.
inline std::string params_output(std::span<const std::uint8_t> input) {
    namespace format = inputfmt::params;
    const format::Input in = format::parse(input);
    switch (in.kind) {
    case format::Kind::Geometry: {
        const ccsds122::ImageParams image =
            image_params(in.width, in.height, in.bit_depth, in.signed_pixels, in.integer_dwt);
        const bool valid = literal_valid(image);
        require((ccsds122::validate_image_params(image) == ccsds122::Status::Ok) == valid);
        if (!valid) {
            return "invalid\n";
        }
        check_geometry(image);
        const ccsds122::ImageGeometry g = ccsds122::image_geometry(image);
        return "ok " + std::to_string(g.padded_width) + "x" + std::to_string(g.padded_height) +
               " pad " + std::to_string(g.pad_columns) + " " + std::to_string(g.pad_rows) +
               " blocks " + std::to_string(g.blocks_per_row) + "x" +
               std::to_string(g.blocks_per_column) + " " + std::to_string(g.block_count) + "\n";
    }
    case format::Kind::Padding:
        return padding_output(in);
    case format::Kind::Height: {
        std::uint32_t height = 12345;
        const ccsds122::Status status =
            ccsds122::image_height_from_blocks(in.width, in.blocks, in.pad_rows, height);
        const bool width_ok = in.width >= 17 && in.width <= (1U << 20);
        const std::uint64_t per_row = width_ok ? literal_pad(in.width) / 8 : 1;
        bool expected_ok = width_ok && in.pad_rows < 8 && in.blocks % per_row == 0;
        std::uint64_t rows = 0;
        if (expected_ok) {
            const std::uint64_t block_rows = in.blocks / per_row;
            expected_ok = block_rows <= 0xFFFFFFF8ULL / 8;
            rows = expected_ok ? block_rows * 8 : 0;
            expected_ok = expected_ok && rows >= in.pad_rows && rows - in.pad_rows >= 17;
        }
        require((status == ccsds122::Status::Ok) == expected_ok);
        if (!expected_ok) {
            require(height == 12345); // unchanged
            return "invalid\n";
        }
        require(height == rows - in.pad_rows);
        check_geometry(image_params(in.width, height, 8, false, true));
        return "height=" + std::to_string(height) + "\n";
    }
    case format::Kind::Every:
        break;
    }
    check_everything_params();
    return "all parameters consistent\n";
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_PARAMS_HPP
