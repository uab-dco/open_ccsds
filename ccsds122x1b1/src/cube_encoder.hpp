// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CUBE_ENCODER_HPP
#define CCSDS122X1B1_CUBE_ENCODER_HPP

// Library (C++23). The cube encoder of CCSDS 122.1-B-1, mode A (the whole cube in memory): the
// upshift, the spectral transform and the downshift (spectral_stage.hpp), each band of T-down
// coded as an independent image by the 2D coder (band_coder.hpp, 5.3), and the collections
// (5.2, 5.4): a header, then the R coded segments of band 0, the R of band 1, and so on (5.3.3).
//
// All memory is the caller's (CubeMemory, sizes from cube_sizes()); errors are values.
//
//     const CubeSizes sizes = cube_sizes(coding, false);   // after validate_coding(coding, false)
//     ... make the arrays of CubeMemory, a `stage` and an output ...
//     const auto done = encode_cube(coding, cube, mem, out);

#include <ccsds122x1b1/band_coder.hpp>
#include <ccsds122x1b1/collection_io.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/cube_coding.hpp>
#include <ccsds122x1b1/spectral_stage.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

/// What encode_cube did.
struct EncodeSummary {
    std::size_t bytes = 0;         ///< the compressed image
    std::uint64_t collections = 0; ///< entries of CubeMemory::collections
    std::size_t staged_bytes = 0;  ///< bytes of the coded bands in CubeMemory::stage
};

namespace internal {

/// Codes every band of T-down (mem.bands) into the staging area.
///
/// @param[in] coding a valid coding.
/// @param[in] mem the memory.
/// @return the bytes of all the coded bands; the errors of the 2D coder (OutputOverflow when the
/// staging area is too small).
[[nodiscard]] inline std::expected<std::size_t, Error> code_bands(const CubeCoding &coding,
                                                                  const CubeMemory &mem) noexcept {
    const CubeParams &p = coding.cube;
    const ccsds122::FrameParams frame = band_frame(p, coding.band);
    const std::size_t plane = std::size_t{p.width} * p.height;
    const auto segments = static_cast<std::size_t>(segments_per_band(p));
    std::size_t position = 0;
    for (std::size_t b = 0; b < p.transformed_bands; ++b) {
        const auto coded =
            encode_band(frame, coding.band, mem.bands.subspan(b * plane, plane), mem.band,
                        mem.stage.subspan(position), mem.table.subspan(b * segments, segments));
        if (!coded) {
            return std::unexpected(coded.error());
        }
        internal::assert_precondition(coded->segments == segments);
        mem.band_offsets[b] = position;
        position += coded->bytes;
    }
    return position;
}

/// Copies the coded segments of one collection after its header.
///
/// @param[in] coding a valid coding.
/// @param[in] mem the memory with the coded bands.
/// @param[in] collection the index c.
/// @param[in,out] out the compressed image.
/// @param[in,out] position where the next byte goes; updated.
/// @return nothing; OutputOverflow when `out` is too small.
[[nodiscard]] inline std::expected<void, Error>
copy_segments(const CubeCoding &coding, const CubeMemory &mem, std::uint64_t collection,
              std::span<std::uint8_t> out, std::size_t &position) noexcept {
    const CubeParams &p = coding.cube;
    const auto segments = static_cast<std::size_t>(segments_per_band(p));
    const auto first = static_cast<std::size_t>(collection_first_segment(p, collection));
    const auto count = static_cast<std::size_t>(collection_segment_count(p, collection));
    for (std::size_t b = 0; b < p.transformed_bands; ++b) {
        for (std::size_t s = first; s < first + count; ++s) {
            const ccsds122::SegmentInfo &info = mem.table[(b * segments) + s];
            if (info.bytes > out.size() - position) {
                return std::unexpected(Error::OutputOverflow);
            }
            std::copy_n(mem.stage.begin() +
                            static_cast<std::ptrdiff_t>(mem.band_offsets[b] + info.offset),
                        info.bytes, out.begin() + static_cast<std::ptrdiff_t>(position));
            position += info.bytes;
        }
    }
    return {};
}

/// Writes the collections: header, then the segments of each band.
///
/// @param[in] coding a valid coding.
/// @param[in] mem the memory with the coded bands and the side information.
/// @param[out] out the compressed image.
/// @return the bytes written; the errors of the header and OutputOverflow.
[[nodiscard]] inline std::expected<std::size_t, Error>
assemble(const CubeCoding &coding, const CubeMemory &mem, std::span<std::uint8_t> out) noexcept {
    std::size_t position = 0;
    for (std::uint64_t c = 0; c < collection_count(coding.cube); ++c) {
        const std::size_t start = position;
        const auto header = write_collection_header(coding, c, mem, out.subspan(position));
        if (!header) {
            return std::unexpected(header.error());
        }
        position += *header;
        const auto copied = copy_segments(coding, mem, c, out, position);
        if (!copied) {
            return std::unexpected(copied.error());
        }
        mem.collections[static_cast<std::size_t>(c)] = CollectionInfo{
            .offset = start, .header_bytes = *header, .bytes = position - start, .omega = 0U};
    }
    return position;
}

} // namespace internal

/// @req 3.2, 4, 5 Compresses a cube: the compressed image of 5.2.1.
///
/// @param[in] coding the parameters and choices.
/// @param[in] input NX x NY x NZ samples of n bits, band after band, line after line.
/// @param[in] mem the arrays of the encoder (cube_sizes(coding, false)); after the call `bands`
/// holds T-down, the POT arrays the side information, `table` and `collections` where the coded
/// segments and the collections are.
/// @param[out] out receives the compressed image.
/// @return the summary; InvalidParameter for parameters, samples or a policy that the standard
/// does not allow; InsufficientMemory when an array of `mem` is too small; SampleRange when a
/// sample of T-down does not fit the 2D coder; OutputOverflow when `mem.stage` or `out` is
/// too small.
[[nodiscard]] inline std::expected<EncodeSummary, Error>
encode_cube(const CubeCoding &coding, std::span<const std::int32_t> input, const CubeMemory &mem,
            std::span<std::uint8_t> out) noexcept {
    if (validate_coding(coding, false) != Status::Ok) {
        return std::unexpected(Error::InvalidParameter);
    }
    if (!memory_fits(mem, cube_sizes(coding, false), false)) {
        return std::unexpected(Error::InsufficientMemory);
    }
    const auto transformed = spectral_forward(coding, input, mem);
    if (!transformed) {
        return std::unexpected(transformed.error());
    }
    const auto staged = internal::code_bands(coding, mem);
    if (!staged) {
        return std::unexpected(staged.error());
    }
    const auto bytes = internal::assemble(coding, mem, out);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    return EncodeSummary{
        .bytes = *bytes, .collections = collection_count(coding.cube), .staged_bytes = *staged};
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CUBE_ENCODER_HPP
