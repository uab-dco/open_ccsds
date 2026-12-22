// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_BAND_CODER_HPP
#define CCSDS122X1B1_BAND_CODER_HPP

// Library (C++23). The one place of CCSDS 122.1 that knows the 2D coder of CCSDS 122.0-B-2.
//
// This is the one header of this library that includes another standard: it includes the public
// header of ccsds122x0b2, and nothing else of 122.1 does. 5.3.1.1
// says that each band of T-down is coded as an independent image by the 2D coder of reference [1],
// so the pair is one product. Everything the cube coder needs from 122.0 goes through the
// functions below: the parameters that 5.3.2 fixes, one band to coded segments (compress_frame),
// one coded segment to coefficients with the bytes it takes (decode_band_segment), and the
// inverse DWT of a band whose segments came from several collections.
//
// For the last two the public interface of 122.0 offers ccsds122::BandDecoder (begin,
// accept_segment for each segment as it arrives, finish), which decompress_frame itself is built
// on. This header holds one per band; nothing here uses a name that 122.0 keeps internal.

#include <ccsds122x0b2/ccsds122.hpp>
#include <ccsds122x1b1/core/contracts.hpp>
#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/sample_types.hpp>
#include <ccsds122x1b1/cube_error.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

/// What is chosen for the 2D coder of every band (5.3.2 b, c, d, i and the policy of the
/// segments). S', W and the image size come from the CubeParams.
struct BandCoding {
    bool integer_dwt = true;     ///< 5.3.2 d): the integer DWT (3.3.2) or the float DWT (3.3.1)
    bool opt_dc_select = false;  ///< 5.3.2 b): OptDCSelect, the same for all bands
    bool opt_ac_select = false;  ///< 5.3.2 c): OptACSelect
    bool custom_weights = false; ///< 5.3.2 i): custom weights (integer DWT only), the same for all
    ccsds122::SubbandWeights weights; ///< the exponents of the custom weights
    /// What every segment gets: SegByteLimit, stops, UseFill, and which header parts it writes.
    ccsds122::SegmentPolicy policy;
    /// Parts 2 and 4 in the first segment of each band only, Part 3 also in the last (4.2.1.3);
    /// else every segment carries the parts that `policy` says.
    bool parts_in_first_segment_only = false;
    /// How a decoder reconstructs coefficients of which only some bits arrived (informative).
    ccsds122::Reconstruction reconstruction = ccsds122::Reconstruction::Informative;
};

/// @param[in] word_size W, 1 to 8.
/// @return the coding of lossless bands: the integer DWT, standard weights, no stop, no limit, no
/// fill, every header part in every segment (a segment is then decodable alone).
[[nodiscard]] constexpr BandCoding lossless_band_coding(unsigned word_size) noexcept {
    BandCoding coding;
    coding.policy = ccsds122::lossless_policy(word_size);
    return coding;
}

/// @req 5.3.2 e) SignedPixels is 0 only for the identity transform of an unsigned input; every
/// other band of T-down can be negative.
/// @param[in] params the parameters.
/// @return whether the 2D coder gets signed pixels.
[[nodiscard]] constexpr bool band_is_signed(const CubeParams &params) noexcept {
    return params.transform != SpectralTransform::Identity || params.is_signed;
}

/// @req 5.3.2 e) 1), 2) The pixel bit depth R of the 2D coder is the largest that table 3-1 of
/// reference [1] allows (the recommendation of e 2).
/// @param[in] params the parameters.
/// @param[in] coding the band coding.
/// @return R.
[[nodiscard]] constexpr unsigned band_bit_depth(const CubeParams &params,
                                                const BandCoding &coding) noexcept {
    return ccsds122::max_pixel_bit_depth(coding.integer_dwt, band_is_signed(params));
}

/// The range of the samples of a band of T-down.
struct BandRange {
    std::int64_t low = 0;  ///< the smallest sample
    std::int64_t high = 0; ///< the largest sample
};

/// @param[in] params the parameters.
/// @param[in] coding the band coding.
/// @return the samples that a band of R bits holds (equations 9 and 10 with R).
[[nodiscard]] constexpr BandRange band_range(const CubeParams &params,
                                             const BandCoding &coding) noexcept {
    const std::int64_t half = power_of_two(band_bit_depth(params, coding) - 1U);
    if (band_is_signed(params)) {
        return BandRange{.low = -half, .high = half - 1};
    }
    return BandRange{.low = 0, .high = (2 * half) - 1};
}

/// @req 5.3.2 The parameters of the 2D coder that the standard fixes: ImageWidth = NX,
/// TransposeImg = 0 (part4_of), CodeWordLength = W, S = S'.
/// @param[in] params the parameters.
/// @param[in] coding the band coding.
/// @return the parameters of each band as a frame of 122.0.
[[nodiscard]] inline ccsds122::FrameParams band_frame(const CubeParams &params,
                                                      const BandCoding &coding) noexcept {
    ccsds122::FrameParams frame;
    frame.image.width = params.width;
    frame.image.height = params.height;
    frame.image.bit_depth = band_bit_depth(params, coding);
    frame.image.signed_pixels = band_is_signed(params);
    frame.image.integer_dwt = coding.integer_dwt;
    frame.segment_blocks = params.blocks_per_segment;
    frame.opt_dc_select = coding.opt_dc_select;
    frame.opt_ac_select = coding.opt_ac_select;
    frame.code_word_bytes = static_cast<std::uint8_t>(params.word_size);
    frame.custom_weights = coding.custom_weights;
    frame.weights = coding.weights;
    // The segments of the bands follow each other in a collection, so that each must end where its
    // header says: the last one keeps the limit in force (122.0 takes it out by default).
    frame.adjust_last_byte_limit = false;
    frame.repeat_header_parts = true; // the parts are those of BandCoding's policy
    return frame;
}

/// @param[in] frame the parameters of a band.
/// @return Ok when 122.0 accepts them (size, depth, S, W, weights), else InvalidParameter.
[[nodiscard]] inline Status validate_band_frame(const ccsds122::FrameParams &frame) noexcept {
    return ccsds122::validate_frame_params(frame).has_value() ? Status::Ok
                                                              : Status::InvalidParameter;
}

/// @param[in] error an error of 122.0.
/// @return the error of this library.
[[nodiscard]] constexpr Error from_band_error(ccsds122::Error error) noexcept {
    switch (error) {
    case ccsds122::Error::InsufficientMemory:
        return Error::InsufficientMemory;
    case ccsds122::Error::OutputOverflow:
        return Error::OutputOverflow;
    case ccsds122::Error::InvalidCodedData:
        return Error::InvalidCodedData;
    case ccsds122::Error::TruncatedData:
        return Error::TruncatedData;
    default: // InvalidParameter
        break;
    }
    return Error::InvalidParameter;
}

/// @req 5.3.1.1 Codes one band of T-down as an independent image.
/// @param[in] frame the parameters of the band (band_frame).
/// @param[in] coding the band coding.
/// @param[in] pixels width x height samples by rows, each in band_range().
/// @param[in] workspace the workspace of the encoder (sizes of ccsds122::workspace_sizes).
/// @param[out] out receives the coded segments one after the other.
/// @param[out] table one entry per segment, offsets relative to the start of `out`.
/// @return the summary of 122.0, or the error that maps to it.
[[nodiscard]] inline std::expected<ccsds122::FrameSummary, Error>
encode_band(const ccsds122::FrameParams &frame, const BandCoding &coding,
            std::span<const std::int32_t> pixels, const ccsds122::FrameWorkspace &workspace,
            std::span<std::uint8_t> out, std::span<ccsds122::SegmentInfo> table) noexcept {
    const ccsds122::UniformPolicy policy{
        .policy = coding.policy, .parts_in_first_segment_only = coding.parts_in_first_segment_only};
    const auto done = ccsds122::compress_frame(frame, pixels, policy, workspace, out, table);
    if (!done) {
        return std::unexpected(from_band_error(done.error()));
    }
    return *done;
}

/// What a decoder keeps about one band while the segments of its collections arrive: the per-band
/// decoder of 122.0, which owns the values of the parts that a header omits, the blocks decoded so
/// far and a view of the band's workspace.
struct BandState {
    ccsds122::BandDecoder decoder; ///< begun by start_band_state
};

/// What decoding one coded segment found.
using BandSegmentRead = ccsds122::BandSegmentRead;

/// @param[in] frame the parameters of the band; valid (validate_band_frame).
/// @param[in] coding the band coding.
/// @param[in] workspace the workspace of this band: its `coefficients` (and `real`) are the frame
/// of the band, the other arrays are shared; large enough for the band (ccsds122::workspace_sizes)
/// and it must outlive the state.
/// @param[out] state receives the state before the first segment: the parts that the first header
/// omits are the policy's (decompress_frame does the same) and the coefficients are zero.
inline void start_band_state(const ccsds122::FrameParams &frame, const BandCoding &coding,
                             const ccsds122::FrameWorkspace &workspace, BandState &state) noexcept {
    const auto began = state.decoder.begin(frame, coding.policy, coding.reconstruction, workspace,
                                           ccsds122::HeaderBitDepth::AtMostImage); // 5.3.2 e 1
    internal::assert_precondition(began.has_value());
}

/// @req 5.3.3 Decodes the coded segment at the start of `in` into the coefficients of a band.
/// @param[in] expected_blocks the blocks that the segment must have (S', or equation 94), at most
/// those of the band's workspace.
/// @param[in] in the bytes from the start of the segment on.
/// @param[in,out] state the band's state (start_band_state).
/// @return where the segment ends and its header; TruncatedData when the bytes end inside its
/// header; InvalidCodedData when the segment contradicts the parameters, has not the blocks
/// expected, is not the one that follows in its band, or is one that no compressor can produce.
[[nodiscard]] inline std::expected<BandSegmentRead, Error>
decode_band_part(std::uint32_t expected_blocks, std::span<const std::uint8_t> in,
                 BandState &state) noexcept {
    const auto read = state.decoder.accept_segment(in, expected_blocks);
    if (!read) {
        return std::unexpected(from_band_error(read.error()));
    }
    return *read;
}

/// The inverse DWT of a band whose coefficients are in its workspace, the padding dropped and the
/// pixels clipped to the range of the depth of the 2D coder.
///
/// @param[in,out] state the band's state; its coefficients are consumed.
/// @param[out] image width x height samples.
/// @return nothing; InvalidCodedData when the coefficients of an exact decoding with the integer
/// DWT are those of no image (ccsds122::BandDecoder::finish), or a header had TransposeImg 1
/// (5.3.2 g).
[[nodiscard]] inline std::expected<void, Error>
finish_band(BandState &state, std::span<std::int32_t> image) noexcept {
    const auto done = state.decoder.finish(image);
    if (!done) {
        return std::unexpected(from_band_error(done.error()));
    }
    if (done->transposed) {
        return std::unexpected(Error::InvalidCodedData);
    }
    return {};
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_BAND_CODER_HPP
