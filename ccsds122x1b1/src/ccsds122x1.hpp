// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CCSDS122X1_HPP
#define CCSDS122X1B1_CCSDS122X1_HPP

// The public interface of the library: CCSDS 122.1-B-1 spectral preprocessing transform followed
// by the 2D coder of CCSDS 122.0-B-2 on every band, from a raw cube in memory to the compressed
// image of 5.2.1 and back (C++23). Memory is the caller's (the whole cube in
// memory); errors are values (std::expected). The standard specifies the compressor: the
// decompression function is derived from it (cube_decoder.hpp).
//
// Everything a caller needs is in this header and the ones it includes:
//
//   CubeCoding    the parameters (below)         RawFormat      how the raw cube is laid out
//   compress_cube, decompress_cube               max_compressed_bytes, volume_samples
//   cube_sizes    the arrays of CubeMemory       aat_output_sizes   the arrays of AatOutput
//   Error         why a call failed
//
// The parameters, all in CubeCoding (cube_coding.hpp) and the structures it holds:
//
//   cube.width, cube.height, cube.bands      NX, NY, NZ                      1.7.2.3.1
//   cube.bit_depth, cube.is_signed           n and the sign of the samples   1.7.2.3.2
//   cube.upshift, cube.downshift             U and D                         3.2.1
//   cube.transform                           identity, IWT, POT or AAT       4.2.2
//   cube.transformed_bands                   NTZ (NZ unless the AAT)         4.3.2, 4.6.2
//   cube.blocks_per_segment                  S'                              5.2.2.1
//   cube.segments_per_collection             R                               5.2.2.1
//   cube.word_size                           W, bytes                        5.2.2.1
//   cube.region_height                       F (POT and AAT)                 5.2.2.1 c)
//   band.integer_dwt                         the DWT type of the 2D coder    5.3.2 d)
//   band.opt_dc_select, band.opt_ac_select,
//   band.custom_weights, band.weights,
//   band.policy, band.parts_in_first_segment_only    the 2D coder's own choices   5.3.2
//   omega, flip_mode                         POT: Omega and the flip mode    4.5.4, 4.5.7
//   psi, aat.q, aat.v, aat.share             AAT: Psi, the matrices Q and the vectors V of the
//                                            caller, and the regions that share a pair   4.6.3
//   setup, user_data                         per collection: which carry the Setup Metadata, and
//                                            the User-Defined Data field         5.4.1, 5.4.2
//
// Samples are held in the library as std::int32_t in band sequential order (the order of the cube
// encoder and decoder). The raw cube of the two functions below is any of the layouts and sample
// sizes of raw_cube.hpp; the layout is NOT in the standard.
//
//     CubeCoding coding;  ... fill, then validate_coding(coding, false) says whether it is allowed
//     const CubeSizes sizes = cube_sizes(coding, false);
//     ... make the arrays of a CubeMemory (stage: max_compressed_bytes(coding) bytes) and a
//     ... volume of volume_samples(coding, false) samples and an output of the same bound
//     const auto done = compress_cube(coding, format, raw, mem, volume, out);
//     ... out.first(done->bytes) is the compressed image.

#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/cube_coding.hpp>
#include <ccsds122x1b1/cube_decoder.hpp>
#include <ccsds122x1b1/cube_encoder.hpp>
#include <ccsds122x1b1/cube_error.hpp>
#include <ccsds122x1b1/raw_cube.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

/// @param[in] coding a valid coding.
/// @param[in] decoder whether it is the decoder's (NX x NY x NTZ samples), else the encoder's
/// (NX x NY x NZ).
/// @return the number of samples of the `volume` array of compress_cube (the input cube as
/// std::int32_t) or decompress_cube (the decoded bands).
[[nodiscard]] constexpr std::size_t volume_samples(const CubeCoding &coding,
                                                   bool decoder) noexcept {
    const CubeParams &p = coding.cube;
    return std::size_t{p.width} * p.height * (decoder ? p.transformed_bands : p.bands);
}

/// A bound for the staging area (CubeMemory::stage) and the output of compress_cube. It is
/// generous (8 bytes for each sample of T-down, plus the headers of the collections) and is NOT a
/// proof: the standard bounds neither the 2D coder's output nor the side information in a way that
/// this library has verified. A compressed image that does not fit makes compress_cube return
/// OutputOverflow, never write beyond the arrays.
///
/// @param[in] coding a valid coding.
/// @return the size in bytes of `stage` and of `out`.
[[nodiscard]] inline std::size_t max_compressed_bytes(const CubeCoding &coding) noexcept {
    const CubeParams &p = coding.cube;
    const std::size_t stage = (std::size_t{p.width} * p.height * p.transformed_bands * 8U) + 65536U;
    std::size_t headers = static_cast<std::size_t>(collection_count(p)) * 256U;
    if (uses_regions(p.transform)) {
        headers +=
            static_cast<std::size_t>(region_count(p)) * p.bands * (p.transformed_bands + 4U) * 6U;
    }
    return stage + headers + 65536U;
}

/// @param[in] coding a valid coding.
/// @return the kind of the samples that decompress_cube writes: the n bits and the sign of the
/// input cube (the decoded cube is clipped to them), except for the AAT, whose inverse is not
/// defined (4.6.3.4): the decoder gives the bands of T-down, signed, in the pixel depth of the 2D
/// coder (25 bits for the integer DWT, 28 for the float DWT), so a raw format of 4 bytes.
[[nodiscard]] constexpr SampleKind decoded_sample_kind(const CubeCoding &coding) noexcept {
    const CubeParams &p = coding.cube;
    if (p.transform == SpectralTransform::Aat) {
        return SampleKind{.bit_depth = band_bit_depth(p, coding.band), .is_signed = true};
    }
    return SampleKind{.bit_depth = p.bit_depth, .is_signed = p.is_signed};
}

/// @req 3.2, 4, 5 Compresses a raw cube: the compressed image of 5.2.1.
///
/// @param[in] coding the parameters and choices.
/// @param[in] format the layout of `raw`; its sample size must hold the n bits of the cube.
/// @param[in] raw the cube, exactly raw_cube_bytes() bytes.
/// @param[in] mem the arrays of the encoder (cube_sizes(coding, false)), with `stage` of at least
/// max_compressed_bytes(coding) bytes. After the call the arrays hold what encode_cube leaves.
/// @param[out] volume volume_samples(coding, false) elements: the cube as std::int32_t.
/// @param[out] out receives the compressed image (max_compressed_bytes(coding) bytes always
/// suffice in practice).
/// @return the summary (the size of the image is `bytes`); InvalidParameter for parameters that
/// the standard does not allow or a raw format that cannot hold the samples; InvalidSamples when
/// `raw` is not NX x NY x NZ samples of the format, or a sample is outside the n bits;
/// InsufficientMemory when `volume` or an array of `mem` is too small; SampleRange when a sample
/// of T-down does not fit the 2D coder; OutputOverflow when `mem.stage` or `out` is
/// too small.
[[nodiscard]] inline std::expected<EncodeSummary, Error>
compress_cube(const CubeCoding &coding, const RawFormat &format, std::span<const std::uint8_t> raw,
              const CubeMemory &mem, std::span<std::int32_t> volume,
              std::span<std::uint8_t> out) noexcept {
    if (validate_coding(coding, false) != Status::Ok ||
        !is_valid_raw_format(format, coding.cube.bit_depth)) {
        return std::unexpected(Error::InvalidParameter);
    }
    const CubeParams &p = coding.cube;
    const auto count = volume_samples(coding, false);
    if (volume.size() < count) {
        return std::unexpected(Error::InsufficientMemory);
    }
    const CubeShape shape{.width = p.width, .height = p.height, .bands = p.bands};
    const auto read = read_raw_cube(
        raw, shape, SampleKind{.bit_depth = p.bit_depth, .is_signed = p.is_signed}, format, volume);
    if (!read) {
        return std::unexpected(read.error());
    }
    return encode_cube(coding, volume.first(count), mem, out);
}

/// @req 5, 3.2, 4 (derived) Decompresses a compressed image into a raw cube.
///
/// @param[in] coding the parameters that the decoder knows a priori, as for decode_cube().
/// @param[in] format the layout of `raw`; its sample size must hold the bits of
/// decoded_sample_kind(coding).
/// @param[in] in the compressed image.
/// @param[in] mem the arrays of the decoder (cube_sizes(coding, true)).
/// @param[out] volume volume_samples(coding, true) elements: the decoded cube as std::int32_t.
/// @param[out] aat the matrices, vectors and Psi of every region, for the AAT (else may be empty).
/// @param[out] raw at least raw_cube_bytes() bytes of NX x NY x NTZ samples; the first that many
/// receive the cube (the bytes of a missing part of a cut image are the zeros that decode_cube
/// gives), whenever the result is a summary.
/// @return the summary, whose `complete` and `exact` say whether `in` was read whole (a cut image
/// is not an error); InvalidParameter for parameters that the standard does not allow or
/// a raw format that cannot hold the output; InsufficientMemory; TruncatedData when not even the
/// first collection header is whole; InvalidCodedData for a header or a segment that no
/// compressor of these parameters can produce; OutputOverflow when `raw` is too small.
[[nodiscard]] inline std::expected<DecodeSummary, Error>
decompress_cube(const CubeCoding &coding, const RawFormat &format, std::span<const std::uint8_t> in,
                const CubeMemory &mem, std::span<std::int32_t> volume, const AatOutput &aat,
                std::span<std::uint8_t> raw) noexcept {
    if (validate_coding(coding, true) != Status::Ok ||
        !is_valid_raw_format(format, decoded_sample_kind(coding).bit_depth)) {
        return std::unexpected(Error::InvalidParameter);
    }
    const CubeParams &p = coding.cube;
    const CubeShape shape{.width = p.width, .height = p.height, .bands = p.transformed_bands};
    if (raw.size() < raw_cube_bytes(shape, format)) {
        return std::unexpected(Error::OutputOverflow);
    }
    const auto summary = decode_cube(coding, in, mem, volume, aat);
    if (!summary) {
        return summary;
    }
    write_raw_cube(volume, shape, format, raw);
    return summary;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CCSDS122X1_HPP
