// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CCSDS122_HPP
#define CCSDS122X0B2_CCSDS122_HPP

// The public interface of the library: CCSDS 122.0-B-2 image data compression of one frame
// (C++23). All memory is the caller's; errors are values (std::expected).
//
// Compression (4.1: a frame is cut into segments of S blocks, each coded alone):
//   1. get workspace_sizes(image, S) elements of each array of a FrameWorkspace;
//   2. call compress_frame (or push rows into a BandEncoder and call finish) with a policy that
//      says, for each segment, its byte limit, its stops, whether it is filled and which header
//      parts it carries. The result is the bytes of the segments one after the other and a table
//      of where each one is (the band interface: every segment is separately addressable
//      and a whole number of code words).
//
// Decompression (DERIVED from the compressor): decompress_frame decodes the
// segments one after the other, each starting where the one before ends (consumed bytes), and
// reconstructs the image; decode_band_segment decodes one segment alone and reports its bytes; and
// BandDecoder (begin, accept_segment, finish) decodes the segments of one band as they arrive from
// anywhere, which is what decompress_frame does over one piece of memory.
// The reconstruction of coefficients of which only some bits were received is informative
// (reconstruction.hpp) and is selected by an argument whose default says so.
//
// The image height is not in the stream: the caller gives the ImageParams, and the width,
// depth and sign that a header carries must agree with it. The ImageParams are those of the coded
// image; with TransposeImg 1 (4.2.5.2.7) the decompressor gives its transpose. The compressor
// writes TransposeImg 0.

#include <ccsds122x0b2/core/bit_packer.hpp>
#include <ccsds122x0b2/core/frame_transform.hpp>
#include <ccsds122x0b2/core/segment_decoder.hpp>
#include <ccsds122x0b2/core/segment_encoder.hpp>
#include <ccsds122x0b2/dwt_float.hpp>
#include <ccsds122x0b2/reconstruction.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <type_traits>

namespace ccsds122 {

/// Why an operation of the library failed.
enum class Error : std::uint8_t {
    InvalidParameter,   ///< image, coding or policy parameters that the standard does not allow
    InsufficientMemory, ///< a workspace or a table is too small
    OutputOverflow,     ///< the output given is too small for the coded segments
    InvalidCodedData,   ///< a header or data that no compressor can produce, or that contradicts
                        ///< the image
    TruncatedData,      ///< the compressed data ends inside a header
};

/// @param[in] status a core status other than Ok.
/// @return the matching error.
[[nodiscard]] constexpr Error to_error(Status status) noexcept {
    switch (status) {
    case Status::InsufficientMemory:
        return Error::InsufficientMemory;
    case Status::InvalidCodedData:
        return Error::InvalidCodedData;
    case Status::TruncatedData:
        return Error::TruncatedData;
    case Status::Ok:
    default: // Status::InvalidParameter
        break;
    }
    return Error::InvalidParameter;
}

/// What is the same for every segment of a frame.
struct FrameParams {
    ImageParams image;                   ///< size, depth, sign, kind of DWT
    std::uint32_t segment_blocks = 128U; ///< S: 16 to 2^20 blocks in every segment but the last
    bool opt_dc_select = true;           ///< OptDCSelect (4.2.4.2.2): optimum code option for DC
                                         ///< (false: the heuristic of table 4-10)
    bool opt_ac_select = true;           ///< OptACSelect
    std::uint8_t code_word_bytes = 1U;   ///< CodeWordLength in bytes, 1 to 8 (4.2.5.2.8)
    bool custom_weights = false;         ///< integer DWT only: the weights below (3.9.4)
    SubbandWeights weights;              ///< exponents of the custom weights
    /// The last segment of an image with padded rows gets its rows' share of the SegByteLimit of
    /// the segments before it, and no Part 2, as the published CCSDS vectors have it (G120.1 3.8,
    /// Example 6). It applies when there is a byte limit, more than one segment, and the policy
    /// gives the last segment the Part 2 values of the one before; false gives it what the policy
    /// says. The decoder uses it to tell such a segment from one that lacks data.
    bool adjust_last_byte_limit = true;
    /// Whether every segment carries the parts that its policy asks for. When false, as the
    /// published CCSDS vectors are written, a segment after the first carries a part only when it
    /// says something new (4.2.1.3): Part 2 when its values differ from the ones in force, Part 3
    /// when the segment does not hold S blocks, Part 4 never. A part that the policy does not ask
    /// for is not written in either case.
    bool repeat_header_parts = false;
};

/// What is chosen for one segment (4.2.3, 4.2.1).
struct SegmentPolicy {
    std::uint32_t seg_byte_limit = kMaxSegByteLimit; ///< SegByteLimit in bytes, a multiple of the
                                                     ///< word, above the size of the header
    bool dc_stop = false;                            ///< DCStop
    std::uint8_t bit_plane_stop = 0U;                ///< BitPlaneStop
    std::uint8_t stage_stop = 3U;                    ///< StageStop (0 is stage 1)
    bool use_fill = false;                           ///< UseFill: zero bits to SegByteLimit
    bool write_part2 = true;                         ///< whether Part 2 is written
    bool write_part3 = true;                         ///< whether Part 3 is written (a segment
                                                     ///< that is not S blocks long needs it)
    bool write_part4 = true;                         ///< whether Part 4 is written
};

/// @param[in] code_word_bytes 1 to 8.
/// @return the largest SegByteLimit that is a whole number of words: 2^27 for 1, 2, 4 and 8 bytes.
[[nodiscard]] constexpr std::uint32_t largest_byte_limit(unsigned code_word_bytes) noexcept {
    return kMaxSegByteLimit / code_word_bytes * code_word_bytes;
}

/// @param[in] code_word_bytes 1 to 8.
/// @param[in] repeat_header_parts whether the policy asks for Parts 2 to 4 in every segment or in
/// none (4.2.1.3). Which of them a frame writes is also a matter of FrameParams.
/// @return the policy of lossless coding: no stop, no limit, no fill.
[[nodiscard]] constexpr SegmentPolicy lossless_policy(unsigned code_word_bytes,
                                                      bool repeat_header_parts = true) noexcept {
    SegmentPolicy p;
    p.seg_byte_limit = largest_byte_limit(code_word_bytes);
    p.write_part2 = repeat_header_parts;
    p.write_part3 = repeat_header_parts;
    p.write_part4 = repeat_header_parts;
    return p;
}

/// @param[in] code_word_bytes 1 to 8.
/// @param[in] bit_plane_stop BitPlaneStop.
/// @param[in] stage_stop StageStop.
/// @return the policy of quality limited coding (4.2.3.2.3, 4.2.3.2.4): every segment ends after
/// that stage of that plane.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the word length, BitPlaneStop and StageStop
[[nodiscard]] constexpr SegmentPolicy
quality_policy(unsigned code_word_bytes, unsigned bit_plane_stop, unsigned stage_stop) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    SegmentPolicy p = lossless_policy(code_word_bytes);
    p.bit_plane_stop = static_cast<std::uint8_t>(bit_plane_stop);
    p.stage_stop = static_cast<std::uint8_t>(stage_stop);
    return p;
}

/// @param[in] code_word_bytes 1 to 8.
/// @param[in] bytes the size of every segment, rounded down to a whole number of words.
/// @return the policy of fixed rate coding: every segment is cut at that size or filled up to it.
[[nodiscard]] constexpr SegmentPolicy fixed_rate_policy(unsigned code_word_bytes,
                                                        std::uint32_t bytes) noexcept {
    SegmentPolicy p = lossless_policy(code_word_bytes);
    p.seg_byte_limit = bytes / code_word_bytes * code_word_bytes;
    p.use_fill = true;
    return p;
}

/// The policy of every segment of a frame is a function of its position.
template <class Policy>
concept SegmentPolicyFunction =
    std::is_invocable_r_v<SegmentPolicy, const Policy &, std::uint64_t, std::uint64_t>;

/// A reference to a policy function, so that compress_frame is one function for every policy.
class PolicyRef {
  public:
    /// @param[in] policy a function object (const), which must outlive the reference.
    // NOLINTBEGIN(bugprone-easily-swappable-parameters): the segment and the count, as in the
    // policy
    template <SegmentPolicyFunction Policy>
    explicit PolicyRef(const Policy &policy) noexcept
        : context_(&policy),
          call_([](const void *context, std::uint64_t index, std::uint64_t count) {
              return (*static_cast<const Policy *>(context))(index, count);
          }) {}
    // NOLINTEND(bugprone-easily-swappable-parameters)

    /// @param[in] index the segment, 0 to count - 1.
    /// @param[in] count the number of segments.
    /// @return its policy.
    [[nodiscard]] SegmentPolicy operator()(std::uint64_t index, std::uint64_t count) const {
        return call_(context_, index, count);
    }

  private:
    const void *context_;
    SegmentPolicy (*call_)(const void *, std::uint64_t, std::uint64_t);
};

/// A policy that gives the same to every segment (a function object).
struct UniformPolicy {
    SegmentPolicy policy;                     ///< what every segment gets
    bool parts_in_first_segment_only = false; ///< ask for Parts 2 and 4 only in the first
                                              ///< segment, Part 3 also in the last (its size may
                                              ///< differ), 4.2.1.3; see
                                              ///< FrameParams::repeat_header_parts

    /// @param[in] index the segment, 0 to count - 1.
    /// @param[in] count the number of segments of the frame.
    /// @return the policy of that segment.
    [[nodiscard]] SegmentPolicy operator()(std::uint64_t index,
                                           std::uint64_t count) const noexcept {
        SegmentPolicy p = policy;
        if (parts_in_first_segment_only && index != 0U) {
            p.write_part2 = false;
            p.write_part4 = false;
            p.write_part3 = index + 1U == count;
        }
        return p;
    }
};

/// Where a coded segment is in the output.
struct SegmentInfo {
    std::size_t offset = 0U;        ///< of its first byte
    std::size_t bytes = 0U;         ///< its size: a whole number of code words
    std::uint32_t blocks = 0U;      ///< S, or fewer in the last segment
    bool truncated = false;         ///< SegByteLimit cut the coding short
    std::uint8_t bit_depth_dc = 1U; ///< BitDepthDC
    std::uint8_t bit_depth_ac = 0U; ///< BitDepthAC
};

/// What compress_frame did.
struct FrameSummary {
    std::uint64_t segments = 0U; ///< entries of the table
    std::size_t bytes = 0U;      ///< bytes of all the segments
};

/// The number of elements of each array of a workspace.
struct WorkspaceSizes {
    std::size_t pixels = 0U;       ///< width * height (BandEncoder only)
    std::size_t coefficients = 0U; ///< padded width * padded height
    std::size_t scratch = 0U;      ///< the DWT's line
    std::size_t segment = 0U;      ///< 64 * min(S, blocks of the image)
    std::size_t blocks = 0U;       ///< min(S, blocks of the image)
    std::size_t real = 0U;         ///< the float DWT only: padded width * padded height
    std::size_t real_work = 0U;    ///< the float DWT only
};

/// @param[in] image a valid image.
/// @param[in] segment_blocks S.
/// @return the sizes of the arrays of the workspace.
[[nodiscard]] constexpr WorkspaceSizes workspace_sizes(const ImageParams &image,
                                                       std::uint32_t segment_blocks) noexcept {
    const ImageGeometry g = image_geometry(image);
    WorkspaceSizes sizes;
    sizes.pixels = std::size_t{image.width} * image.height;
    sizes.coefficients = static_cast<std::size_t>(padded_pixel_count(g));
    sizes.scratch = dwt_scratch_size(g);
    sizes.blocks = static_cast<std::size_t>(std::min<std::uint64_t>(segment_blocks, g.block_count));
    sizes.segment = sizes.blocks * kBlockCoefficients;
    sizes.real = image.integer_dwt ? 0U : sizes.coefficients;
    sizes.real_work = image.integer_dwt ? 0U : dwt_float_work_size(g);
    return sizes;
}

/// The memory of the compressor and the decompressor, which the caller owns.
struct FrameWorkspace {
    std::span<std::int32_t> pixels;       ///< BandEncoder only
    std::span<std::int32_t> coefficients; ///< the coefficients of the frame
    std::span<std::int32_t> scratch;      ///< a line of the DWT
    std::span<std::int32_t> segment;      ///< the blocks of a segment
    std::span<BlockHistory> history;      ///< the encoder's memory, one entry per block
    std::span<DecodeBlockState> blocks;   ///< the decoder's memory, one entry per block
    std::span<std::uint8_t> unknown;      ///< the decoder's unknown bits, 64 per block
    std::span<double> real;               ///< the float DWT only
    std::span<double> real_work;          ///< the float DWT only
};

namespace internal {

/// @param[in] ws a workspace.
/// @param[in] sizes what a frame needs.
/// @param[in] decoder whether the decoder's arrays are needed too (else the encoder's).
/// @return whether the arrays are large enough.
[[nodiscard]] inline bool workspace_fits(const FrameWorkspace &ws, const WorkspaceSizes &sizes,
                                         bool decoder) noexcept {
    const bool common = ws.coefficients.size() >= sizes.coefficients &&
                        ws.scratch.size() >= sizes.scratch && ws.segment.size() >= sizes.segment &&
                        ws.real.size() >= sizes.real && ws.real_work.size() >= sizes.real_work;
    const bool for_decoder = ws.blocks.size() >= sizes.blocks && ws.unknown.size() >= sizes.segment;
    const bool for_encoder = ws.history.size() >= sizes.blocks;
    const bool kind = decoder ? for_decoder : for_encoder;
    return common && kind;
}

/// @param[in] frame the parameters of the frame.
/// @return Part 4 for the frame.
[[nodiscard]] inline HeaderPart4 part4_of(const FrameParams &frame) noexcept {
    HeaderPart4 p4;
    p4.integer_dwt = frame.image.integer_dwt;
    p4.signed_pixels = frame.image.signed_pixels;
    p4.pixel_bit_depth = frame.image.bit_depth;
    p4.image_width = frame.image.width;
    p4.transpose = false;
    p4.code_word_bytes = frame.code_word_bytes;
    p4.custom_weights = frame.image.integer_dwt && frame.custom_weights;
    if (p4.custom_weights) {
        p4.weights = frame.weights;
    }
    return p4;
}

/// @param[in] frame the parameters of the frame.
/// @return Ok when the parameters are valid; InvalidParameter when a parameter is outside its range
///         or, on a target with addresses narrower than 64 bits, when the arrays of the padded image
///         could not be addressed (more than kMaxAddressableCoefficients coefficients).
[[nodiscard]] inline Status validate_frame(const FrameParams &frame) noexcept {
    if (validate_image_params(frame.image) != Status::Ok ||
        frame.segment_blocks < kMinSegmentBlocks || frame.segment_blocks > kMaxSegmentBlocks ||
        frame.code_word_bytes < 1U || frame.code_word_bytes > kMaxCodeWordBytes) {
        return Status::InvalidParameter;
    }
    if constexpr (kNarrowAddresses) {
        if (padded_pixel_count(image_geometry(frame.image)) > kMaxAddressableCoefficients) {
            return Status::InvalidParameter;
        }
    }
    SegmentHeader header; // Part 4 and the weights, checked as the header does
    header.has_part4 = true;
    header.part4 = part4_of(frame);
    return validate_header_fields(header);
}

/// @param[in] frame the parameters of the frame.
/// @param[in] pixels the image.
/// @param[in] ws the workspace.
/// @return Ok; the frame transformed into ws.coefficients (rounded for the float DWT).
[[nodiscard]] inline Status transform_frame(const FrameParams &frame,
                                            std::span<const std::int32_t> pixels,
                                            const FrameWorkspace &ws) noexcept {
    const ArrayView<const std::int32_t> in(pixels.data(), pixels.size());
    const ArrayView<std::int32_t> coefficients(ws.coefficients.data(), ws.coefficients.size());
    const ArrayView<std::int32_t> scratch(ws.scratch.data(), ws.scratch.size());
    if (frame.image.integer_dwt) {
        return analyze_frame(frame.image, effective_weights(part4_of(frame)), in, coefficients,
                             scratch);
    }
    const ImageGeometry g = image_geometry(frame.image);
    const auto frame_pixels =
        pixels.first(std::min(pixels.size(), std::size_t{frame.image.width} * frame.image.height));
    if (!std::ranges::all_of(frame_pixels, [&frame](std::int32_t sample) {
            return is_pixel_of_image(frame.image, sample);
        })) {
        return Status::InvalidParameter;
    }
    // The image is valid, the pixels are checked and the arrays have their sizes (the caller
    // checked the workspace), so the padding and the transform cannot fail.
    const Status padded = pad_image_float(frame.image, pixels, ws.real);
    internal::assert_precondition(padded == Status::Ok);
    const Status transformed = dwt_float_forward(g, ws.real, ws.real_work);
    internal::assert_precondition(transformed == Status::Ok);
    return round_coefficients({ws.real.data(), static_cast<std::size_t>(padded_pixel_count(g))},
                              ws.coefficients);
}

/// @req 3.2.5, 4.2.3.2.1 The rows' share of a byte limit for the last segment of an image: the
/// limit times the fraction of the segment's samples that are not in padded rows (the rows are in
/// the blocks of the bottom row), rounded down to whole words and never below the header.
///
/// @param[in] limit the SegByteLimit of the segments before.
/// @param[in] g the geometry of the image.
/// @param[in] blocks the blocks of the last segment, at least 1.
/// @param[in] word the bytes of a code word, 1 to 8.
/// @param[in] header_bytes the size of the header of the last segment.
/// @return the limit of the last segment, a multiple of the word.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the limit, the blocks, the word, the header
[[nodiscard]] constexpr std::uint32_t last_segment_byte_limit(std::uint32_t limit,
                                                              const ImageGeometry &g,
                                                              std::uint32_t blocks, unsigned word,
                                                              std::size_t header_bytes) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const std::uint64_t samples = std::uint64_t{blocks} * kBlockCoefficients;
    const std::uint64_t padded =
        std::uint64_t{std::min(blocks, g.blocks_per_row)} * g.pad_rows * 8U;
    const std::uint64_t share = std::uint64_t{limit} * (samples - padded) / samples / word * word;
    const std::uint64_t least = (header_bytes + word - 1U) / word * word;
    return static_cast<std::uint32_t>(std::max(share, least));
}

/// @param[in] a a policy.
/// @param[in] b another.
/// @return whether they give Part 2 the same values.
[[nodiscard]] constexpr bool same_part2(const SegmentPolicy &a, const SegmentPolicy &b) noexcept {
    return a.seg_byte_limit == b.seg_byte_limit && a.dc_stop == b.dc_stop &&
           a.bit_plane_stop == b.bit_plane_stop && a.stage_stop == b.stage_stop &&
           a.use_fill == b.use_fill;
}

/// @req 4.2.1, 4.2.3.2.1 What a segment is coded with: its header fields and the parts that it
/// writes (those of its policy, less the ones that FrameParams::repeat_header_parts leaves out),
/// and for a last segment that is cut at its share (FrameParams::adjust_last_byte_limit) no Part 2
/// and that limit.
///
/// @param[in] frame the parameters of the frame.
/// @param[in] g the geometry of the image.
/// @param[in] part4 the Part 4 of the frame.
/// @param[in] policy the policy of the frame.
/// @param[in] s the segment, below the number of segments.
/// @param[in] chosen policy(s, count).
/// @param[in] in_force the policy whose Part 2 values the decoder has (not used for s = 0).
/// @return the parameters of the segment.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the chosen policy and the one in force
[[nodiscard]] inline SegmentParams segment_params(const FrameParams &frame, const ImageGeometry &g,
                                                  const HeaderPart4 &part4, PolicyRef policy,
                                                  std::uint64_t s, const SegmentPolicy &chosen,
                                                  const SegmentPolicy &in_force) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const std::uint64_t count = segment_count(g.block_count, frame.segment_blocks);
    const std::uint32_t blocks = blocks_in_segment(g.block_count, frame.segment_blocks, s);
    SegmentParams p;
    p.part1.start_image = s == 0U;
    p.part1.end_image = s + 1U == count;
    p.part1.segment_count = static_cast<std::uint8_t>(s % 256U);
    p.part1.pad_rows = p.part1.end_image ? static_cast<std::uint8_t>(g.pad_rows) : std::uint8_t{0};
    p.write_part2 = chosen.write_part2;
    p.write_part3 = chosen.write_part3;
    p.write_part4 = chosen.write_part4;
    p.part2.seg_byte_limit = chosen.seg_byte_limit;
    p.part2.dc_stop = chosen.dc_stop;
    p.part2.bit_plane_stop = chosen.bit_plane_stop;
    p.part2.stage_stop = chosen.stage_stop;
    p.part2.use_fill = chosen.use_fill;
    p.part3.opt_dc_select = frame.opt_dc_select;
    p.part3.opt_ac_select = frame.opt_ac_select;
    p.part4 = part4;
    if (!frame.repeat_header_parts && s > 0U) {
        p.write_part2 = chosen.write_part2 && !same_part2(chosen, in_force);
        p.write_part3 = chosen.write_part3 && blocks != frame.segment_blocks;
        p.write_part4 = false;
    }
    if (frame.adjust_last_byte_limit && p.part1.end_image && s > 0U && g.pad_rows != 0U &&
        chosen.seg_byte_limit < largest_byte_limit(frame.code_word_bytes) &&
        same_part2(chosen, policy(s - 1U, count))) {
        p.write_part2 = false; // the limit in force stays: the segment is cut at its share
        SegmentHeader header;
        header.part1 = p.part1;
        header.has_part3 = p.write_part3;
        header.has_part4 = p.write_part4;
        p.part2.seg_byte_limit = last_segment_byte_limit(
            chosen.seg_byte_limit, g, blocks, frame.code_word_bytes, header_size(header));
    }
    return p;
}

} // namespace internal

/// @req 4.1, 4.2 Compresses a frame into segments, one after the other.
///
/// @param[in] frame the parameters of the frame.
/// @param[in] pixels width * height samples by rows, each a pixel of the image.
/// @param[in] policy called as policy(index, count) for each segment. The last segment of an
/// image with padded rows gets less than its byte limit unless frame.adjust_last_byte_limit is
/// false.
/// @param[in] ws a workspace of workspace_sizes(frame.image, frame.segment_blocks).
/// @param[out] out receives the segments.
/// @param[out] table receives one entry per segment: the number of segments is
/// segment_count(blocks of the image, S).
/// @return the summary; InvalidParameter for parameters or a policy that is not valid or a
/// segment that is shorter than S and does not carry Part 3; InsufficientMemory for a workspace or
/// table that is too small; OutputOverflow when `out` is too small.
[[nodiscard]] inline std::expected<FrameSummary, Error>
compress_frame_with(const FrameParams &frame, std::span<const std::int32_t> pixels,
                    PolicyRef policy, const FrameWorkspace &ws, std::span<std::uint8_t> out,
                    std::span<SegmentInfo> table) noexcept {
    if (const Status valid = internal::validate_frame(frame); valid != Status::Ok) {
        return std::unexpected(to_error(valid));
    }
    const ImageGeometry g = image_geometry(frame.image);
    const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
    const std::uint64_t count = segment_count(g.block_count, frame.segment_blocks);
    if (!internal::workspace_fits(ws, sizes, false) || table.size() < count) {
        return std::unexpected(Error::InsufficientMemory);
    }
    if (pixels.size() < sizes.pixels) {
        return std::unexpected(Error::InsufficientMemory);
    }
    if (const Status done = internal::transform_frame(frame, pixels, ws); done != Status::Ok) {
        return std::unexpected(to_error(done));
    }
    const HeaderPart4 part4 = internal::part4_of(frame);
    std::size_t offset = 0U;
    SegmentPolicy in_force; // the Part 2 values that the decoder has from earlier segments
    for (std::uint64_t s = 0U; s < count; ++s) {
        const std::uint32_t blocks = blocks_in_segment(g.block_count, frame.segment_blocks, s);
        const SegmentBuffer segment({ws.segment.data(), ws.segment.size()}, blocks);
        const Status gathered = gather_segment(g, {ws.coefficients.data(), ws.coefficients.size()},
                                               s * frame.segment_blocks, segment);
        internal::assert_precondition(gathered == Status::Ok); // the sizes were checked above
        const SegmentPolicy chosen = policy(s, count);
        if (!chosen.write_part3 && blocks != frame.segment_blocks) {
            return std::unexpected(Error::InvalidParameter); // a decoder could not know S
        }
        const SegmentParams p =
            internal::segment_params(frame, g, part4, policy, s, chosen, in_force);
        if (s == 0U || p.write_part2) {
            in_force = chosen;
        }
        BitPacker packer({out.data() + offset, out.size() - offset});
        SegmentResult result;
        const Status coded =
            encode_segment(p, segment, {ws.history.data(), ws.history.size()}, packer, result);
        if (coded != Status::Ok) {
            return std::unexpected(to_error(coded));
        }
        if (packer.overflowed()) {
            return std::unexpected(Error::OutputOverflow);
        }
        table[static_cast<std::size_t>(s)] =
            SegmentInfo{.offset = offset,
                        .bytes = static_cast<std::size_t>(result.total_bytes),
                        .blocks = blocks,
                        .truncated = result.truncated,
                        .bit_depth_dc = static_cast<std::uint8_t>(result.bit_depth_dc),
                        .bit_depth_ac = static_cast<std::uint8_t>(result.bit_depth_ac)};
        offset += static_cast<std::size_t>(result.total_bytes);
    }
    return FrameSummary{.segments = count, .bytes = offset};
}

/// @req 4.1, 4.2 As compress_frame_with, for any function object that gives the policy of a segment
/// from its number and the number of segments (called as a const object).
///
/// @tparam Policy a SegmentPolicyFunction.
/// @param[in] frame the parameters of the frame.
/// @param[in] pixels width * height samples by rows, each a pixel of the image.
/// @param[in] policy called as policy(index, count) for each segment.
/// @param[in] ws a workspace of workspace_sizes(frame.image, frame.segment_blocks).
/// @param[out] out receives the segments.
/// @param[out] table one entry per segment.
/// @return as compress_frame_with.
template <SegmentPolicyFunction Policy>
[[nodiscard]] std::expected<FrameSummary, Error>
compress_frame(const FrameParams &frame, std::span<const std::int32_t> pixels, const Policy &policy,
               const FrameWorkspace &ws, std::span<std::uint8_t> out,
               std::span<SegmentInfo> table) noexcept {
    return compress_frame_with(frame, pixels, PolicyRef(policy), ws, out, table);
}

/// The band interface of 122.1: the rows of a band arrive in pieces and finish() gives its
/// segments, each separately addressable. The frame is transformed as a whole (frame based):
/// push_rows only collects the rows in the workspace.
class BandEncoder {
  public:
    /// @param[in] frame the parameters of the band as an image.
    /// @param[in] ws a workspace whose `pixels` array has width * height elements.
    BandEncoder(const FrameParams &frame, const FrameWorkspace &ws) noexcept
        : frame_(frame), ws_(ws) {}

    /// @param[in] rows a whole number of rows, each of `width` samples.
    /// @return nothing; InvalidParameter when the rows are not whole or more than the image has;
    /// InsufficientMemory when the workspace has no room for the image.
    [[nodiscard]] std::expected<void, Error>
    push_rows(std::span<const std::int32_t> rows) noexcept {
        const std::size_t width = frame_.image.width;
        if (rows.size() % width != 0U || rows_ + rows.size() / width > frame_.image.height) {
            return std::unexpected(Error::InvalidParameter);
        }
        if (ws_.pixels.size() < width * frame_.image.height) {
            return std::unexpected(Error::InsufficientMemory);
        }
        std::ranges::copy(rows, ws_.pixels.begin() + static_cast<std::ptrdiff_t>(rows_ * width));
        rows_ += rows.size() / width;
        return {};
    }

    /// @return the rows received so far.
    [[nodiscard]] std::size_t rows() const noexcept { return rows_; }

    /// Codes the band once all its rows have been pushed.
    ///
    /// @tparam Policy a SegmentPolicyFunction.
    /// @param[in,out] policy the policy of each segment.
    /// @param[out] out receives the segments.
    /// @param[out] table one entry per segment.
    /// @return as compress_frame; InvalidParameter when rows are missing.
    template <SegmentPolicyFunction Policy>
    [[nodiscard]] std::expected<FrameSummary, Error> finish(const Policy &policy,
                                                            std::span<std::uint8_t> out,
                                                            std::span<SegmentInfo> table) noexcept {
        if (rows_ != frame_.image.height) {
            return std::unexpected(Error::InvalidParameter);
        }
        return compress_frame(frame_, ws_.pixels, policy, ws_, out, table);
    }

  private:
    FrameParams frame_;
    FrameWorkspace ws_;
    std::size_t rows_ = 0U;
};

/// What decode_band_segment found.
struct BandSegment {
    SegmentDecodeInfo info;                     ///< the parameters in force, where it ends
    std::span<const std::int32_t> coefficients; ///< 64 per block, weighted, in the workspace
    std::span<const std::uint8_t> unknown;      ///< the unknown bits of each, in the workspace
};

/// @req 4.1 to 4.5 Decodes one segment on its own: the unit that a collection parser (122.1) calls
/// on the bytes at the start of a segment, and whose consumed bytes say where the next begins.
///
/// @param[in] in the bytes from the start of the segment on.
/// @param[in] known the values of the parts that its header omits.
/// @param[in] ws a workspace with room for the segment (segment, blocks and unknown arrays).
/// @return the segment; TruncatedData when the header is not whole; InvalidCodedData, also when,
/// with the integer DWT, a coefficient is one that no image of the depth and sign in force gives;
/// and InsufficientMemory when the workspace is too small for the S that the header declares.
[[nodiscard]] inline std::expected<BandSegment, Error>
decode_band_segment(std::span<const std::uint8_t> in, const KnownParts &known,
                    const FrameWorkspace &ws) noexcept {
    const ArrayView<const std::uint8_t> bytes(in.data(), in.size());
    SegmentSetup setup;
    if (const Status s = setup_segment(bytes, UINT64_MAX, known, setup); s != Status::Ok) {
        return std::unexpected(to_error(s));
    }
    const std::uint32_t blocks = setup.part3.segment_blocks;
    if (ws.segment.size() < segment_buffer_size(blocks) || ws.blocks.size() < blocks ||
        ws.unknown.size() < segment_buffer_size(blocks)) {
        return std::unexpected(Error::InsufficientMemory);
    }
    const SegmentBuffer segment({ws.segment.data(), ws.segment.size()}, blocks);
    BandSegment result;
    const Status status =
        decode_segment(bytes, UINT64_MAX, known, segment, {ws.unknown.data(), ws.unknown.size()},
                       {ws.blocks.data(), ws.blocks.size()}, result.info);
    if (status != Status::Ok) {
        return std::unexpected(to_error(status));
    }
    result.coefficients = ws.segment.first(segment_buffer_size(blocks));
    result.unknown = ws.unknown.first(segment_buffer_size(blocks));
    const HeaderPart4 &p4 = result.info.setup.part4;
    if (p4.integer_dwt) { // what an image of this depth and sign can give (3.2.1, 3.7, 3.9)
        const Status values = internal::check_values(
            {result.coefficients.data(), result.coefficients.size()},
            {result.unknown.data(), result.unknown.size()}, {ws.blocks.data(), blocks}, result.info,
            integer_dwt_bounds(p4.pixel_bit_depth, p4.signed_pixels, effective_weights(p4)));
        if (values != Status::Ok) {
            return std::unexpected(to_error(values));
        }
    }
    return result;
}

/// What decompress_frame found.
struct DecodeSummary {
    std::uint64_t segments = 0U; ///< segments decoded
    std::size_t bytes = 0U;      ///< bytes of them (their consumed bytes)
    std::uint64_t blocks = 0U;   ///< blocks decoded, of the image's block_count
    bool complete = false;       ///< every block of the image was decoded and no segment ended
                                 ///< before its coded data (the fill after it may be missing)
    bool exact = false;          ///< every bit of every coefficient was known
    bool transposed = false;     ///< TransposeImg 1 (4.2.5.2.7): the image given is the transpose
                                 ///< of the coded one, `height` samples a row and `width` rows
};

/// @param[in] frame the parameters of the frame (S, the options and the word length are the
/// values known for the parts that a header omits).
/// @param[in] policy the policy that the first segment used, for the parts that it omits.
/// @return the values to tell a decoder for the parts that headers omit (4.2.1.3).
[[nodiscard]] inline KnownParts known_parts_of(const FrameParams &frame,
                                               const SegmentPolicy &policy) noexcept {
    KnownParts known;
    known.part2.seg_byte_limit = policy.seg_byte_limit;
    known.part2.dc_stop = policy.dc_stop;
    known.part2.bit_plane_stop = policy.bit_plane_stop;
    known.part2.stage_stop = policy.stage_stop;
    known.part2.use_fill = policy.use_fill;
    known.part3.segment_blocks = frame.segment_blocks;
    known.part3.opt_dc_select = frame.opt_dc_select;
    known.part3.opt_ac_select = frame.opt_ac_select;
    known.part4 = internal::part4_of(frame);
    return known;
}

namespace internal {

/// Puts the coefficients of a decoded segment into the frame, reconstructed and without weights.
///
/// @param[in] image the image.
/// @param[in] weights the weights in force.
/// @param[in] segment the decoded segment.
/// @param[in] first_block the number of its first block.
/// @param[in] mode the reconstruction.
/// @param[in] ws the workspace.
inline void place_segment(const ImageParams &image, const SubbandWeights &weights,
                          const BandSegment &segment, std::uint64_t first_block,
                          Reconstruction mode, const FrameWorkspace &ws) noexcept {
    const ImageGeometry g = image_geometry(image);
    const auto shifts = block_bit_shifts(weights);
    const std::uint32_t blocks = segment.info.setup.part3.segment_blocks;
    for (std::uint32_t m = 0U; m < blocks; ++m) {
        const auto row = static_cast<std::uint32_t>((first_block + m) / g.blocks_per_row);
        const auto column = static_cast<std::uint32_t>((first_block + m) % g.blocks_per_row);
        for (unsigned i = 0U; i < kBlockCoefficients; ++i) {
            const std::size_t at = block_coefficient_index(g, i, row, column);
            const std::int32_t value =
                segment.coefficients[std::size_t{m} * kBlockCoefficients + i];
            const unsigned unknown = segment.unknown[std::size_t{m} * kBlockCoefficients + i];
            if (image.integer_dwt) {
                const std::int64_t r =
                    i == 0U ? reconstruct_dc_integer(value, unknown, shifts[i], mode)
                            : reconstruct_ac_integer(value, unknown, shifts[i], mode);
                ws.coefficients[at] = static_cast<std::int32_t>(r);
            } else {
                ws.real[at] = i == 0U ? reconstruct_dc_float(value, unknown, mode)
                                      : reconstruct_ac_float(value, unknown, mode);
            }
        }
    }
}

} // namespace internal

/// @param[in] frame the parameters of a frame.
/// @return nothing when the parameters are valid (size, depth, S, word length, weights);
/// InvalidParameter otherwise.
[[nodiscard]] inline std::expected<void, Error>
validate_frame_params(const FrameParams &frame) noexcept {
    if (const Status valid = internal::validate_frame(frame); valid != Status::Ok) {
        return std::unexpected(to_error(valid));
    }
    return {};
}

/// What BandDecoder::accept_segment found.
struct BandSegmentRead {
    std::size_t consumed_bytes = 0U; ///< where the next segment starts, from the start of the input
    bool data_ended = false;         ///< the bytes ended inside the segment's data
    SegmentHeader header;            ///< the header as read: only the parts that are present
};

/// What the PixelBitDepth of a header may be.
enum class HeaderBitDepth : std::uint8_t {
    Image,       ///< the depth of the image
    AtMostImage, ///< any depth up to that of the image, which is then the largest that the DWT
                 ///< takes (122.1 5.3.2 e 1: the header may say less)
};

/// The per-band decoder (DERIVED from the compressor): the segments of one band
/// arrive one at a time, not necessarily from one piece of memory (in a collection stream of 122.1
/// the segments of a band are far apart), and the band is finished once. decompress_frame is this
/// decoder over one piece of memory.
///
/// The segments of a band are those of an image from its first one on: StartImgFlag and
/// SegmentCount are checked (4.2.2.2.1, 4.2.2.2.3), EndImgFlag is set in the segment that completes
/// the image and in no other (4.2.2.2.2), Part 4 does not change (table 4-3), and a part that a
/// header omits has the values of the latest header that carried it (4.2.3.2.1 b).
///
/// Use: begin(), then accept_segment() for each segment in order (stop at the first error, or when
/// every block has arrived or the data ended), then finish() once. summary() can be read at any
/// time. An object is idle after construction; it keeps views of the workspace and of nothing else,
/// so the workspace must outlive it.
class BandDecoder {
  public:
    /// An idle decoder: begin() must be called before anything else.
    BandDecoder() noexcept = default;

    /// Starts a band: validates the parameters, takes the workspace and clears the coefficients.
    ///
    /// @param[in] frame the parameters of the band (image, S, options, word length and weights for
    /// the parts that a header omits); a header that carries Part 4 must agree with the image.
    /// @param[in] first the policy of the first segment, for the parts that its header omits.
    /// @param[in] mode how coefficients with unknown bits are reconstructed (informative).
    /// @param[in,out] ws a workspace for the decoder, of workspace_sizes(frame.image, S) elements;
    /// its `coefficients` (and `real`) are the frame of this band, the other arrays may be shared
    /// by bands that are decoded one segment at a time.
    /// @param[in] depths the PixelBitDepth values that a header may carry.
    /// @param[in] transposed the TransposeImg of a first header that omits Part 4.
    /// @return nothing; InvalidParameter when the frame is not valid; InsufficientMemory when the
    /// workspace is too small.
    [[nodiscard]] std::expected<void, Error> begin(const FrameParams &frame,
                                                   const SegmentPolicy &first, Reconstruction mode,
                                                   const FrameWorkspace &ws,
                                                   HeaderBitDepth depths = HeaderBitDepth::Image,
                                                   bool transposed = false) noexcept {
        if (const auto valid = validate_frame_params(frame); !valid) {
            return valid;
        }
        const WorkspaceSizes sizes = workspace_sizes(frame.image, frame.segment_blocks);
        if (!internal::workspace_fits(ws, sizes, true)) {
            return std::unexpected(Error::InsufficientMemory);
        }
        frame_ = frame;
        ws_ = ws;
        mode_ = mode;
        sizes_ = sizes;
        geometry_ = image_geometry(frame.image);
        known_ = known_parts_of(frame, first);
        known_.part4.transpose = transposed;
        summary_ = DecodeSummary{};
        summary_.exact = true;
        depths_ = depths;
        has_part4_ = false;
        data_ended_ = false;
        started_ = true;
        std::fill_n(ws.coefficients.begin(), sizes.coefficients, 0);
        std::fill_n(ws.real.begin(), sizes.real, 0.0);
        return {};
    }

    /// Says the methods of code option selection that a header outside this band has fixed for it
    /// (the other bands of an image of 122.1, 5.3.2 b and c): the segments without Part 3 are held
    /// to them. Without effect once a header of this band has carried Part 3. Precondition: begun.
    ///
    /// @param[in] opt_dc_select OptDCSelect.
    /// @param[in] opt_ac_select OptACSelect.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): DC, then AC, as in Part 3
    void know_selection(bool opt_dc_select, bool opt_ac_select) noexcept {
        internal::assert_precondition(started_);
        if (!known_.selection_known) {
            known_.part3.opt_dc_select = opt_dc_select;
            known_.part3.opt_ac_select = opt_ac_select;
            known_.selection_known = true;
        }
    }

    /// Decodes the segment at the start of `in` and puts its coefficients into the frame.
    /// Precondition: begun, not finished, and the data has not ended in an earlier segment.
    ///
    /// @param[in] in the bytes from the start of the segment on.
    /// @param[in] expected_blocks the blocks that the segment must have (S, or 4.1 for the last
    /// segment; at most the blocks of the workspace), or 0 for any number that the image still has.
    /// @return where the segment ends (the bytes it takes, which may exceed in.size() for a
    /// segment that was cut) and whether the data ended inside it; TruncatedData when the bytes
    /// end inside its header; InvalidCodedData when the segment has other blocks than expected or
    /// more than the image has left, contradicts the image (width, depth, sign, DWT type) or the
    /// Part 4 of an earlier segment, is not the segment that follows (StartImgFlag, SegmentCount),
    /// ends the image where it does not end or does not end it where it does (EndImgFlg,
    /// PadRows), or is a stream that no compressor can produce; InsufficientMemory when
    /// expected_blocks is 0 and the header declares more blocks than the workspace holds. The
    /// decoder is unchanged after an error.
    [[nodiscard]] std::expected<BandSegmentRead, Error>
    accept_segment(std::span<const std::uint8_t> in, std::uint32_t expected_blocks) noexcept {
        internal::assert_precondition(started_);
        internal::assert_precondition(!data_ended_);
        internal::assert_in_range(expected_blocks, 0U, sizes_.blocks);
        const auto decoded = decode_band_segment(in, known_, ws_);
        if (!decoded) {
            // With a block count that the caller expects, a header that asks for more than the
            // workspace holds is a stream that no compressor of these parameters wrote.
            const bool more_than_expected =
                expected_blocks != 0U && decoded.error() == Error::InsufficientMemory;
            return std::unexpected(more_than_expected ? Error::InvalidCodedData : decoded.error());
        }
        const SegmentSetup &setup = decoded->info.setup;
        const std::uint32_t blocks = setup.part3.segment_blocks;
        if (expected_blocks != 0U && blocks != expected_blocks) {
            return std::unexpected(Error::InvalidCodedData);
        }
        if (blocks > geometry_.block_count - summary_.blocks) {
            return std::unexpected(Error::InvalidCodedData); // more blocks than the image has
        }
        const HeaderPart4 &p4 = setup.part4;
        const bool depth_agrees = depths_ == HeaderBitDepth::Image
                                      ? p4.pixel_bit_depth == frame_.image.bit_depth
                                      : p4.pixel_bit_depth <= frame_.image.bit_depth;
        if (setup.header.has_part4 && (p4.image_width != frame_.image.width || !depth_agrees ||
                                       p4.signed_pixels != frame_.image.signed_pixels ||
                                       p4.integer_dwt != frame_.image.integer_dwt)) {
            return std::unexpected(Error::InvalidCodedData); // contradicts the image
        }
        if ((setup.header.has_part4 && has_part4_ && !same_part4(p4, part4_)) ||
            (summary_.segments > 0U && p4.transpose != known_.part4.transpose)) {
            return std::unexpected(Error::InvalidCodedData); // fixed for an image
        }
        const HeaderPart1 &p1 = setup.header.part1;
        if (p1.start_image != (summary_.segments == 0U) ||
            p1.segment_count != static_cast<std::uint8_t>(summary_.segments % 256U)) {
            return std::unexpected(Error::InvalidCodedData);
        }
        const bool last = summary_.blocks + blocks == geometry_.block_count;
        if (p1.end_image != last || (last && p1.pad_rows != geometry_.pad_rows)) {
            return std::unexpected(Error::InvalidCodedData);
        }
        internal::place_segment(frame_.image, effective_weights(setup.part4), *decoded,
                                summary_.blocks, mode_, ws_);
        for (const std::uint8_t bits : decoded->unknown) {
            summary_.exact = summary_.exact && bits == 0U;
        }
        summary_.blocks += blocks;
        ++summary_.segments;
        // What the latest header that carried a part said persists (4.2.1.3, 4.2.3.2.1 b).
        known_.part2 = setup.part2;
        known_.part3 = setup.part3;
        known_.part4 = setup.part4;
        known_.selection_known = setup.selection_known;
        if (setup.header.has_part4) {
            part4_ = setup.part4;
            has_part4_ = true;
        }
        BandSegmentRead read;
        read.consumed_bytes = static_cast<std::size_t>(decoded->info.consumed_bytes);
        read.data_ended = decoded->info.end == SegmentEnd::DataEnded;
        // A last segment that the compressor cut at its rows' share of the limit in force, without
        // saying so (FrameParams::adjust_last_byte_limit): the input ends there, and it is whole.
        if (frame_.adjust_last_byte_limit && last && summary_.segments > 1U &&
            geometry_.pad_rows != 0U && !setup.header.has_part2 &&
            setup.part2.seg_byte_limit < largest_byte_limit(setup.part4.code_word_bytes) &&
            in.size() == internal::last_segment_byte_limit(setup.part2.seg_byte_limit, geometry_,
                                                           blocks, setup.part4.code_word_bytes,
                                                           setup.header_bytes)) {
            read.consumed_bytes = in.size();
            read.data_ended = false;
        }
        read.header = setup.header;
        data_ended_ = read.data_ended;
        summary_.bytes += std::min(read.consumed_bytes, in.size());
        return read;
    }

    /// @return what has been accepted so far: segments, bytes (each segment's consumed bytes, cut
    /// at the end of its input), blocks, `complete` (every block of the image arrived and the data
    /// did not end) and `exact` (complete, and every bit of every coefficient known).
    [[nodiscard]] DecodeSummary summary() const noexcept {
        DecodeSummary now = summary_;
        now.complete = summary_.blocks == geometry_.block_count && !data_ended_;
        now.exact = summary_.exact && now.complete;
        now.transposed = known_.part4.transpose;
        return now;
    }

    /// The inverse transform of the coefficients, the padding discarded, the image transposed when
    /// TransposeImg is 1, and the pixels clipped to the range of the depth (a lossy decoding can
    /// leave it). The blocks that did not arrive are zero. Precondition: begun, not finished (the
    /// coefficients of the workspace are consumed).
    ///
    /// @param[out] image width * height samples (at least that many) by rows: `height` rows of
    /// `width`, or, when the summary says transposed, `width` rows of `height`.
    /// @return the summary, as summary(); InvalidCodedData when the decoding is exact with the
    /// integer DWT and the transform does not give a padded image (3.2.1, 3.2.5): no image codes
    /// to these coefficients. `image` is unspecified then.
    [[nodiscard]] std::expected<DecodeSummary, Error>
    finish(std::span<std::int32_t> image) noexcept {
        internal::assert_precondition(started_);
        internal::assert_precondition(image.size() >= sizes_.pixels);
        const ArrayView<std::int32_t> coefficients(ws_.coefficients.data(),
                                                   ws_.coefficients.size());
        if (frame_.image.integer_dwt) {
            const Status inverse =
                dwt2d_inverse(geometry_, coefficients, {ws_.scratch.data(), ws_.scratch.size()});
            internal::assert_precondition(inverse == Status::Ok); // the sizes were checked in begin
            ImageParams coded = frame_.image; // with the depth that the headers declare
            coded.bit_depth = has_part4_ ? part4_.pixel_bit_depth : coded.bit_depth;
            if (summary().exact &&
                !is_padded_image(coded, ArrayView<const std::int32_t>(coefficients.data(),
                                                                      coefficients.size()))) {
                started_ = false;
                return std::unexpected(Error::InvalidCodedData);
            }
        } else {
            const Status inverse = dwt_float_inverse(geometry_, ws_.real, ws_.real_work);
            internal::assert_precondition(inverse == Status::Ok);
            for (std::size_t i = 0U; i < sizes_.coefficients; ++i) {
                const double v = std::clamp(round_to_nearest(ws_.real[i], kFloatTieRule),
                                            -2147483648.0, 2147483647.0);
                ws_.coefficients[i] = static_cast<std::int32_t>(v);
            }
        }
        const ArrayView<const std::int32_t> padded(coefficients.data(), coefficients.size());
        const ArrayView<std::int32_t> out(image.data(), image.size());
        const Status unpadded = summary().transposed
                                    ? unpad_image_transposed(frame_.image, padded, out)
                                    : unpad_image(frame_.image, padded, out);
        internal::assert_precondition(unpadded == Status::Ok);
        const std::int64_t half = power_of_two(frame_.image.bit_depth - 1U);
        const std::int64_t low = frame_.image.signed_pixels ? -half : 0;
        const std::int64_t high = frame_.image.signed_pixels ? half - 1 : 2 * half - 1;
        for (std::int32_t &sample : image.first(sizes_.pixels)) {
            sample = static_cast<std::int32_t>(std::clamp<std::int64_t>(sample, low, high));
        }
        started_ = false;
        return summary();
    }

  private:
    /// @param[in] a a Part 4 that agrees with the image.
    /// @param[in] b another one.
    /// @return whether they say the same. The DWT type, the sign and the width are not compared:
    /// each Part 4 was checked against those of the image when its segment was accepted.
    [[nodiscard]] static bool same_part4(const HeaderPart4 &a, const HeaderPart4 &b) noexcept {
        return a.pixel_bit_depth == b.pixel_bit_depth && a.transpose == b.transpose &&
               a.code_word_bytes == b.code_word_bytes && a.custom_weights == b.custom_weights &&
               a.weights.exponent == b.weights.exponent;
    }

    FrameParams frame_;
    FrameWorkspace ws_;
    Reconstruction mode_ = Reconstruction::Informative;
    WorkspaceSizes sizes_;
    ImageGeometry geometry_;
    KnownParts known_;
    HeaderPart4 part4_; ///< of the latest header that carried Part 4
    HeaderBitDepth depths_ = HeaderBitDepth::Image;
    DecodeSummary summary_;
    bool has_part4_ = false;
    bool data_ended_ = false;
    bool started_ = false;
};

namespace internal {

/// @req 4.2.2.2 Whether bytes, perhaps fewer than a header, can be the start of the header of a
/// segment: StartImgFlag, the bits of SegmentCount that are there and, when Part 1A is whole, its
/// reserved bit.
///
/// @param[in] in the bytes, at least one.
/// @param[in] start_image the StartImgFlag that the segment must have.
/// @param[in] segment_count its SegmentCount.
/// @return whether they can.
[[nodiscard]] inline bool can_start_segment(std::span<const std::uint8_t> in, bool start_image,
                                            unsigned segment_count) noexcept {
    const unsigned first = in[0];
    if (((first >> 7U) != 0U) != start_image) {
        return false;
    }
    if (in.size() == 1U) {
        return (first & 0x3FU) == (segment_count >> 2U);
    }
    const unsigned count = ((first & 0x3FU) << 2U) | (unsigned{in[1]} >> 6U);
    return count == segment_count && (in.size() < 3U || (unsigned{in[2]} & 0x08U) == 0U);
}

/// Whether what follows the last segment of an image can be the next image: nothing else is
/// part of a stream (4.1: a new frame starts with a new segment).
///
/// @param[in] in the bytes after the last segment, at least one.
/// @return whether they start a first segment: its header, or as much of it as there is.
[[nodiscard]] inline bool can_start_image(std::span<const std::uint8_t> in) noexcept {
    SegmentHeader header;
    std::size_t size = 0U;
    return can_start_segment(in, true, 0U) &&
           read_segment_header({in.data(), in.size()}, header, size) != Status::InvalidCodedData;
}

} // namespace internal

/// @req 3.2.6, 3.4, 3.6, 3.8, 4.1 to 4.5, 4.2.5.2.7 Decompresses a frame: the segments one after
/// the other, the reconstruction of the coefficients, the inverse DWT, and the pixels clipped to
/// the range of the depth (a lossy decoding can leave it). It is a BandDecoder over one piece of
/// memory.
///
/// A stream that ends before its coded data does gives the blocks that were decoded (the others are
/// zero) and complete == false; a segment that was cut gives the bits it has. A stream that lacks
/// only fill bits of its last segment (4.2.3.2.5) is complete. What follows the last segment of the
/// image is not decoded: it must start another image (DecodeSummary::bytes says where).
///
/// @param[in] frame the parameters of the frame: image, S, options, word length and weights for
/// the parts that a header omits; a header that carries Part 4 must agree with the image.
/// @param[in] first the policy of the first segment, for the parts that its header omits.
/// @param[in] in the segments.
/// @param[in] mode how coefficients with unknown bits are reconstructed (informative).
/// @param[in] ws a workspace for the decoder, of workspace_sizes(frame.image, S) elements.
/// @param[out] image width * height samples by rows; transposed when the summary says so (see
/// BandDecoder::finish).
/// @param[in] transposed the TransposeImg of a first header that omits Part 4.
/// @return the summary; InvalidParameter; InsufficientMemory; TruncatedData when the first header
/// is not whole; InvalidCodedData for a header or data that no compressor can produce or that
/// contradicts the image (width, depth, sign, DWT type, more blocks than the image has, PadRows),
/// for bytes after the image that do not start another one, and as BandDecoder says.
[[nodiscard]] inline std::expected<DecodeSummary, Error>
decompress_frame(const FrameParams &frame, const SegmentPolicy &first,
                 std::span<const std::uint8_t> in, Reconstruction mode, const FrameWorkspace &ws,
                 std::span<std::int32_t> image, bool transposed = false) noexcept {
    BandDecoder decoder;
    if (const auto began = decoder.begin(frame, first, mode, ws, HeaderBitDepth::Image, transposed);
        !began) {
        return std::unexpected(began.error());
    }
    if (image.size() < workspace_sizes(frame.image, frame.segment_blocks).pixels) {
        return std::unexpected(Error::InsufficientMemory);
    }
    const std::uint64_t block_count = image_geometry(frame.image).block_count;
    std::size_t position = 0U;
    while (decoder.summary().blocks < block_count && position < in.size()) {
        const auto read = decoder.accept_segment(in.subspan(position), 0U);
        if (!read && read.error() == Error::TruncatedData && decoder.summary().segments > 0U &&
            internal::can_start_segment(in.subspan(position), false,
                                        static_cast<unsigned>(decoder.summary().segments % 256U))) {
            break; // the stream ends inside the header of a later segment: it ends there
        }
        if (!read) {
            const bool garbage =
                read.error() == Error::TruncatedData && decoder.summary().segments > 0U;
            return std::unexpected(garbage ? Error::InvalidCodedData : read.error());
        }
        position += read->consumed_bytes;
        if (read->data_ended) {
            break;
        }
    }
    if (decoder.summary().blocks == block_count && position < in.size() &&
        !internal::can_start_image(in.subspan(position))) {
        return std::unexpected(Error::InvalidCodedData);
    }
    return decoder.finish(image);
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CCSDS122_HPP
