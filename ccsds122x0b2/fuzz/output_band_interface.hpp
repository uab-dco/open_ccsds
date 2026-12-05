// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_band_interface defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the interface that 122.1 needs from the band
// coder. A band is coded as a stand-alone image, once at a time
// and by a band encoder that receives the rows in pieces. Input format: format_band_interface.hpp.
//
// Properties: both ways give the same bytes and the same table; the table is contiguous, each
// segment is a whole number of code words and has the size that its policy says (the limit when it
// is filled or cut; for the last segment of an image with padded rows, its rows' share of that
// limit, and the whole of it when FrameParams::adjust_last_byte_limit is off); each segment decodes
// alone and reports exactly the bytes of its entry, so that the consumed bytes chain from one
// segment to the next and rebuild the table; the coefficients of the segments of a lossless band
// are those of the transform of the stand-alone image; errors (a table or output that is too small,
// rows that are not whole or too many or too few, a short segment without Part 3) are values.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_BAND_INTERFACE_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_BAND_INTERFACE_HPP

#include "format_band_interface.hpp"
#include "pixel_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

namespace band_detail {

/// The policy of every segment of a case.
struct CasePolicy {
    const inputfmt::band::Input &in;

    /// @param[in] index the segment.
    /// @param[in] count the number of segments.
    /// @return its policy.
    [[nodiscard]] ccsds122::SegmentPolicy operator()(std::uint64_t index,
                                                     std::uint64_t count) const noexcept {
        const unsigned word = in.word_bytes;
        const std::uint32_t floor_bytes = (24U + word - 1U) / word * word; // above any header
        switch (in.mode) {
        case 1:
            return ccsds122::UniformPolicy{.policy = ccsds122::lossless_policy(word),
                                           .parts_in_first_segment_only = true}(index, count);
        case 2:
            return ccsds122::fixed_rate_policy(word, floor_bytes + word * (in.rate_units % 400U));
        case 3:
            return ccsds122::quality_policy(word, in.plane, in.stage);
        case 4: {
            ccsds122::SegmentPolicy p = ccsds122::lossless_policy(word);
            p.seg_byte_limit =
                floor_bytes +
                word * (static_cast<std::uint32_t>((in.rate_units + 37U * index) % 400U));
            p.use_fill = index % 2 == 0;
            p.dc_stop = index % 5 == 4;
            return p;
        }
        default:
            return ccsds122::UniformPolicy{.policy = ccsds122::lossless_policy(word),
                                           .parts_in_first_segment_only = false}(index, count);
        }
    }
};

/// Which optional parts the header of a segment has, from the definition of
/// FrameParams::repeat_header_parts: with it, those that the policy asks for; without it, a segment
/// after the first has Part 2 only when its values are not those of the segment before, Part 3 only
/// when it does not hold S blocks and no Part 4. (The policies here give the same Part 2 values
/// either to all segments or to no two neighbours, so that the values in force are those of the
/// segment before.)
struct Parts {
    bool part2 = false;
    bool part3 = false;
    bool part4 = false;
};

/// @param[in] frame the band.
/// @param[in] policy the policy of the case.
/// @param[in] s the segment.
/// @param[in] count the number of segments.
/// @return the parts that its policy and the frame give it, before any adjustment of its limit.
[[nodiscard]] inline Parts parts_of(const ccsds122::FrameParams &frame, const CasePolicy &policy,
                                    std::uint64_t s, std::uint64_t count) {
    const ccsds122::SegmentPolicy p = policy(s, count);
    if (frame.repeat_header_parts || s == 0U) {
        return {p.write_part2, p.write_part3, p.write_part4};
    }
    const ccsds122::SegmentPolicy before = policy(s - 1U, count);
    const bool changed = before.seg_byte_limit != p.seg_byte_limit || before.dc_stop != p.dc_stop ||
                         before.bit_plane_stop != p.bit_plane_stop ||
                         before.stage_stop != p.stage_stop || before.use_fill != p.use_fill;
    const std::uint64_t blocks =
        std::uint64_t{(frame.image.width + 7U) / 8U} * ((frame.image.height + 7U) / 8U);
    return {p.write_part2 && changed,
            p.write_part3 && blocks - s * frame.segment_blocks < frame.segment_blocks, false};
}

/// The limit of a segment, counted here from the definition: that of its policy, but the last
/// segment of an image with padded rows, after others under the same limit and stops, gets its
/// rows' share (FrameParams::adjust_last_byte_limit). A block of the bottom row has 8 - PadRows
/// rows of the image among its 8, any other has 8.
///
/// @param[in] frame the band.
/// @param[in] policy the policy of the case.
/// @param[in] s the segment.
/// @param[in] count the number of segments.
/// @return the limit, and the one of the policy itself when nothing is taken off.
[[nodiscard]] inline std::uint32_t limit_of(const ccsds122::FrameParams &frame,
                                            const CasePolicy &policy, std::uint64_t s,
                                            std::uint64_t count) {
    const ccsds122::SegmentPolicy p = policy(s, count);
    const unsigned word = frame.code_word_bytes;
    const std::uint32_t pad = (8U - frame.image.height % 8U) % 8U;
    if (!frame.adjust_last_byte_limit || s == 0U || s + 1U != count || pad == 0U ||
        p.seg_byte_limit >= (std::uint32_t{1} << 27U) / word * word) {
        return p.seg_byte_limit;
    }
    const ccsds122::SegmentPolicy before = policy(s - 1U, count);
    if (before.seg_byte_limit != p.seg_byte_limit || before.dc_stop != p.dc_stop ||
        before.bit_plane_stop != p.bit_plane_stop || before.stage_stop != p.stage_stop ||
        before.use_fill != p.use_fill) {
        return p.seg_byte_limit;
    }
    const std::uint64_t across = (frame.image.width + 7U) / 8U;
    const std::uint64_t down = (frame.image.height + 7U) / 8U;
    std::uint64_t rows = 0;
    std::uint64_t all = 0;
    for (std::uint64_t block = s * frame.segment_blocks; block < across * down; ++block) {
        rows += block / across + 1U == down ? 8U - pad : 8U;
        all += 8U;
    }
    const Parts parts = parts_of(frame, policy, s, count);
    const std::uint64_t header = 4U + (parts.part3 ? 3U : 0U) + (parts.part4 ? 8U : 0U);
    return static_cast<std::uint32_t>(
        std::max(p.seg_byte_limit * rows / all / word * word, (header + word - 1U) / word * word));
}

/// What decoding the segments of a band one at a time gave.
struct PartsResult {
    std::expected<ccsds122::DecodeSummary, ccsds122::Error> summary; ///< the summary or the error
    std::vector<std::int32_t> image;                                 ///< the pixels
};

/// Decodes the segments of a band with a BandDecoder, each from a buffer of its own that holds
/// just its bytes (so that a read past the end of a segment is found by the sanitizers), as a
/// parser of collections does. Only the first `cut` bytes of the stream exist.
///
/// @param[in] frame the band.
/// @param[in] first the policy of the first segment.
/// @param[in] stream the coded segments.
/// @param[in] table the table of the segments.
/// @param[in] cut how many bytes of the stream exist.
/// @param[in,out] memory the workspace of the decoder.
/// @return the summary and the image.
inline PartsResult decode_by_parts(const ccsds122::FrameParams &frame,
                                   const ccsds122::SegmentPolicy &first,
                                   std::span<const std::uint8_t> stream,
                                   std::span<const ccsds122::SegmentInfo> table, std::size_t cut,
                                   Memory &memory) {
    PartsResult result;
    result.image.assign(std::size_t{frame.image.width} * frame.image.height, 0);
    ccsds122::BandDecoder decoder;
    const auto began =
        decoder.begin(frame, first, ccsds122::Reconstruction::Informative, memory.workspace());
    if (!began) {
        result.summary = std::unexpected(began.error());
        return result;
    }
    for (const ccsds122::SegmentInfo &entry : table) {
        if (entry.offset >= cut) {
            break;
        }
        const std::size_t end = std::min<std::size_t>(entry.offset + entry.bytes, cut);
        const std::vector<std::uint8_t> piece(stream.begin() +
                                                  static_cast<std::ptrdiff_t>(entry.offset),
                                              stream.begin() + static_cast<std::ptrdiff_t>(end));
        const auto read = decoder.accept_segment(piece, static_cast<std::uint32_t>(entry.blocks));
        if (!read && read.error() == ccsds122::Error::TruncatedData &&
            decoder.summary().segments > 0U) {
            break;
        }
        if (!read) {
            result.summary = std::unexpected(read.error());
            return result;
        }
        if (read->data_ended) {
            break;
        }
    }
    result.summary = decoder.finish(result.image);
    return result;
}

} // namespace band_detail

/// @param[in] in a case.
/// @return the output text.
inline std::string check_band_interface(const inputfmt::band::Input &in) {
    using namespace ccsds122;
    FrameParams frame;
    frame.image = ImageParams{.width = in.width,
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
    const ImageGeometry g = image_geometry(frame.image);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    const std::uint64_t count = segment_count(g.block_count, frame.segment_blocks);
    const std::vector<std::int32_t> pixels = make_pixels(frame.image, in.pattern, in.seed);
    const band_detail::CasePolicy policy{in};
    // The whole frame at once.
    Memory memory(sizes);
    std::vector<std::uint8_t> out(std::size_t{1} << 22);
    std::vector<SegmentInfo> table(count);
    const auto whole = compress_frame(frame, pixels, policy, memory.workspace(), out, table);
    require(whole.has_value() && whole->segments == count);
    out.resize(whole->bytes);
    // The rows in pieces.
    {
        Memory pieces(sizes);
        BandEncoder encoder(frame, pieces.workspace());
        for (std::size_t row = 0; row < in.height; row += in.chunk) {
            const std::size_t rows = std::min<std::size_t>(in.chunk, in.height - row);
            require(encoder
                        .push_rows(std::span<const std::int32_t>(pixels).subspan(row * in.width,
                                                                                 rows * in.width))
                        .has_value());
        }
        require(encoder.rows() == in.height);
        std::vector<std::uint8_t> out2(std::size_t{1} << 22);
        std::vector<SegmentInfo> table2(count);
        const auto split = encoder.finish(policy, out2, table2);
        require(split.has_value() && split->bytes == whole->bytes && split->segments == count);
        require(std::equal(out.begin(), out.end(), out2.begin()));
        for (std::uint64_t s = 0; s < count; ++s) {
            require(table2[s].offset == table[s].offset && table2[s].bytes == table[s].bytes &&
                    table2[s].blocks == table[s].blocks &&
                    table2[s].truncated == table[s].truncated);
        }
    }
    // The table.
    std::size_t offset = 0;
    std::uint64_t blocks_seen = 0;
    for (std::uint64_t s = 0; s < count; ++s) {
        const SegmentPolicy p = policy(s, count);
        const std::uint32_t limit = band_detail::limit_of(frame, policy, s, count);
        require(table[s].offset == offset && table[s].bytes % in.word_bytes == 0 &&
                table[s].bytes <= limit && table[s].bytes > 0);
        require(table[s].blocks == blocks_in_segment(g.block_count, frame.segment_blocks, s));
        if (p.use_fill || table[s].truncated) {
            require(table[s].bytes == limit);
        }
        // The parts of the header; a segment cut at its share has no Part 2.
        SegmentHeader header;
        std::size_t header_bytes = 0;
        require(read_segment_header({out.data() + table[s].offset, table[s].bytes}, header,
                                    header_bytes) == Status::Ok);
        const band_detail::Parts parts = band_detail::parts_of(frame, policy, s, count);
        require(header.has_part2 == (parts.part2 && limit == p.seg_byte_limit) &&
                header.has_part3 == parts.part3 && header.has_part4 == parts.part4);
        offset += table[s].bytes;
        blocks_seen += table[s].blocks;
    }
    require(offset == whole->bytes && blocks_seen == g.block_count);
    // Each segment alone, the chain of consumed bytes, and the coefficients.
    const KnownParts known = known_parts_of(frame, policy(0, count));
    std::vector<std::int32_t> expected(sizes.coefficients);
    const bool compare = in.mode <= 1 && frame.image.integer_dwt;
    if (compare) {
        require(analyze_frame(frame.image, effective_weights(known.part4),
                              {pixels.data(), pixels.size()}, {expected.data(), expected.size()},
                              {memory.scratch.data(), memory.scratch.size()}) == Status::Ok);
    }
    Memory decoder(sizes);
    std::size_t position = 0;
    for (std::uint64_t s = 0; s < count; ++s) {
        // A segment cut at its share carries no Part 2: the limit in force is that of the one
        // before, and alone a filled segment whose data is all there is taken to have that size.
        const SegmentPolicy p = policy(s, count);
        const bool shared = band_detail::limit_of(frame, policy, s, count) != p.seg_byte_limit;
        const auto one = decode_band_segment(
            std::span<const std::uint8_t>(out).subspan(table[s].offset),
            shared ? known_parts_of(frame, policy(s - 1U, count)) : known, decoder.workspace());
        require(one.has_value());
        const bool told_whole = shared && p.use_fill && one->info.end == SegmentEnd::Complete;
        require(one->info.consumed_bytes == (told_whole ? p.seg_byte_limit : table[s].bytes) &&
                table[s].offset == position);
        require(one->info.setup.part3.segment_blocks == table[s].blocks);
        require(one->info.bit_depth_dc == table[s].bit_depth_dc &&
                one->info.bit_depth_ac == table[s].bit_depth_ac);
        if (compare) {
            std::vector<std::int32_t> storage(segment_buffer_size(table[s].blocks));
            const SegmentBuffer segment({storage.data(), storage.size()}, table[s].blocks);
            require(gather_segment(g, {expected.data(), expected.size()}, s * frame.segment_blocks,
                                   segment) == Status::Ok);
            require(std::equal(storage.begin(), storage.end(), one->coefficients.begin()));
            for (const std::uint8_t bits : one->unknown) {
                require(bits == 0);
            }
        }
        position += table[s].bytes;
    }
    require(position == whole->bytes);
    // With the adjustment off the last segment has the whole limit and says so, and nothing else
    // of the stream changes; the decoder takes both.
    {
        FrameParams full = frame;
        full.adjust_last_byte_limit = false;
        Memory other(sizes);
        std::vector<std::uint8_t> stream(std::size_t{1} << 22);
        std::vector<SegmentInfo> entries(count);
        const auto coded = compress_frame(full, pixels, policy, other.workspace(), stream, entries);
        require(coded.has_value() && entries[count - 1U].offset == table[count - 1U].offset &&
                std::equal(out.begin(),
                           out.begin() + static_cast<std::ptrdiff_t>(table[count - 1U].offset),
                           stream.begin()));
        require(entries[count - 1U].bytes <= policy(count - 1U, count).seg_byte_limit);
        std::vector<std::int32_t> image(pixels.size());
        const auto summary = decompress_frame(
            frame, policy(0, count), std::span<const std::uint8_t>(stream).first(coded->bytes),
            Reconstruction::Informative, other.workspace(), image);
        require(summary.has_value() && summary->complete && summary->bytes == coded->bytes);
        std::vector<std::int32_t> alike(pixels.size());
        const auto unadjusted = decompress_frame(
            full, policy(0, count), std::span<const std::uint8_t>(stream).first(coded->bytes),
            Reconstruction::Informative, other.workspace(), alike);
        require(unadjusted.has_value() && unadjusted->complete &&
                unadjusted->bytes == coded->bytes && alike == image);
    }
    // The stream that was made decodes to its end.
    {
        Memory other(sizes);
        std::vector<std::int32_t> image(pixels.size());
        const auto summary = decompress_frame(
            frame, policy(0, count), out, Reconstruction::Informative, other.workspace(), image);
        require(summary.has_value() && summary->complete && summary->bytes == whole->bytes);
    }
    // The per-band decoder: the segments one at a time, each in a buffer of its own, give what
    // decompress_frame gives over the whole stream, also when the stream is cut anywhere.
    {
        const SegmentPolicy first = policy(0, count);
        for (const std::size_t cut :
             {out.size(), static_cast<std::size_t>(in.seed % (out.size() + 1U)), std::size_t{0},
              out.size() / 2U}) {
            Memory whole_memory(sizes);
            std::vector<std::int32_t> whole_image(sizes.pixels);
            const auto reference = decompress_frame(
                frame, first, std::span<const std::uint8_t>(out).first(cut),
                Reconstruction::Informative, whole_memory.workspace(), whole_image);
            Memory parts_memory(sizes);
            const band_detail::PartsResult parts =
                band_detail::decode_by_parts(frame, first, out, table, cut, parts_memory);
            require(reference.has_value() == parts.summary.has_value());
            if (!reference) {
                require(reference.error() == parts.summary.error());
                continue;
            }
            require(reference->segments == parts.summary->segments &&
                    reference->bytes == parts.summary->bytes &&
                    reference->blocks == parts.summary->blocks &&
                    reference->complete == parts.summary->complete &&
                    reference->exact == parts.summary->exact);
            require(std::equal(whole_image.begin(), whole_image.end(), parts.image.begin()));
            require(cut != out.size() ||
                    (reference->complete && reference->blocks == g.block_count));
        }
        // Misuse and refusals are values; a refused segment leaves the band_decoder as it was.
        Memory misuse(sizes);
        std::vector<std::int32_t> image(sizes.pixels);
        BandDecoder band_decoder;
        FrameParams bad = frame;
        bad.segment_blocks = 0;
        require(validate_frame_params(frame).has_value());
        require(validate_frame_params(bad).error() == Error::InvalidParameter);
        require(band_decoder.begin(bad, first, Reconstruction::Informative, misuse.workspace())
                    .error() == Error::InvalidParameter);
        FrameWorkspace small = misuse.workspace();
        small.coefficients = small.coefficients.first(sizes.coefficients - 1U);
        require(band_decoder.begin(frame, first, Reconstruction::Informative, small).error() ==
                Error::InsufficientMemory);
        require(band_decoder.begin(frame, first, Reconstruction::Informative, misuse.workspace())
                    .has_value());
        const std::span<const std::uint8_t> stream(out);
        const std::uint32_t first_blocks = static_cast<std::uint32_t>(table[0].blocks);
        require(
            band_decoder.accept_segment(stream.first(table[0].bytes), first_blocks - 1U).error() ==
            Error::InvalidCodedData);
        require(band_decoder.summary().blocks == 0 && band_decoder.summary().segments == 0);
        require(band_decoder.accept_segment(stream.first(1), first_blocks).error() ==
                Error::TruncatedData);
        const auto read = band_decoder.accept_segment(stream.first(table[0].bytes), first_blocks);
        require(read.has_value() && read->consumed_bytes == table[0].bytes && !read->data_ended);
        require(band_decoder.summary().blocks == first_blocks &&
                band_decoder.summary().segments == 1 &&
                band_decoder.summary().bytes == table[0].bytes);
        if (first_blocks > kMinSegmentBlocks) { // a header that declares more than S of the frame
            FrameParams narrow = frame;
            narrow.segment_blocks = kMinSegmentBlocks;
            Memory narrow_memory(workspace_sizes(narrow.image, narrow.segment_blocks));
            BandDecoder other;
            require(
                other.begin(narrow, first, Reconstruction::Informative, narrow_memory.workspace())
                    .has_value());
            require(other.accept_segment(stream.first(table[0].bytes), 0).error() ==
                    Error::InsufficientMemory);
            require(other.accept_segment(stream.first(table[0].bytes), kMinSegmentBlocks).error() ==
                    Error::InvalidCodedData);
        }
        // Each array of the workspace one element short is refused on its own.
        {
            const FrameWorkspace full = misuse.workspace();
            const auto refused = [&](const FrameWorkspace &short_ws) {
                BandDecoder probe;
                return probe.begin(frame, first, Reconstruction::Informative, short_ws).error() ==
                       Error::InsufficientMemory;
            };
            FrameWorkspace ws = full;
            ws.coefficients = full.coefficients.first(sizes.coefficients - 1U);
            require(refused(ws));
            ws = full;
            ws.scratch = full.scratch.first(sizes.scratch - 1U);
            require(refused(ws));
            ws = full;
            ws.segment = full.segment.first(sizes.segment - 1U);
            require(refused(ws));
            ws = full;
            ws.blocks = full.blocks.first(sizes.blocks - 1U);
            require(refused(ws));
            ws = full;
            ws.unknown = full.unknown.first(sizes.segment - 1U);
            require(refused(ws));
            if (sizes.real > 0U) { // the float DWT only
                ws = full;
                ws.real = full.real.first(sizes.real - 1U);
                require(refused(ws));
                ws = full;
                ws.real_work = full.real_work.first(sizes.real_work - 1U);
                require(refused(ws));
            }
        }
        // The same arrays for decode_band_segment, which sizes them from the header.
        {
            Memory single(sizes);
            const FrameWorkspace full = single.workspace();
            const std::span<const std::uint8_t> head = stream.first(table[0].bytes);
            require(decode_band_segment(head, known, full).has_value());
            FrameWorkspace ws = full;
            ws.segment = full.segment.first(sizes.segment - 1U);
            require(decode_band_segment(head, known, ws).error() == Error::InsufficientMemory);
            ws = full;
            ws.blocks = full.blocks.first(sizes.blocks - 1U);
            require(decode_band_segment(head, known, ws).error() == Error::InsufficientMemory);
            ws = full;
            ws.unknown = full.unknown.first(sizes.segment - 1U);
            require(decode_band_segment(head, known, ws).error() == Error::InsufficientMemory);
        }
        // Parameters that the frame validation refuses, one field at a time.
        {
            FrameParams other = frame;
            other.image.width = 16;
            require(validate_frame_params(other).error() == Error::InvalidParameter);
            other = frame;
            other.segment_blocks = kMinSegmentBlocks - 1U;
            require(validate_frame_params(other).error() == Error::InvalidParameter);
            other.segment_blocks = kMaxSegmentBlocks + 1U;
            require(validate_frame_params(other).error() == Error::InvalidParameter);
            other = frame;
            other.code_word_bytes = 0;
            require(validate_frame_params(other).error() == Error::InvalidParameter);
            other.code_word_bytes = static_cast<std::uint8_t>(kMaxCodeWordBytes + 1U);
            require(validate_frame_params(other).error() == Error::InvalidParameter);
        }
        // A first segment that contradicts the frame in one field, or an image that ends where
        // the frame says it does not (PadRows), is refused.
        {
            const auto refused_as = [&](const FrameParams &other) {
                Memory other_memory(workspace_sizes(other.image, other.segment_blocks));
                BandDecoder probe;
                require(
                    probe.begin(other, first, Reconstruction::Informative, other_memory.workspace())
                        .has_value());
                return probe.accept_segment(stream.first(table[0].bytes), 0).error();
            };
            FrameParams other = frame;
            other.image.width = in.width % 8U == 0U ? in.width - 1U : in.width + 1U;
            require(refused_as(other) == Error::InvalidCodedData);
            other = frame;
            other.image.bit_depth = in.depth == 1U ? 2U : in.depth - 1U;
            require(refused_as(other) == Error::InvalidCodedData);
            // With HeaderBitDepth::AtMostImage the depth of the header may be below that of the
            // image, not above it.
            const auto at_most = [&](const FrameParams &deeper) {
                Memory other_memory(workspace_sizes(deeper.image, deeper.segment_blocks));
                BandDecoder probe;
                require(probe
                            .begin(deeper, first, Reconstruction::Informative,
                                   other_memory.workspace(), HeaderBitDepth::AtMostImage)
                            .has_value());
                return probe.accept_segment(stream.first(table[0].bytes), 0);
            };
            if (in.depth > 1U) {
                require(at_most(other).error() == Error::InvalidCodedData);
            }
            if (in.depth < 16U) {
                other.image.bit_depth = in.depth + 1U;
                require(refused_as(other) == Error::InvalidCodedData);
                require(at_most(other).has_value());
            }
            other = frame;
            other.image.signed_pixels = !in.is_signed;
            require(refused_as(other) == Error::InvalidCodedData);
            other = frame;
            other.image.integer_dwt = in.float_dwt;
            require(refused_as(other) == Error::InvalidCodedData);
            other = frame;
            other.image.height = in.height % 8U == 0U ? in.height - 1U : in.height + 1U;
            Memory taller(workspace_sizes(other.image, other.segment_blocks));
            std::vector<std::int32_t> taller_image(taller.pixels.size());
            require(decompress_frame(other, first, out, Reconstruction::Informative,
                                     taller.workspace(), taller_image)
                        .error() == Error::InvalidCodedData);
        }
        const auto done = band_decoder.finish(image);
        require(done.has_value() && done->blocks == first_blocks && done->complete == (count == 1));
    }
    // The bit packer: bits first bit first, a byte at a time, and bits that do not fit are dropped.
    {
        std::array<std::uint8_t, 2> bytes{0xFF, 0xFF};
        BitPacker packer({bytes.data(), bytes.size()});
        packer.write_bits(0x5U, 3U);
        packer.write_bits(0xFFU, 8U);
        require(packer.bit_count() == 11 && !packer.full() && !packer.overflowed() &&
                bytes[0] == 0xBF && bytes[1] == 0xE0);
        packer.write_bits(0U, 10U);
        require(packer.bit_count() == 16 && packer.full() && packer.overflowed());
    }
    // The mapping of the statuses of the core to errors.
    require(to_error(Status::InsufficientMemory) == Error::InsufficientMemory &&
            to_error(Status::InvalidCodedData) == Error::InvalidCodedData &&
            to_error(Status::TruncatedData) == Error::TruncatedData &&
            to_error(Status::InvalidParameter) == Error::InvalidParameter);
    // Errors are values.
    {
        Memory scratch(sizes);
        std::vector<SegmentInfo> small(count - 1);
        require(compress_frame(frame, pixels, policy, scratch.workspace(), out, small).error() ==
                Error::InsufficientMemory);
        std::vector<std::uint8_t> short_out(whole->bytes - 1);
        require(
            compress_frame(frame, pixels, policy, scratch.workspace(), short_out, table).error() ==
            Error::OutputOverflow);
        BandEncoder encoder(frame, scratch.workspace());
        require(
            encoder.push_rows(std::span<const std::int32_t>(pixels).first(in.width - 1)).error() ==
            Error::InvalidParameter);
        require(encoder.finish(policy, out, table).error() == Error::InvalidParameter);
        require(encoder.push_rows(pixels).has_value());
        require(encoder.push_rows(std::span<const std::int32_t>(pixels).first(in.width)).error() ==
                Error::InvalidParameter);
        const std::uint32_t last = table[count - 1].blocks;
        if (last != frame.segment_blocks) { // a short segment must say how long it is
            const auto without_part3 = [&policy](std::uint64_t s, std::uint64_t n) {
                SegmentPolicy p = policy(s, n);
                p.write_part3 = p.write_part3 && s + 1 != n;
                return p;
            };
            require(compress_frame(frame, pixels, without_part3, scratch.workspace(), out, table)
                        .error() == Error::InvalidParameter);
        }
    }
    return "interface consistent\n";
}

/// @param[in] input the bytes of a case of fuzz_band_interface.
/// @return the output of the case.
inline std::string band_interface_output(std::span<const std::uint8_t> input) {
    return check_band_interface(inputfmt::band::parse(input));
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_BAND_INTERFACE_HPP
