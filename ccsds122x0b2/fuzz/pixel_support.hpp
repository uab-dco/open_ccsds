// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Test images and workspaces of the harnesses of the library layer. Test code, not library code.
#ifndef CCSDS122X0B2_FUZZ_PIXEL_SUPPORT_HPP
#define CCSDS122X0B2_FUZZ_PIXEL_SUPPORT_HPP

#include <ccsds122x0b2/ccsds122.hpp>

#include "test_support.hpp"

#include <common/analyzer.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace testing122 {

/// @param[in] image the image.
/// @param[in] pattern 0 pseudo-random, 1 a ramp, 2 the extremes in a checkerboard, 3 constant.
/// @param[in] seed a seed.
/// @return width * height pixels of the depth and sign of the image.
// GCC 14 -fanalyzer: the size of a std::vector reads as uninitialized (a false positive).
COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-use-of-uninitialized-value")
inline std::vector<std::int32_t> make_pixels(const ccsds122::ImageParams &image, unsigned pattern,
                                             std::uint64_t seed) {
    const std::uint64_t range = std::uint64_t{1} << image.bit_depth;
    const std::int64_t offset = image.signed_pixels ? static_cast<std::int64_t>(range / 2) : 0;
    Seeded seeded(seed);
    const std::uint64_t constant = seeded.next() % range;
    std::vector<std::int32_t> pixels(std::size_t{image.width} * image.height);
    for (std::size_t y = 0; y < image.height; ++y) {
        for (std::size_t x = 0; x < image.width; ++x) {
            std::uint64_t v = 0;
            switch (pattern) {
            case 0:
                v = seeded.next() % range;
                break;
            case 1:
                v = (x * 7U + y * 13U + (seed & 255U)) % range;
                break;
            case 2:
                v = ((x + y) % 2 == 0) ? 0 : range - 1;
                break;
            default:
                v = constant;
                break;
            }
            pixels[y * image.width + x] =
                static_cast<std::int32_t>(static_cast<std::int64_t>(v) - offset);
        }
    }
    return pixels;
}
COMMON_ANALYZER_IGNORE_END

/// The memory that the library asks the caller for, owned by a test.
struct Memory {
    std::vector<std::int32_t> pixels;
    std::vector<std::int32_t> coefficients;
    std::vector<std::int32_t> scratch;
    std::vector<std::int32_t> segment;
    std::vector<ccsds122::BlockHistory> history;
    std::vector<ccsds122::DecodeBlockState> blocks;
    std::vector<std::uint8_t> unknown;
    std::vector<double> real;
    std::vector<double> real_work;

    /// @param[in] sizes what a frame needs.
    explicit Memory(const ccsds122::WorkspaceSizes &sizes)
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

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_PIXEL_SUPPORT_HPP
