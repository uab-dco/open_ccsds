// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CUBE_DECODER_HPP
#define CCSDS122X1B1_CUBE_DECODER_HPP

// Library (C++23). The cube decoder, with the whole cube in memory (DERIVED from the compressor).
// It parses the collections one after the other: the header
// (collection_io.hpp), then for each band
// its R coded segments, each decoded by the 2D decoder where the previous one ended
// (band_coder.hpp). When the compressed image is read, each band gets its inverse DWT and the
// inverse spectral transform gives back the cube (spectral_stage.hpp).
//
// Partial and damaged images. A header that no compressor of the parameters could write, or a
// segment that contradicts them, is an error, as is anything else that no compressor can produce
// and the decoder can tell. Bytes that end inside a collection (in a header
// or in the data of a segment) are not: what is there is decoded, the missing blocks are zero, the
// POT is inverted for the regions whose collection header was read (the rows of the others are
// zero), and the summary says that the image is not complete.
//
// The AAT has no inverse (4.6.3.4): the decoder returns the bands of T-down as the 2D decoder
// gives them (the downshift is not undone) and the matrices, vectors and Psi of every region in
// the AatOutput.

#include <ccsds122x1b1/band_coder.hpp>
#include <ccsds122x1b1/collection_io.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/cube_coding.hpp>
#include <ccsds122x1b1/spectral_stage.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

/// What decode_cube found.
struct DecodeSummary {
    std::size_t bytes = 0;         ///< the bytes of the collections that were read (and the part of
                                   ///< the last one that was there)
    std::uint64_t collections = 0; ///< collections whose header was read whole
    bool complete = false;         ///< every collection and every segment was read whole
    bool exact = false;            ///< complete, and every bit of every coefficient was known
    std::uint8_t user_data = 0;    ///< the User-Defined Data field of the first collection
};

namespace internal {

/// What the headers have said so far of the parameters that are the same for every band (5.3.2)
/// or fixed for the image (4.5, 4.6).
struct ImageWide {
    bool has_part3 = false; ///< the first segment of a band carried Part 3
    bool opt_dc_select = false;
    bool opt_ac_select = false;
    bool has_part4 = false; ///< a segment carried Part 4
    bool custom_weights = false;
    ccsds122::SubbandWeights weights;
    unsigned omega = 0;                    ///< POT: of the first collection
    FlipMode flip_mode = FlipMode::Bypass; ///< POT: of the first collection
    unsigned psi = 0;                      ///< AAT: of the first collection
};

/// How far the parsing of the collections got.
struct ParseResult {
    std::size_t position = 0;      ///< the first byte not used
    std::uint64_t collections = 0; ///< headers read
    bool ended = false;            ///< the bytes ended before the last collection was read
    std::uint8_t user_data = 0;
    ImageWide image;
};

/// @req 5.3.2 b, c, g, h, i Checks a segment header against what 122.1 fixes for every band: the
/// same OptDCSelect and OptACSelect (compared in the first segments of the bands), TransposeImg 0,
/// CodeWordLength W and the same weights.
///
/// @param[in] p valid parameters.
/// @param[in] header the header of a segment.
/// @param[in] first whether the segment is the first of its band.
/// @param[in,out] image what the headers before said.
/// @return whether a compressor can have written it.
[[nodiscard]] inline bool band_header_agrees(const CubeParams &p,
                                             const ccsds122::SegmentHeader &header, bool first,
                                             ImageWide &image) noexcept {
    if (first && header.has_part3) {
        const ccsds122::HeaderPart3 &p3 = header.part3;
        if (image.has_part3 &&
            (p3.opt_dc_select != image.opt_dc_select || p3.opt_ac_select != image.opt_ac_select)) {
            return false;
        }
        image.has_part3 = true;
        image.opt_dc_select = p3.opt_dc_select;
        image.opt_ac_select = p3.opt_ac_select;
    }
    if (header.has_part4) {
        const ccsds122::HeaderPart4 &p4 = header.part4;
        if (p4.transpose || p4.code_word_bytes != p.word_size ||
            (image.has_part4 && (p4.custom_weights != image.custom_weights ||
                                 p4.weights.exponent != image.weights.exponent))) {
            return false;
        }
        image.has_part4 = true;
        image.custom_weights = p4.custom_weights;
        image.weights = p4.weights;
    }
    return true;
}

/// @req 4.5.4.2.3, 4.5.7, 4.6.3.2.1 Checks a collection header against the parameters that are
/// fixed for an image: Omega, the flip mode and Psi.
///
/// @param[in] header what the collection header said.
/// @param[in] first whether it is that of the first collection.
/// @param[in,out] image what the headers before said.
/// @return whether it has the values of the first one.
[[nodiscard]] inline bool collection_header_agrees(const HeaderRead &header, bool first,
                                                   ImageWide &image) noexcept {
    if (first) {
        image.omega = header.omega;
        image.flip_mode = header.flip_mode;
        image.psi = header.psi;
    }
    return header.omega == image.omega && header.flip_mode == image.flip_mode &&
           header.psi == image.psi;
}

/// @req 3 (derived), 5.4.2 Whether what follows the last collection of an image can be another
/// image: nothing else is part of a stream.
///
/// @param[in] in the bytes after the last collection, at least one.
/// @return whether they start with the Mandatory Metadata of a first collection.
[[nodiscard]] inline bool can_start_cube(std::span<const std::uint8_t> in) noexcept {
    BitReader reader(view_of(in.data(), in.size()));
    MandatoryMetadata mandatory;
    return read_mandatory_metadata(reader, mandatory) == Status::Ok && mandatory.first_collection;
}

/// @param[in] mem the memory.
/// @param[in] sizes the sizes of the coding.
/// @param[in] band the band b.
/// @return the workspace of band b: its frame of coefficients (and reals), the shared arrays.
[[nodiscard]] inline ccsds122::FrameWorkspace
band_workspace(const CubeMemory &mem, const CubeSizes &sizes, std::size_t band) noexcept {
    ccsds122::FrameWorkspace ws = mem.band;
    ws.coefficients =
        mem.band.coefficients.subspan(band * sizes.band.coefficients, sizes.band.coefficients);
    ws.real = mem.band.real.subspan(band * sizes.band.real, sizes.band.real);
    return ws;
}

/// What the parser of the segments of the collections shares.
struct Parser {
    const CubeCoding &coding;         ///< a valid coding
    const CubeMemory &mem;            ///< the memory
    const CubeSizes &sizes;           ///< its sizes
    std::span<const std::uint8_t> in; ///< the compressed image
};

/// Decodes the segments of one collection.
///
/// @param[in] parser what is shared.
/// @param[in] collection the index c.
/// @param[in,out] result its position is where the first segment starts, and is updated.
/// @return whether the bytes ended before the collection did; the error of the 2D decoder.
[[nodiscard]] inline std::expected<bool, Error>
decode_segments(const Parser &parser, std::uint64_t collection, ParseResult &result) noexcept {
    const CubeParams &p = parser.coding.cube;
    std::size_t &position = result.position;
    const std::uint64_t first = collection_first_segment(p, collection);
    const std::uint64_t count = collection_segment_count(p, collection);
    for (std::size_t b = 0; b < p.transformed_bands; ++b) {
        for (std::uint64_t s = first; s < first + count; ++s) {
            if (position >= parser.in.size()) {
                return true;
            }
            if (result.image.has_part3) { // the same for all bands (5.3.2 b, c)
                parser.mem.band_states[b].decoder.know_selection(result.image.opt_dc_select,
                                                                 result.image.opt_ac_select);
            }
            const auto read =
                decode_band_part(static_cast<std::uint32_t>(segment_block_count(p, s)),
                                 parser.in.subspan(position), parser.mem.band_states[b]);
            if (!read && read.error() == Error::TruncatedData) {
                // The bytes end inside the header of a segment, if they are the start of one.
                if (!ccsds122::internal::can_start_segment(parser.in.subspan(position), s == 0U,
                                                           static_cast<unsigned>(s % 256U))) {
                    return std::unexpected(Error::InvalidCodedData);
                }
                return true;
            }
            if (!read) {
                return std::unexpected(read.error());
            }
            if (!band_header_agrees(p, read->header, s == 0U, result.image)) {
                return std::unexpected(Error::InvalidCodedData);
            }
            position += std::min(read->consumed_bytes, parser.in.size() - position);
            if (read->data_ended) {
                return true;
            }
        }
    }
    return false;
}

/// Reads the collections.
///
/// @param[in] parser what is shared.
/// @param[in] plan the plan of the POT.
/// @param[in] aat where the AAT side information goes.
/// @return how far it got; the errors of the headers and the segments; TruncatedData when not
/// even the first header could be read.
[[nodiscard]] inline std::expected<ParseResult, Error>
parse_collections(const Parser &parser, const PotPlan &plan, const AatOutput &aat) noexcept {
    const CubeParams &p = parser.coding.cube;
    ParseResult result;
    for (std::uint64_t c = 0; c < collection_count(p) && !result.ended; ++c) {
        const auto header = read_collection_header(
            parser.coding, c, parser.in.subspan(result.position), parser.mem, plan, aat);
        if (!header && header.error() == Error::TruncatedData && c > 0U) {
            result.ended = true;
            break;
        }
        if (!header) {
            return std::unexpected(header.error());
        }
        if (!collection_header_agrees(*header, c == 0U, result.image)) {
            return std::unexpected(Error::InvalidCodedData);
        }
        parser.mem.collections[static_cast<std::size_t>(c)] =
            CollectionInfo{.offset = result.position,
                           .header_bytes = header->bytes,
                           .bytes = 0U,
                           .omega = header->omega};
        result.user_data = c == 0U ? header->user_data : result.user_data;
        result.position += header->bytes;
        ++result.collections;
        const std::size_t start = result.position;
        const auto ended = decode_segments(parser, c, result);
        if (!ended) {
            return std::unexpected(ended.error());
        }
        result.ended = *ended;
        parser.mem.collections[static_cast<std::size_t>(c)].bytes =
            result.position - start + header->bytes;
    }
    return result;
}

/// @param[in] coding a valid coding.
/// @param[in] aat the AAT output.
/// @return whether the arrays of `aat` are large enough (always when the transform is not the AAT).
[[nodiscard]] inline bool aat_output_fits(const CubeCoding &coding, const AatOutput &aat) noexcept {
    const AatOutputSizes sizes = aat_output_sizes(coding);
    return aat.q.size() >= sizes.q && aat.v.size() >= sizes.v && aat.psi.size() >= sizes.psi;
}

/// @param[in] states the state of every band.
/// @param[in] blocks the blocks of a band.
/// @return whether every band has all its blocks.
[[nodiscard]] inline bool bands_have_all_blocks(std::span<const BandState> states,
                                                std::uint64_t blocks) noexcept {
    return std::ranges::all_of(
        states, [blocks](const BandState &s) { return s.decoder.summary().blocks == blocks; });
}

/// Asserts that a stream whose bytes did not end inside the image has given every collection and
/// every block of every band: parse_collections() ends early or reads them all.
///
/// @param[in] ended whether the bytes ended inside the image.
/// @param[in] collections the collections read.
/// @param[in] expected the collections of the image.
/// @param[in] bands_whole whether every band has all its blocks.
inline void assert_whole_unless_ended([[maybe_unused]] bool ended,
                                      [[maybe_unused]] std::uint64_t collections,
                                      [[maybe_unused]] std::uint64_t expected,
                                      [[maybe_unused]] bool bands_whole) noexcept {
    assert(ended || (collections == expected && bands_whole));
}

} // namespace internal

/// @req 5 (derived) Reads the collections and decodes every band: T-down as the 2D decoder gives
/// it, with the side information in the memory. The first half of decode_cube().
///
/// @param[in] coding as for decode_cube().
/// @param[in] in the compressed image.
/// @param[in] mem the arrays of the decoder (cube_sizes(coding, true)).
/// @param[out] image NX x NY x NTZ samples, band after band: the bands of T-down.
/// @param[out] aat the matrices, vectors and Psi of every region, for the AAT.
/// @return the summary; the errors of decode_cube().
[[nodiscard]] inline std::expected<DecodeSummary, Error>
decode_bands(const CubeCoding &coding, std::span<const std::uint8_t> in, const CubeMemory &mem,
             std::span<std::int32_t> image, const AatOutput &aat) noexcept {
    if (validate_coding(coding, true) != Status::Ok) {
        return std::unexpected(Error::InvalidParameter);
    }
    const CubeParams &p = coding.cube;
    const CubeSizes sizes = cube_sizes(coding, true);
    const std::size_t plane = std::size_t{p.width} * p.height;
    if (!memory_fits(mem, sizes, true) || image.size() < plane * p.transformed_bands ||
        !internal::aat_output_fits(coding, aat)) {
        return std::unexpected(Error::InsufficientMemory);
    }
    const ccsds122::FrameParams frame = band_frame(p, coding.band);
    for (std::size_t b = 0; b < p.transformed_bands; ++b) {
        start_band_state(frame, coding.band, internal::band_workspace(mem, sizes, b),
                         mem.band_states[b]);
    }
    const PotPlan plan =
        p.transform == SpectralTransform::Pot ? internal::make_pot_plan(mem.pot, p) : PotPlan{};
    const internal::Parser parser{.coding = coding, .mem = mem, .sizes = sizes, .in = in};
    const auto parsed = internal::parse_collections(parser, plan, aat);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (!parsed->ended && parsed->position < in.size() &&
        !internal::can_start_cube(in.subspan(parsed->position))) {
        return std::unexpected(Error::InvalidCodedData);
    }
    for (std::size_t b = 0; b < p.transformed_bands; ++b) {
        const auto done = finish_band(mem.band_states[b], image.subspan(b * plane, plane));
        if (!done) {
            return std::unexpected(done.error());
        }
    }
    DecodeSummary summary;
    summary.bytes = parsed->position;
    summary.collections = parsed->collections;
    summary.user_data = parsed->user_data;
    summary.complete = !parsed->ended;
    internal::assert_whole_unless_ended(
        parsed->ended, parsed->collections, collection_count(p),
        internal::bands_have_all_blocks(
            std::span<const BandState>(mem.band_states.data(), p.transformed_bands),
            blocks_per_band(p)));
    summary.exact =
        summary.complete &&
        std::all_of(mem.band_states.begin(),
                    mem.band_states.begin() + static_cast<std::ptrdiff_t>(p.transformed_bands),
                    [](const BandState &s) { return s.decoder.summary().exact; });
    return summary;
}

/// @req 5, 3.2, 4 (derived) Decompresses a compressed image into the cube.
///
/// @param[in] coding the parameters that the decoder knows a priori: the CubeParams (the header
/// fields are checked against them), the band coding (what the 2D headers omit, and the
/// reconstruction), the policy of the first segment of a band for the parts that its header omits.
/// @param[in] in the compressed image.
/// @param[in] mem the arrays of the decoder (cube_sizes(coding, true)).
/// @param[out] image NX x NY x NTZ samples (NTZ = NZ unless the AAT), band after band. For the
/// identity, the IWT and the POT, I (equal to the input of the encoder when D is 0 and the 2D
/// coder lost nothing). For the AAT, T-down as the 2D decoder gives it.
/// @param[out] aat the matrices, vectors and Psi of every region, for the AAT (else may be empty).
/// @return the summary; InvalidParameter; InsufficientMemory; TruncatedData when not even the
/// first collection header is whole; InvalidCodedData for a header or a segment that no compressor
/// of these parameters can produce (a field that contradicts the parameters, a reserved or padding
/// bit, a segment of the wrong size, samples that the inverse transform cannot invert or, in a
/// lossless decoding, that no input gives, bytes after the image that do not start another one).
[[nodiscard]] inline std::expected<DecodeSummary, Error>
decode_cube(const CubeCoding &coding, std::span<const std::uint8_t> in, const CubeMemory &mem,
            std::span<std::int32_t> image, const AatOutput &aat) noexcept {
    const auto summary = decode_bands(coding, in, mem, image, aat);
    const CubeParams &p = coding.cube;
    if (!summary || p.transform == SpectralTransform::Aat) {
        return summary;
    }
    const std::uint64_t regions =
        p.transform == SpectralTransform::Pot
            ? std::min<std::uint64_t>(region_count(p),
                                      summary->collections * regions_per_collection(p))
            : 0U;
    // With every coefficient known, the integer DWT and no downshift, the inverse gives back the
    // input, so that it must be one that the encoder takes.
    const bool lossless = summary->exact && coding.band.integer_dwt && p.downshift == 0U;
    const Status inverted = spectral_inverse(p, image, mem, regions, lossless);
    if (inverted != Status::Ok) {
        return std::unexpected(to_error(inverted));
    }
    return summary;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CUBE_DECODER_HPP
