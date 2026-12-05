// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the compressor and decompressor of ccsds122x0b2 share: the options that describe the image
// and the raw file, and the memory of the library. Tool code: the STL is used freely.
#ifndef CCSDS122X0B2_MAIN_FRAME_OPTIONS_HPP
#define CCSDS122X0B2_MAIN_FRAME_OPTIONS_HPP

#include "tool_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tool122 {

/// The options that describe the image and the raw file.
inline constexpr std::array kImageOptions{OptionSpec{.name = "width", .has_value = true},
                                          OptionSpec{.name = "height", .has_value = true},
                                          OptionSpec{.name = "bit-depth", .has_value = true},
                                          OptionSpec{.name = "signed", .has_value = false},
                                          OptionSpec{.name = "float", .has_value = false},
                                          OptionSpec{.name = "sample-bytes", .has_value = true},
                                          OptionSpec{.name = "byte-order", .has_value = true}};

/// What the options describe.
struct ImageSetup {
    ccsds122::ImageParams image;
    ccsds122::RawFormat raw;
};

/// Reads the options of kImageOptions.
///
/// @param[in] line the command line.
/// @param[out] setup the image and the layout of the raw file.
/// @return whether they are valid; a message was printed when not.
[[nodiscard]] inline bool read_image_setup(const CommandLine &line, ImageSetup &setup) {
    if (!line.value("width").has_value() || !line.value("height").has_value() ||
        !line.value("bit-depth").has_value()) {
        return fail("options --width, --height and --bit-depth are required");
    }
    ccsds122::ImageParams &image = setup.image;
    image.signed_pixels = line.value("signed").has_value();
    image.integer_dwt = !line.value("float").has_value();
    if (!read_number(line, "width", ccsds122::kMinImageWidth, ccsds122::kMaxImageWidth,
                     image.width) ||
        !read_number(line, "height", ccsds122::kMinImageHeight, ccsds122::kMaxImageHeight,
                     image.height) ||
        !read_number(line, "bit-depth", ccsds122::kMinPixelBitDepth,
                     ccsds122::kMaxPixelBitDepthFloatSigned, image.bit_depth)) {
        return false;
    }
    if (ccsds122::validate_image_params(image) != ccsds122::Status::Ok) {
        return fail("the bit depth is above the limit of table 3-1 for this kind of DWT and sign");
    }
    setup.raw.sample_bytes = ccsds122::default_sample_bytes(image.bit_depth);
    if (!read_number(line, "sample-bytes", 1, 4, setup.raw.sample_bytes)) {
        return false;
    }
    if (const std::optional<std::string> order = line.value("byte-order")) {
        if (*order != "little" && *order != "big") {
            return fail("option --byte-order is little or big");
        }
        setup.raw.big_endian = *order == "big";
    }
    if (!ccsds122::is_valid_raw_format(setup.raw, image)) {
        return fail("the sample size must be 1, 2 or 4 bytes and hold the bit depth");
    }
    return true;
}

/// The memory of the library for one image.
struct ToolMemory {
    std::vector<std::int32_t> pixels;
    std::vector<std::int32_t> coefficients;
    std::vector<std::int32_t> scratch;
    std::vector<std::int32_t> segment;
    std::vector<ccsds122::BlockHistory> history;
    std::vector<ccsds122::DecodeBlockState> blocks;
    std::vector<std::uint8_t> unknown;
    std::vector<double> real;
    std::vector<double> real_work;

    /// @param[in] sizes what the image needs.
    explicit ToolMemory(const ccsds122::WorkspaceSizes &sizes)
        : pixels(sizes.pixels), coefficients(sizes.coefficients), scratch(sizes.scratch),
          segment(sizes.segment), history(sizes.blocks), blocks(sizes.blocks),
          unknown(sizes.segment), real(sizes.real), real_work(sizes.real_work) {}

    /// @return the views of the arrays.
    ccsds122::FrameWorkspace workspace() {
        return ccsds122::FrameWorkspace{.pixels = pixels,
                                        .coefficients = coefficients,
                                        .scratch = scratch,
                                        .segment = segment,
                                        .history = history,
                                        .blocks = blocks,
                                        .unknown = unknown,
                                        .real = real,
                                        .real_work = real_work};
    }
};

} // namespace tool122

#endif // CCSDS122X0B2_MAIN_FRAME_OPTIONS_HPP
