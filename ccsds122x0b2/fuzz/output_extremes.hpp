// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_extremes defines for an input: the extreme sizes of the standard,
// synthesized from a few seed bytes. Input format: format_extremes.hpp.
//
// Properties of the kinds that code an image: the frame is compressed without loss in the segments
// that 4.1 prescribes (their number, their blocks and their sizes agree with the table), decoded
// again whole, and the result is complete and exact; for the integer DWT it is the original
// image (3.4.2). Kind 7 codes nothing: the sizes of the largest image (width 2^20, the largest
// height) and of the largest segment are computed with no overflow, and the height that a decoder
// infers from the blocks, the width and PadRows is the height of the image.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_EXTREMES_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_EXTREMES_HPP

#include "format_extremes.hpp"
#include "pixel_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

namespace extremes_detail {

/// The geometry of a case.
struct Shape {
    std::uint32_t width = 17;
    std::uint32_t height = 17;
    std::uint32_t blocks = 16; ///< S
    unsigned depth = 8;
    bool float_dwt = false;
    bool fill_to_limit = false; ///< fixed rate at the largest SegByteLimit
};

/// @param[in] in a case of a kind that codes an image.
/// @return its shape.
inline Shape shape_of(const inputfmt::extremes::Input &in) {
    constexpr std::array<unsigned, 3> kInteger = {1U, 13U, 25U};
    Shape s;
    s.depth = kInteger[in.depth];
    switch (in.kind) {
    case 0:
        s.width = ccsds122::kMaxImageWidth;
        break;
    case 1:
        s.width = ccsds122::kMaxImageWidth;
        s.blocks = ccsds122::kMaxSegmentBlocks;
        break;
    case 2:
        s.height = (1U << 20U) + 3U;
        break;
    case 3:
        s.blocks = ccsds122::kMaxSegmentBlocks;
        break;
    case 4:
        s.width = 64;
        s.height = 48;
        break;
    case 5:
        s.width = 40;
        s.height = 40;
        s.float_dwt = true;
        s.depth = in.depth == 2 ? (in.is_signed ? 28U : 27U) : (in.depth == 1 ? 14U : 1U);
        break;
    default: // 6
        s.width = 40;
        s.height = 40;
        s.blocks = 25;
        s.depth = 8;
        s.fill_to_limit = true;
        break;
    }
    return s;
}

} // namespace extremes_detail

/// The sizes of the largest images, with nothing coded.
///
/// @param[in] in a case of kind 7.
/// @return the output text.
inline std::string check_extreme_sizes(const inputfmt::extremes::Input &in) {
    using namespace ccsds122;
    constexpr std::array<std::uint32_t, 3> kHeights = {kMaxImageHeight, kMaxImageHeight - 7U,
                                                       1U << 20U};
    const ImageParams image{.width = (in.pattern & 1U) != 0U ? 17U : kMaxImageWidth,
                            .height = kHeights[in.depth],
                            .bit_depth = 8,
                            .signed_pixels = in.is_signed,
                            .integer_dwt = true};
    const std::uint32_t blocks = (in.word_bytes & 1U) != 0U ? kMaxSegmentBlocks : kMinSegmentBlocks;
    require(validate_image_params(image) == Status::Ok);
    const ImageGeometry g = image_geometry(image);
    const std::uint64_t padded_width = (std::uint64_t{image.width} + 7U) / 8U * 8U;
    const std::uint64_t padded_height = (std::uint64_t{image.height} + 7U) / 8U * 8U;
    require(g.padded_width == padded_width && g.padded_height == padded_height);
    require(g.pad_rows == padded_height - image.height && g.pad_rows < 8U);
    require(g.block_count == padded_width / 8U * (padded_height / 8U));
    if (padded_width * padded_height > kMaxAddressableCoefficients) {
        // A target with narrow addresses refuses what it could not address; the output is the
        // same for every target.
        FrameParams frame;
        frame.image = image;
        frame.segment_blocks = blocks;
        frame.code_word_bytes = 1;
        require(!validate_frame_params(frame).has_value());
    } else {
        const WorkspaceSizes sizes = workspace_sizes(image, blocks);
        require(sizes.pixels == std::uint64_t{image.width} * image.height);
        require(sizes.coefficients == padded_width * padded_height);
        require(sizes.blocks == std::min<std::uint64_t>(blocks, g.block_count));
        require(sizes.segment == sizes.blocks * 64U &&
                sizes.scratch == std::max(padded_width, padded_height));
    }
    const std::uint64_t count = segment_count(g.block_count, blocks);
    require(count == (g.block_count + blocks - 1U) / blocks);
    require(blocks_in_segment(g.block_count, blocks, count - 1U) ==
            g.block_count - (count - 1U) * blocks);
    require(blocks_in_segment(g.block_count, blocks, 0) ==
            std::min<std::uint64_t>(blocks, g.block_count));
    std::uint32_t height = 0;
    require(image_height_from_blocks(image.width, g.block_count, g.pad_rows, height) ==
                Status::Ok &&
            height == image.height);
    return "extreme sizes consistent\n";
}

/// Codes an extreme image and decodes it again.
///
/// @param[in] in a case of a kind other than 7.
/// @return the output text.
inline std::string check_extreme_image(const inputfmt::extremes::Input &in) {
    using namespace ccsds122;
    const extremes_detail::Shape shape = extremes_detail::shape_of(in);
    FrameParams frame;
    frame.image = ImageParams{.width = shape.width,
                              .height = shape.height,
                              .bit_depth = shape.depth,
                              .signed_pixels = in.is_signed,
                              .integer_dwt = !shape.float_dwt};
    frame.segment_blocks = shape.blocks;
    frame.code_word_bytes = static_cast<std::uint8_t>(in.word_bytes);
    require(validate_frame_params(frame).has_value());
    const ImageGeometry g = image_geometry(frame.image);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    const std::uint64_t count = segment_count(g.block_count, frame.segment_blocks);
    const std::vector<std::int32_t> pixels = make_pixels(frame.image, in.pattern, in.seed);
    const SegmentPolicy policy =
        shape.fill_to_limit ? fixed_rate_policy(in.word_bytes, largest_byte_limit(in.word_bytes))
                            : lossless_policy(in.word_bytes);
    const UniformPolicy uniform{.policy = policy, .parts_in_first_segment_only = false};
    // Worst case of the lossless coding: a 32-bit word for each coefficient and a header per
    // segment.
    const std::size_t room =
        shape.fill_to_limit
            ? std::size_t{largest_byte_limit(in.word_bytes)} + 4096U
            : sizes.coefficients * 4U + static_cast<std::size_t>(count) * kMaxHeaderBytes + 4096U;
    std::vector<std::uint8_t> out(room);
    std::vector<SegmentInfo> table(count);
    FrameSummary summary;
    {
        Memory encoder(sizes);
        const auto done = compress_frame(frame, pixels, uniform, encoder.workspace(), out, table);
        require(done.has_value() && done->segments == count);
        summary = *done;
    }
    // The table: contiguous, whole code words, the blocks of 4.1, nothing cut.
    std::size_t offset = 0;
    std::uint64_t blocks_seen = 0;
    for (std::uint64_t s = 0; s < count; ++s) {
        require(table[s].offset == offset && table[s].bytes > 0 &&
                table[s].bytes % in.word_bytes == 0 && !table[s].truncated);
        require(table[s].blocks == blocks_in_segment(g.block_count, frame.segment_blocks, s));
        offset += table[s].bytes;
        blocks_seen += table[s].blocks;
    }
    require(offset == summary.bytes && blocks_seen == g.block_count);
    require(!shape.fill_to_limit || table[0].bytes == largest_byte_limit(in.word_bytes));
    // The whole frame again.
    Memory decoder(sizes);
    std::vector<std::int32_t> image(sizes.pixels);
    const auto decoded = decompress_frame(frame, uniform(0, count),
                                          std::span<const std::uint8_t>(out).first(summary.bytes),
                                          Reconstruction::Informative, decoder.workspace(), image);
    require(decoded.has_value() && decoded->complete && decoded->exact);
    require(decoded->segments == count && decoded->blocks == g.block_count &&
            decoded->bytes == summary.bytes);
    if (frame.image.integer_dwt) {
        require(image == pixels);
    }
    return "extreme image consistent\n";
}

/// @param[in] kind a kind of fuzz_extremes.
/// @return whether it takes minutes and hundreds of megabytes (kinds 0, 1, 2 and 6).
inline bool is_heavy_extreme(unsigned kind) { return kind <= 2U || kind == 6U; }

/// @param[in] input the bytes of a case of fuzz_extremes.
/// @return the output of the case. The heavy kinds run only when the environment variable
/// CCSDS122_EXTREME is set (the ctest label `extreme` sets it); without it they run as kind 3, so
/// that the replay, the coverage run and a fuzzer (the empty input is kind 0) stay quick.
inline std::string extremes_output(std::span<const std::uint8_t> input) {
    inputfmt::extremes::Input in = inputfmt::extremes::parse(input);
    // NOLINTNEXTLINE(concurrency-mt-unsafe): test code, read once at the start of a case
    if (is_heavy_extreme(in.kind) && std::getenv("CCSDS122_EXTREME") == nullptr) {
        in.kind = 3;
    }
    return in.kind == 7 ? check_extreme_sizes(in) : check_extreme_image(in);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_EXTREMES_HPP
