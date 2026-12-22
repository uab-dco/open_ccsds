// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_frame defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the library as a whole (src/ccsds122.hpp). A
// frame is compressed under a policy, decompressed again, and the reconstruction of coefficients
// of which only some bits are known is checked. Input format: format_frame.hpp.
//
// Properties of kind 0: with the integer DWT and a lossless policy, in any header-part layout, the
// image is exactly the original and every bit was known; with the float DWT it is within a few
// levels of it; under a limit or a stop the decoding is complete, the pixels are inside the range,
// and the informative reconstruction of the coefficients lies inside the interval of values that
// the received bits allow. Kind 1: the numbers of 120.1-G-3 4.4 and the properties of the
// reconstruction; also, on fixed images, what a header after the first may say and what a
// decoder that is told the selection of code options holds a segment to. Kind 2: a stream that is
// cut gives what is complete in it, and is complete as soon as it holds the coded data of every
// segment: only zero fill to the next word after the last coded bit (4.2.3.2.5) may be missing.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_FRAME_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_FRAME_HPP

#include "format_frame.hpp"
#include "output_band_interface.hpp"
#include "simple_bit_sink.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

namespace frame_detail {

/// The largest error in the pixels that the harness accepts from the float DWT with rounded
/// coefficients (three levels, G120.1 4.4.1 NOTE). Measured: the cases of the harness stay within
/// 1; an allowance of 3 is a margin, not a bound that was proved.
inline constexpr std::int64_t kFloatTolerance = 3;

/// @param[in] in a case.
/// @return the parameters of its frame.
inline ccsds122::FrameParams frame_of(const inputfmt::band::Input &in) {
    ccsds122::FrameParams frame;
    frame.image = ccsds122::ImageParams{.width = in.width,
                                        .height = in.height,
                                        .bit_depth = in.depth,
                                        .signed_pixels = in.is_signed,
                                        .integer_dwt = !in.float_dwt};
    frame.segment_blocks = in.blocks;
    frame.opt_dc_select = in.opt_dc;
    frame.opt_ac_select = in.opt_ac;
    frame.repeat_header_parts = in.mode == 0; // mode 0: every part in every segment
    frame.code_word_bytes = static_cast<std::uint8_t>(in.word_bytes);
    frame.custom_weights = in.custom_weights && !in.float_dwt;
    if (frame.custom_weights) {
        for (std::size_t i = 0; i < 10; ++i) {
            frame.weights.exponent[i] = static_cast<std::uint8_t>(in.custom[i]);
        }
    }
    return frame;
}

/// The transpose of an image, by its definition.
///
/// @param[in] image `height` rows of `width` samples.
/// @param[in] width its columns.
/// @param[in] height its rows.
/// @return `width` rows of `height` samples.
inline std::vector<std::int32_t> transposed_image(const std::vector<std::int32_t> &image,
                                                  std::size_t width, std::size_t height) {
    std::vector<std::int32_t> out(image.size());
    for (std::size_t row = 0; row < height; ++row) {
        for (std::size_t column = 0; column < width; ++column) {
            out[(column * height) + row] = image[(row * width) + column];
        }
    }
    return out;
}

/// TransposeImg 1 gives the transpose of what TransposeImg 0 gives (4.2.5.2.7), for every kind of
/// stream that the compressor makes here. It never writes 1, so the streams are made by hand:
/// once by setting the bit in every Part 4, once without any Part 4, the decoder being told.
///
/// @param[in] in the case.
inline void check_transposed(const inputfmt::band::Input &in) {
    using namespace ccsds122;
    const FrameParams frame = frame_of(in);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    const std::uint64_t count = segment_count(image_geometry(frame.image).block_count, in.blocks);
    const std::vector<std::int32_t> pixels = make_pixels(frame.image, in.pattern, in.seed);
    for (const bool part4 : {true, false}) {
        const auto policy = [&in, part4](std::uint64_t index, std::uint64_t total) {
            SegmentPolicy p = band_detail::CasePolicy{in}(index, total);
            p.write_part4 = p.write_part4 && part4;
            return p;
        };
        Memory encoder(sizes);
        std::vector<std::uint8_t> out(std::size_t{1} << 22);
        std::vector<SegmentInfo> table(count);
        const auto coded = compress_frame(frame, pixels, policy, encoder.workspace(), out, table);
        require(coded.has_value());
        out.resize(coded->bytes);
        Memory decoder(sizes);
        std::vector<std::int32_t> plain(pixels.size());
        const auto straight = decompress_frame(
            frame, policy(0, count), out, Reconstruction::Informative, decoder.workspace(), plain);
        require(straight.has_value() && straight->complete && !straight->transposed);
        std::size_t changed = 0;
        for (const SegmentInfo &segment : table) {
            SegmentHeader header;
            std::size_t size = 0;
            require(read_segment_header({out.data() + segment.offset, segment.bytes}, header,
                                        size) == Status::Ok);
            if (header.has_part4) { // bit 28 of Part 4, which is the last 8 bytes of the header
                out[segment.offset + size - 5U] |= 0x08U;
                ++changed;
            }
        }
        require((changed > 0U) == part4);
        std::vector<std::int32_t> turned(pixels.size());
        const auto transposed =
            decompress_frame(frame, policy(0, count), out, Reconstruction::Informative,
                             decoder.workspace(), turned, !part4);
        require(transposed.has_value() && transposed->transposed && transposed->complete &&
                transposed->exact == straight->exact);
        require(turned == transposed_image(plain, in.width, in.height));
    }
}

inline void check_round_trip(const inputfmt::band::Input &in) {
    using namespace ccsds122;
    const FrameParams frame = frame_of(in);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    const std::uint64_t count = segment_count(image_geometry(frame.image).block_count, in.blocks);
    const std::vector<std::int32_t> pixels = make_pixels(frame.image, in.pattern, in.seed);
    const band_detail::CasePolicy policy{in};
    Memory encoder(sizes);
    std::vector<std::uint8_t> out(std::size_t{1} << 22);
    std::vector<SegmentInfo> table(count);
    const auto coded = compress_frame(frame, pixels, policy, encoder.workspace(), out, table);
    require(coded.has_value());
    const std::span<const std::uint8_t> stream(out.data(), coded->bytes);
    const bool lossless = in.mode <= 1;
    std::vector<std::int32_t> images[2];
    for (const Reconstruction mode : {Reconstruction::Informative, Reconstruction::Truncated}) {
        Memory decoder(sizes);
        std::vector<std::int32_t> image(pixels.size());
        const auto summary =
            decompress_frame(frame, policy(0, count), stream, mode, decoder.workspace(), image);
        require(summary.has_value() && summary->complete && summary->segments == count &&
                summary->bytes == coded->bytes);
        const std::int64_t half = std::int64_t{1} << (in.depth - 1);
        for (const std::int32_t v : image) {
            require(in.is_signed ? (v >= -half && v < half) : (v >= 0 && v < 2 * half));
        }
        if (lossless && frame.image.integer_dwt) {
            require(image == pixels && summary->exact);
        }
        if (lossless && !frame.image.integer_dwt) {
            for (std::size_t i = 0; i < pixels.size(); ++i) {
                require(std::abs(std::int64_t{image[i]} - pixels[i]) <= kFloatTolerance);
            }
        }
        images[mode == Reconstruction::Informative ? 0 : 1] = image;
        // The stream describes itself: what the first header says (S, options, word length,
        // weights, limits) is enough, whatever the decoder is told about them (the tools do this).
        FrameParams told = frame;
        told.custom_weights = false;
        told.weights = SubbandWeights{};
        told.opt_dc_select = told.opt_ac_select = false;
        told.code_word_bytes = 1;
        told.segment_blocks = static_cast<std::uint32_t>(std::clamp<std::uint64_t>(
            image_geometry(frame.image).block_count, kMinSegmentBlocks, kMaxSegmentBlocks));
        Memory other(workspace_sizes(told.image, told.segment_blocks));
        std::vector<std::int32_t> again(pixels.size());
        const auto same =
            decompress_frame(told, lossless_policy(1), stream, mode, other.workspace(), again);
        require(same.has_value() && same->complete && again == image);
    }
    if (lossless) {
        require(images[0] == images[1]); // nothing unknown: the reconstruction has nothing to add
    }
}

/// Checks the reconstruction of coefficients (reconstruction.hpp).
inline std::string check_reconstruction() {
    using namespace ccsds122;
    const auto inform = Reconstruction::Informative;
    // 120.1-G-3 4.4.2 and 4.4.3: the examples.
    require(reconstruct_dc_integer(-320, 6, 0, inform) == -288);
    require(reconstruct_dc_float(-320, 6, inform) == -288.5);
    require(reconstruct_ac_float(-704, 6, inform) == -735.5);
    require(reconstruct_ac_integer(-704, 6, 2, inform) == -183); // HH3: weight 4, b* = 4, a* = 176
    // Properties over a small domain: the value lies inside the interval that the known bits
    // allow, equals the truncated one when nothing is unknown, and is odd symmetric for AC.
    for (unsigned shift = 0; shift <= 3; ++shift) {
        for (unsigned unknown = 0; unknown <= 12; ++unknown) {
            for (std::int32_t k = -40; k <= 40; ++k) {
                const std::int32_t unit = static_cast<std::int32_t>(1U << std::max(unknown, shift));
                const std::int32_t value = k * unit; // a multiple of 2^L and of 2^shift
                const std::int64_t low = std::int64_t{value} / (std::int64_t{1} << shift);
                const std::int64_t high =
                    low + (std::int64_t{1} << (unknown > shift ? unknown - shift : 0)) - 1;
                const std::int64_t dc = reconstruct_dc_integer(value, unknown, shift, inform);
                require(dc >= low && dc <= high);
                require(reconstruct_dc_integer(value, unknown, shift, Reconstruction::Truncated) ==
                        low);
                const std::int64_t ac = reconstruct_ac_integer(value, unknown, shift, inform);
                require(ac == -reconstruct_ac_integer(-value, unknown, shift, inform));
                const std::int64_t magnitude = std::abs(ac);
                const std::int64_t base = std::abs(low);
                require(value == 0 ? ac == 0
                                   : (magnitude >= base && magnitude <= base + (high - low)));
                if (unknown <= shift) {
                    require(dc == low && magnitude == base);
                }
                const double fdc = reconstruct_dc_float(value, unknown, inform);
                require(fdc >= value - 0.5 &&
                        fdc <= value + std::ldexp(1.0, static_cast<int>(unknown)) - 0.5);
                require(reconstruct_ac_float(value, unknown, inform) ==
                        -reconstruct_ac_float(-value, unknown, inform));
            }
        }
    }
    return "-288 -288.5 -735.5 -183\n";
}

/// What a header after the first may say, on a fixed image of 56 x 20 pixels (21 blocks in
/// segments of 16 and 5, 4 padded rows). Each value of Part 2 is changed on its own: the second
/// segment carries Part 2 exactly when a value is not the one in force (the last segment of this
/// image is cut at its share, without Part 2, only under the values of the segment before), and the
/// stream decodes. A second Part 4 of another pixel bit depth is refused, also where the depth of
/// the image only bounds that of the headers.
inline void check_later_headers() {
    using namespace ccsds122;
    FrameParams frame;
    frame.image = ImageParams{
        .width = 56, .height = 20, .bit_depth = 8, .signed_pixels = false, .integer_dwt = true};
    frame.segment_blocks = 16;
    ImageParams narrow = frame.image; // pixels that a header of 7 bits can give too
    narrow.bit_depth = 7;
    const std::vector<std::int32_t> pixels = make_pixels(narrow, 0, 1);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    SegmentPolicy first = lossless_policy(1);
    first.seg_byte_limit = 120;
    std::vector<std::uint8_t> out(std::size_t{1} << 16);
    std::vector<SegmentInfo> table(2);
    for (unsigned changed = 0; changed <= 4U; ++changed) {
        SegmentPolicy second = first;
        second.dc_stop = changed == 1U;
        second.bit_plane_stop = changed == 2U ? std::uint8_t{3} : first.bit_plane_stop;
        second.stage_stop = changed == 3U ? std::uint8_t{1} : first.stage_stop;
        second.use_fill = changed == 4U;
        const auto policy = [&first, &second](std::uint64_t s, std::uint64_t) {
            return s == 0U ? first : second;
        };
        for (const bool repeat : {false, true}) {
            frame.repeat_header_parts = repeat;
            Memory memory(sizes);
            const auto coded =
                compress_frame(frame, pixels, policy, memory.workspace(), out, table);
            require(coded.has_value() && coded->segments == 2U);
            SegmentHeader header;
            std::size_t size = 0;
            require(read_segment_header({out.data() + table[1].offset, table[1].bytes}, header,
                                        size) == Status::Ok);
            require(header.has_part2 == (changed != 0U));
            if (header.has_part2) {
                require(header.part2.seg_byte_limit == 120U &&
                        header.part2.dc_stop == second.dc_stop &&
                        header.part2.bit_plane_stop == second.bit_plane_stop &&
                        header.part2.stage_stop == second.stage_stop &&
                        header.part2.use_fill == second.use_fill);
            } else {
                require(table[1].bytes <= 60U); // 160 of the 320 samples are padding
            }
            std::vector<std::int32_t> image(pixels.size());
            const auto summary = decompress_frame(
                frame, first, std::span<const std::uint8_t>(out).first(coded->bytes),
                Reconstruction::Informative, memory.workspace(), image);
            require(summary.has_value() && summary->complete && summary->bytes == coded->bytes);
            if (repeat && changed != 0U) { // the second segment has Part 4
                std::uint8_t &depth = out[table[1].offset + size - 8U]; // its first byte
                depth = static_cast<std::uint8_t>((depth & 0xF0U) | 7U);
                BandDecoder decoder;
                require(decoder
                            .begin(frame, first, Reconstruction::Informative, memory.workspace(),
                                   HeaderBitDepth::AtMostImage)
                            .has_value());
                const std::span<const std::uint8_t> stream(out.data(), coded->bytes);
                require(decoder.accept_segment(stream.first(table[0].bytes), 16).has_value());
                require(decoder.accept_segment(stream.subspan(table[1].offset), 5).error() ==
                        Error::InvalidCodedData);
            }
        }
    }
}

/// What BandDecoder::know_selection says, on a fixed band of 64 x 32 pixels, signed: two segments
/// of 16 blocks. The quantized DC of each segment are 1, 0, -1, -2, -1, -2, ...: fifteen mapped
/// differences of 1, which the heuristic method codes with k = 0 and the optimum one uncoded
/// (4.3.2.13 a). A segment without Part 3 is held to what the decoder is told, unless a header has
/// carried Part 3 before.
inline void check_known_selection() {
    using namespace ccsds122;
    FrameParams frame;
    frame.image = ImageParams{
        .width = 64, .height = 32, .bit_depth = 8, .signed_pixels = true, .integer_dwt = true};
    frame.segment_blocks = 16;
    const auto segment = [](unsigned number, bool part3) {
        std::vector<std::int32_t> storage(segment_buffer_size(16U), 0);
        const SegmentBuffer coefficients({storage.data(), storage.size()}, 16U);
        coefficients.coefficient(0U, 0U) = 8;
        for (std::uint32_t m = 2; m < 16U; ++m) {
            coefficients.coefficient(m, 0U) = m % 2U == 0U ? -8 : -16;
        }
        SegmentParams params;
        params.part1.start_image = number == 0U;
        params.part1.end_image = number == 1U;
        params.part1.segment_count = static_cast<std::uint8_t>(number);
        params.part2.seg_byte_limit = largest_byte_limit(1);
        params.part2.stage_stop = 3;
        params.part3.segment_blocks = 16U;
        params.part3.opt_dc_select = false;
        params.part3.opt_ac_select = false;
        params.write_part2 = false;
        params.write_part3 = part3;
        params.write_part4 = false;
        params.part4.image_width = 64;
        params.part4.pixel_bit_depth = 8;
        params.part4.signed_pixels = true;
        params.part4.integer_dwt = true;
        params.part4.code_word_bytes = 1;
        std::vector<BlockHistory> history(16U);
        SimpleBitSink sink;
        SegmentResult result;
        require(encode_segment(params, coefficients, {history.data(), history.size()}, sink,
                               result) == Status::Ok);
        return sink.bytes();
    };
    Memory memory(workspace_sizes(frame.image, frame.segment_blocks));
    const SegmentPolicy first = lossless_policy(1);
    BandDecoder decoder;
    const auto begin = [&]() {
        require(decoder.begin(frame, first, Reconstruction::Informative, memory.workspace())
                    .has_value());
    };
    const std::vector<std::uint8_t> unsaid = segment(0U, false);
    begin();
    decoder.know_selection(false, false);
    require(decoder.accept_segment(unsaid, 16).has_value());
    begin();
    decoder.know_selection(true, true);
    require(decoder.accept_segment(unsaid, 16).error() == Error::InvalidCodedData);
    begin();
    require(decoder.accept_segment(segment(0U, true), 16).has_value());
    decoder.know_selection(true, true); // without effect: Part 3 has said heuristic
    require(decoder.accept_segment(segment(1U, false), 16).has_value());
}

inline void check_cut_streams(const inputfmt::band::Input &in) {
    using namespace ccsds122;
    inputfmt::band::Input lossless = in;
    lossless.mode = in.mode <= 1 ? in.mode : 0;
    lossless.float_dwt = false;
    const FrameParams frame = frame_of(lossless);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    const std::uint64_t count = segment_count(image_geometry(frame.image).block_count, in.blocks);
    const std::vector<std::int32_t> pixels = make_pixels(frame.image, in.pattern, in.seed);
    const band_detail::CasePolicy policy{lossless};
    Memory encoder(sizes);
    std::vector<std::uint8_t> out(std::size_t{1} << 22);
    std::vector<SegmentInfo> table(count);
    const auto coded = compress_frame(frame, pixels, policy, encoder.workspace(), out, table);
    require(coded.has_value());
    // The coded data ends in the last segment, less than one word before the stream does: what
    // follows its last coded bit is zero fill (4.2.3.2.5 b 2 and c).
    Memory whole(sizes);
    const SegmentInfo &tail = table[count - 1];
    const auto last =
        decode_band_segment(std::span<const std::uint8_t>(out).subspan(tail.offset, tail.bytes),
                            known_parts_of(frame, policy(0, count)), whole.workspace());
    require(last.has_value() && last->info.end == SegmentEnd::Complete);
    const std::size_t data_end =
        tail.offset + static_cast<std::size_t>((last->info.end_bit + 7U) / 8U);
    require(data_end <= coded->bytes && coded->bytes - data_end < frame.code_word_bytes);
    for (std::size_t i = data_end; i < coded->bytes; ++i) {
        require(out[i] == 0U);
    }
    const std::size_t step = std::max<std::size_t>(1, coded->bytes / 150);
    std::uint64_t before = 0;
    for (std::size_t n = 0; n <= coded->bytes;
         n += n + step > coded->bytes && n != coded->bytes ? coded->bytes - n : step) {
        Memory decoder(sizes);
        std::vector<std::int32_t> image(pixels.size());
        const auto summary =
            decompress_frame(frame, policy(0, count), std::span<const std::uint8_t>(out).first(n),
                             Reconstruction::Informative, decoder.workspace(), image);
        if (!summary) {
            require(n < table[0].bytes &&
                    summary.error() != Error::InsufficientMemory); // no whole segment
        } else {
            require(summary->bytes <= n && summary->segments >= before);
            before = summary->segments;
            require(summary->complete == (n >= data_end));
            if (summary->complete) {
                require(image == pixels && summary->exact);
            }
        }
        if (n == coded->bytes) {
            break;
        }
    }
}

/// Misuse of the interface is refused as a value, with the error that says what is wrong.
inline void check_api_misuse(const inputfmt::band::Input &in) {
    using namespace ccsds122;
    FrameParams frame = frame_of(in);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    const std::uint64_t count = segment_count(image_geometry(frame.image).block_count, in.blocks);
    const std::vector<std::int32_t> pixels = make_pixels(frame.image, in.pattern, in.seed);
    const SegmentPolicy lossless = lossless_policy(in.word_bytes);
    const auto policy = [&lossless](std::uint64_t, std::uint64_t) { return lossless; };
    Memory memory(sizes);
    std::vector<std::uint8_t> out(std::size_t{1} << 22);
    std::vector<SegmentInfo> table(count);
    const auto coded = compress_frame(frame, pixels, policy, memory.workspace(), out, table);
    require(coded.has_value());
    const std::span<const std::uint8_t> stream(out.data(), coded->bytes);
    // Parameters that are not valid.
    FrameParams bad = frame;
    bad.segment_blocks = kMinSegmentBlocks - 1U;
    require(compress_frame(bad, pixels, policy, memory.workspace(), out, table).error() ==
            Error::InvalidParameter);
    std::vector<std::int32_t> image(pixels.size());
    require(decompress_frame(bad, lossless, stream, Reconstruction::Informative, memory.workspace(),
                             image)
                .error() == Error::InvalidParameter);
    const auto too_small_limit = [&lossless](std::uint64_t, std::uint64_t) {
        SegmentPolicy p = lossless;
        p.seg_byte_limit = 1; // not above the header
        return p;
    };
    require(
        compress_frame(frame, pixels, too_small_limit, memory.workspace(), out, table).error() ==
        Error::InvalidParameter);
    std::vector<std::int32_t> wrong = pixels;
    wrong[0] = static_cast<std::int32_t>(std::int64_t{1} << in.depth); // not a pixel of the image
    require(compress_frame(frame, wrong, policy, memory.workspace(), out, table).error() ==
            Error::InvalidParameter);
    // Memory that is too small.
    FrameWorkspace small = memory.workspace();
    small.coefficients = small.coefficients.first(small.coefficients.size() - 1U);
    require(compress_frame(frame, pixels, policy, small, out, table).error() ==
            Error::InsufficientMemory);
    require(compress_frame(frame, std::span<const std::int32_t>(pixels).first(pixels.size() - 1U),
                           policy, memory.workspace(), out, table)
                .error() == Error::InsufficientMemory);
    small = memory.workspace();
    small.unknown = small.unknown.first(small.unknown.size() - 1U);
    require(decompress_frame(frame, lossless, stream, Reconstruction::Informative, small, image)
                .error() == Error::InsufficientMemory);
    require(decompress_frame(frame, lossless, stream, Reconstruction::Informative,
                             memory.workspace(),
                             std::span<std::int32_t>(image).first(image.size() - 1U))
                .error() == Error::InsufficientMemory);
    small = memory.workspace();
    small.pixels = small.pixels.first(small.pixels.size() - 1U);
    BandEncoder encoder(frame, small);
    require(encoder.push_rows(std::span<const std::int32_t>(pixels).first(in.width)).error() ==
            Error::InsufficientMemory);
    small = memory.workspace();
    small.segment = small.segment.first(small.segment.size() - 1U);
    require(decode_band_segment(stream, known_parts_of(frame, lossless), small).error() ==
            Error::InsufficientMemory);
    // A stream for a taller image: the segments end before the image does.
    FrameParams taller = frame;
    taller.image.height += 8;
    Memory other(workspace_sizes(taller.image, taller.segment_blocks));
    std::vector<std::int32_t> taller_image(std::size_t{taller.image.width} * taller.image.height);
    require(decompress_frame(taller, lossless, stream, Reconstruction::Informative,
                             other.workspace(), taller_image)
                .error() == Error::InvalidCodedData);
    // The errors of the core, as the library names them.
    require(to_error(Status::InsufficientMemory) == Error::InsufficientMemory &&
            to_error(Status::InvalidCodedData) == Error::InvalidCodedData &&
            to_error(Status::TruncatedData) == Error::TruncatedData &&
            to_error(Status::InvalidParameter) == Error::InvalidParameter &&
            to_error(Status::Ok) == Error::InvalidParameter);
}

/// Decodes arbitrary bytes as the segments of the frame: no crash, whatever they hold.
inline std::string check_arbitrary_stream(const inputfmt::frame::Input &in) {
    using namespace ccsds122;
    const FrameParams frame = frame_of(in);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    Memory decoder(sizes);
    std::vector<std::int32_t> image(std::size_t{in.width} * in.height);
    const SegmentPolicy first = band_detail::CasePolicy{in}(0, 2);
    const auto summary = decompress_frame(frame, first, in.stream, Reconstruction::Informative,
                                          decoder.workspace(), image);
    if (!summary) {
        require(summary.error() != Error::InvalidParameter);
        return "refused\n";
    }
    const std::int64_t half = std::int64_t{1} << (in.depth - 1);
    for (const std::int32_t v : image) {
        require(in.is_signed ? (v >= -half && v < half) : (v >= 0 && v < 2 * half));
    }
    require(summary->bytes <= in.stream.size() &&
            summary->blocks <= image_geometry(frame.image).block_count);
    std::string text = "decoded " + std::to_string(summary->blocks) + " blocks";
    if (summary->transposed) { // the output has in.height samples a row
        std::string where;
        std::size_t set = 0;
        for (std::size_t i = 0; i < image.size(); ++i) {
            if (image[i] != 0 && ++set <= 4U) {
                where += " (" + std::to_string(i / in.height) + "," +
                         std::to_string(i % in.height) + ")=" + std::to_string(image[i]);
            }
        }
        text += ", transposed, " + std::to_string(set) + " pixels not 0:" + where;
    }
    return text + "\n";
}

} // namespace frame_detail

/// @param[in] input the bytes of a case of fuzz_frame.
/// @return the output of the case.
inline std::string frame_output(std::span<const std::uint8_t> input) {
    const inputfmt::frame::Input in = inputfmt::frame::parse(input);
    switch (in.kind) {
    case 4:
        frame_detail::check_api_misuse(in);
        return "misuse refused\n";
    case 3:
        return frame_detail::check_arbitrary_stream(in);
    case 0:
        frame_detail::check_round_trip(in);
        frame_detail::check_transposed(in);
        return "round trip consistent\n";
    case 1:
        frame_detail::check_later_headers();
        frame_detail::check_known_selection();
        return frame_detail::check_reconstruction();
    default:
        frame_detail::check_cut_streams(in);
        return "cut streams consistent\n";
    }
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_FRAME_HPP
