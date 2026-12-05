// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_roundtrip defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): a small image coded with the integer DWT and
// no loss (no stops, a byte limit that is never reached) in segments, decoded again segment after
// segment (each starts where the one before says that it ends), and reconstructed. Input format:
// format_roundtrip.hpp.
//
// Properties: every segment decodes completely, takes exactly the bytes that the encoder wrote
// and has the parameters that were written (also when the header parts that repeat are omitted
// and the decoder is told them); the stream is used up by the last segment; the height that a
// decoder infers from the blocks, the width and PadRows is the height of the image; and the image
// that the inverse path gives is exactly the original (3.4.2: the integer DWT is invertible).
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_ROUNDTRIP_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_ROUNDTRIP_HPP

#include <ccsds122x0b2/core/frame_transform.hpp>

#include "decode_support.hpp"
#include "format_roundtrip.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// @param[in] in a case.
/// @return its pixels, inside the range of the depth and sign.
inline std::vector<std::int32_t> roundtrip_pixels(const inputfmt::roundtrip::Input &in) {
    const std::int64_t range = std::int64_t{1} << in.depth;
    const std::int64_t offset = in.is_signed ? range / 2 : 0;
    Seeded seeded(in.seed);
    std::vector<std::int32_t> pixels(std::size_t{in.width} * in.height);
    const std::int64_t constant =
        static_cast<std::int64_t>(seeded.next() % static_cast<std::uint64_t>(range));
    for (std::size_t y = 0; y < in.height; ++y) {
        for (std::size_t x = 0; x < in.width; ++x) {
            std::int64_t v = 0;
            switch (in.pattern) {
            case 0:
                v = static_cast<std::int64_t>(seeded.next() % static_cast<std::uint64_t>(range));
                break;
            case 1:
                v = static_cast<std::int64_t>((x * 7U + y * 13U + (in.seed & 255U)) %
                                              static_cast<std::uint64_t>(range));
                break;
            case 2:
                v = ((x + y) % 2 == 0) ? 0 : range - 1;
                break;
            default:
                v = constant;
                break;
            }
            pixels[y * in.width + x] = static_cast<std::int32_t>(v - offset);
        }
    }
    return pixels;
}

/// @param[in] in a case.
/// @return the output text, "exact".
inline std::string check_roundtrip(const inputfmt::roundtrip::Input &in) {
    constexpr std::uint64_t kAll = std::numeric_limits<std::uint64_t>::max();
    using namespace ccsds122;
    ImageParams params{.width = in.width,
                       .height = in.height,
                       .bit_depth = in.depth,
                       .signed_pixels = in.is_signed,
                       .integer_dwt = true};
    require(validate_image_params(params) == Status::Ok);
    const ImageGeometry geometry = image_geometry(params);
    SubbandWeights weights = standard_weights();
    if (in.custom_weights) {
        for (std::size_t i = 0; i < 10; ++i) {
            weights.exponent[i] = static_cast<std::uint8_t>(in.custom[i]);
        }
    }
    const std::vector<std::int32_t> pixels = roundtrip_pixels(in);
    std::vector<std::int32_t> coefficients(padded_pixel_count(geometry));
    std::vector<std::int32_t> scratch(dwt_scratch_size(geometry));
    require(analyze_frame(params, weights, {pixels.data(), pixels.size()},
                          {coefficients.data(), coefficients.size()},
                          {scratch.data(), scratch.size()}) == Status::Ok);
    // Misuse is refused as a value.
    {
        const ArrayView<const std::int32_t> in_pixels(pixels.data(), pixels.size());
        const ArrayView<std::int32_t> out_coefficients(coefficients.data(), coefficients.size());
        const ArrayView<std::int32_t> line(scratch.data(), scratch.size());
        ImageParams bad = params;
        bad.width = 16;
        require(analyze_frame(bad, weights, in_pixels, out_coefficients, line) ==
                Status::InvalidParameter);
        bad = params;
        bad.integer_dwt = false;
        require(analyze_frame(bad, weights, in_pixels, out_coefficients, line) ==
                Status::InvalidParameter);
        require(analyze_frame(params, weights, {pixels.data(), pixels.size() - 1U},
                              out_coefficients, line) == Status::InsufficientMemory);
        require(analyze_frame(params, weights, in_pixels,
                              {coefficients.data(), coefficients.size() - 1U},
                              line) == Status::InsufficientMemory);
        std::vector<std::int32_t> wrong = pixels;
        wrong[wrong.size() / 2] = static_cast<std::int32_t>(std::int64_t{1} << in.depth);
        require(analyze_frame(params, weights, {wrong.data(), wrong.size()}, out_coefficients,
                              line) == Status::InvalidParameter);
        std::vector<std::int32_t> below(pixels.size(), -(std::int32_t{1} << in.depth));
        require(analyze_frame(params, weights, {below.data(), below.size()}, out_coefficients,
                              line) == Status::InvalidParameter);
        std::vector<std::int32_t> image_out(pixels.size());
        ImageParams thin = params;
        thin.width = 16;
        require(synthesize_frame(thin, weights, out_coefficients,
                                 {image_out.data(), image_out.size()},
                                 line) == Status::InvalidParameter);
        require(synthesize_frame(bad, weights, out_coefficients,
                                 {image_out.data(), image_out.size()},
                                 line) == Status::InvalidParameter);
        std::vector<std::int32_t> spare = coefficients; // a refused call may have unscaled them
        require(synthesize_frame(params, weights, {spare.data(), spare.size()},
                                 {image_out.data(), image_out.size()},
                                 {scratch.data(), scratch.size() - 1U}) ==
                Status::InsufficientMemory);
        require(synthesize_frame(params, weights, {coefficients.data(), coefficients.size() - 1U},
                                 {image_out.data(), image_out.size()},
                                 line) == Status::InsufficientMemory);
    }
    // Segments of S blocks; the last has the rest.
    const std::uint64_t segments = segment_count(geometry.block_count, in.blocks);
    const unsigned word = in.word_bytes;
    HeaderPart4 part4;
    part4.integer_dwt = true;
    part4.signed_pixels = in.is_signed;
    part4.pixel_bit_depth = in.depth;
    part4.image_width = in.width;
    part4.code_word_bytes = static_cast<std::uint8_t>(word);
    part4.custom_weights = in.custom_weights;
    if (in.custom_weights) {
        part4.weights = weights;
    }
    std::vector<std::vector<std::uint8_t>> coded;
    std::vector<std::int32_t> blocks_storage(segment_buffer_size(in.blocks));
    for (std::uint64_t s = 0; s < segments; ++s) {
        const std::uint32_t blocks = blocks_in_segment(geometry.block_count, in.blocks, s);
        const bool last = s + 1 == segments;
        const SegmentBuffer segment({blocks_storage.data(), blocks_storage.size()}, blocks);
        require(gather_segment(geometry, {coefficients.data(), coefficients.size()}, s * in.blocks,
                               segment) == Status::Ok);
        SegmentParams p;
        p.part1.start_image = s == 0;
        p.part1.end_image = last;
        p.part1.segment_count = static_cast<std::uint8_t>(s % 256);
        p.part1.pad_rows = last ? static_cast<std::uint8_t>(geometry.pad_rows) : std::uint8_t{0};
        const bool repeat = !in.omit_repeated_parts || s == 0;
        p.write_part2 = repeat;
        p.write_part3 = repeat || blocks != in.blocks;
        p.write_part4 = repeat;
        p.part2.seg_byte_limit = kMaxSegByteLimit / word * word;
        p.part3.opt_dc_select = in.opt_dc;
        p.part3.opt_ac_select = in.opt_ac;
        p.part4 = part4;
        std::vector<BlockHistory> history(blocks);
        SimpleBitSink sink;
        SegmentResult result;
        require(encode_segment(p, segment, {history.data(), history.size()}, sink, result) ==
                Status::Ok);
        require(!result.truncated && result.total_bytes % word == 0);
        coded.push_back(sink.bytes());
    }
    std::vector<std::uint8_t> stream;
    for (const auto &bytes : coded) {
        stream.insert(stream.end(), bytes.begin(), bytes.end());
    }
    // Decode them one after the other, each starting where the one before ends.
    KnownParts known; // what a decoder is told: what the first header says, for the later ones
    known.part2.seg_byte_limit = kMaxSegByteLimit / word * word;
    known.part3.segment_blocks = in.blocks;
    known.part4.code_word_bytes = static_cast<std::uint8_t>(word);
    std::vector<std::int32_t> rebuilt(coefficients.size(), -1);
    std::size_t position = 0;
    for (std::uint64_t s = 0; s < segments; ++s) {
        const Decoded d =
            decode(std::span<const std::uint8_t>(stream).subspan(position), kAll, known, 64);
        require(d.status == Status::Ok && !d.too_large);
        require(d.info.end == SegmentEnd::Complete && d.info.consumed_bytes == coded[s].size());
        check_structure(d);
        for (const std::uint8_t bits : d.unknown) {
            require(bits == 0);
        }
        const std::uint32_t blocks = blocks_in_segment(geometry.block_count, in.blocks, s);
        require(d.info.setup.part3.segment_blocks == blocks);
        require(d.info.setup.part4.image_width == in.width &&
                d.info.setup.part4.pixel_bit_depth == in.depth &&
                d.info.setup.part4.signed_pixels == in.is_signed);
        require(d.info.setup.header.part1.start_image == (s == 0) &&
                d.info.setup.header.part1.end_image == (s + 1 == segments));
        std::vector<std::int32_t> decoded = d.coefficients;
        require(scatter_segment(geometry, SegmentBuffer({decoded.data(), decoded.size()}, blocks),
                                s * in.blocks, {rebuilt.data(), rebuilt.size()}) == Status::Ok);
        if (s == 0) {
            known.part2 = d.info.setup.part2;
            known.part3 = d.info.setup.part3;
            known.part4 = d.info.setup.part4;
            known.selection_known = d.info.setup.selection_known; // and holds them to it
        }
        position += d.info.consumed_bytes;
    }
    require(position == stream.size() && rebuilt == coefficients);
    std::uint32_t height = 0;
    require(image_height_from_blocks(in.width, geometry.block_count, geometry.pad_rows, height) ==
                Status::Ok &&
            height == in.height);
    std::vector<std::int32_t> image(pixels.size());
    require(synthesize_frame(params, weights, {rebuilt.data(), rebuilt.size()},
                             {image.data(), image.size()},
                             {scratch.data(), scratch.size()}) == Status::Ok);
    require(image == pixels);
    return "exact\n";
}

/// The checks of the case of kind Every are the cases themselves: nothing more.
///
/// @param[in] input the bytes of a case of fuzz_roundtrip.
/// @return the output of the case.
inline std::string roundtrip_output(std::span<const std::uint8_t> input) {
    return check_roundtrip(inputfmt::roundtrip::parse(input));
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_ROUNDTRIP_HPP
