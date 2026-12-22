// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_COLLECTION_IO_HPP
#define CCSDS122X1B1_COLLECTION_IO_HPP

// Library (C++23). The header of one collection (5.4) written from the side information that the
// transform left in the memory, and read back into it: Mandatory Metadata, optional Setup
// Metadata, the POT or AAT side information, padding. The fields are those of `core/`; this file
// chooses what goes in and checks what comes out against the parameters.
//
// What a reader trusts: the parameters it is given. The Setup
// Metadata, when there, must agree with them; the side information must have the region height F
// and the number of regions K or K' that the parameters imply.

#include <ccsds122x1b1/core/bit_io.hpp>
#include <ccsds122x1b1/core/collection_header.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/pot_flips.hpp>
#include <ccsds122x1b1/core/side_info_aat.hpp>
#include <ccsds122x1b1/core/side_info_pot.hpp>
#include <ccsds122x1b1/cube_coding.hpp>
#include <ccsds122x1b1/spectral_stage.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds122x1 {

/// @req 5.4.1.3 5.4.3
/// @param[in] policy which collections carry the Setup Metadata.
/// @param[in] collection the index c.
/// @return whether the header of that collection has the Setup Metadata part.
[[nodiscard]] constexpr bool has_setup_metadata(SetupMetadataPolicy policy,
                                                std::uint64_t collection) noexcept {
    return policy == SetupMetadataPolicy::Always ||
           (policy == SetupMetadataPolicy::FirstOnly && collection == 0U);
}

namespace internal {

/// @param[in] mem the POT memory.
/// @param[in] p valid parameters with the POT.
/// @param[in] collection the index c.
/// @return the means, B, C and last flips of the regions of the collection, in the memory.
[[nodiscard]] inline PotCollectionInfo
pot_collection_info(const PotMemory &mem, const CubeParams &p, std::uint64_t collection) noexcept {
    const auto first = static_cast<std::size_t>(collection_first_region(p, collection));
    const auto count = static_cast<std::size_t>(collection_region_count(p, collection));
    const std::size_t pairs = p.bands - 1U;
    PotCollectionInfo info;
    info.means = view_of(mem.means.data() + (first * p.bands), count * p.bands);
    info.b = view_of(mem.b.data() + (first * pairs), count * pairs);
    info.c = view_of(mem.c.data() + (first * pairs), count * pairs);
    info.last_flips = view_of(mem.flip.data() + ((first + count - 1U) * pairs), pairs);
    return info;
}

/// @param[in] coding the coding.
/// @param[in] collection the index c.
/// @param[in] mem the memory with the side information.
/// @param[in,out] writer the header being written.
/// @return Ok; InvalidParameter when a field of the side information is not allowed.
[[nodiscard]] inline Status write_pot_part(const CubeCoding &coding, std::uint64_t collection,
                                           const CubeMemory &mem, BitWriter &writer) noexcept {
    const CubeParams &p = coding.cube;
    PotSideContext context;
    context.bands = p.bands;
    context.mean_bits = p.bit_depth + p.upshift;
    context.is_signed = p.is_signed;
    PotSideFields fields;
    fields.region_height = p.region_height;
    fields.omega = coding.omega;
    fields.flip_mode = coding.flip_mode;
    fields.regions = static_cast<std::uint32_t>(collection_region_count(p, collection));
    return write_pot_side_info(
        writer, context, fields,
        view_of(static_cast<const std::uint32_t *>(mem.pot.detail_index.data()),
                mem.pot.detail_index.size()),
        pot_collection_info(mem.pot, p, collection));
}

/// @param[in] coding the coding.
/// @param[in] region the region r.
/// @return the group of Q and V that the region uses.
[[nodiscard]] constexpr std::size_t aat_group(const CubeCoding &coding,
                                              std::uint64_t region) noexcept {
    return static_cast<std::size_t>(region >> coding.aat.share);
}

/// @param[in] coding the coding.
/// @param[in] first the first region of the collection.
/// @param[in] count the regions of the collection.
/// @return whether every region of the collection has the Q and V of the first.
[[nodiscard]] inline bool aat_repeats(const CubeCoding &coding, std::uint64_t first,
                                      std::uint64_t count) noexcept {
    const CubeParams &p = coding.cube;
    const std::size_t nz = p.bands;
    const std::size_t matrix = std::size_t{p.transformed_bands} * nz;
    const std::size_t g0 = aat_group(coding, first);
    for (std::uint64_t r = first; r < first + count; ++r) {
        const std::size_t g = aat_group(coding, r);
        const bool same =
            g == g0 ||
            (std::equal(coding.aat.v.begin() + static_cast<std::ptrdiff_t>(g * nz),
                        coding.aat.v.begin() + static_cast<std::ptrdiff_t>((g + 1U) * nz),
                        coding.aat.v.begin() + static_cast<std::ptrdiff_t>(g0 * nz)) &&
             std::equal(coding.aat.q.begin() + static_cast<std::ptrdiff_t>(g * matrix),
                        coding.aat.q.begin() + static_cast<std::ptrdiff_t>((g + 1U) * matrix),
                        coding.aat.q.begin() + static_cast<std::ptrdiff_t>(g0 * matrix)));
        if (!same) {
            return false;
        }
    }
    return true;
}

/// @param[in] coding the coding.
/// @param[in] collection the index c.
/// @param[in] mem the memory (the staging of V and Q is used).
/// @param[in,out] writer the header being written.
/// @return Ok; InvalidParameter when a field is not allowed.
[[nodiscard]] inline Status write_aat_part(const CubeCoding &coding, std::uint64_t collection,
                                           const CubeMemory &mem, BitWriter &writer) noexcept {
    const CubeParams &p = coding.cube;
    const std::size_t nz = p.bands;
    const std::size_t matrix = std::size_t{p.transformed_bands} * nz;
    const std::uint64_t first = collection_first_region(p, collection);
    const std::uint64_t count = collection_region_count(p, collection);
    AatSideFields fields;
    fields.region_height = p.region_height;
    fields.psi = coding.psi;
    fields.repeat = aat_repeats(coding, first, count);
    fields.regions = static_cast<std::uint32_t>(count);
    const std::size_t stored = fields.repeat ? 1U : static_cast<std::size_t>(count);
    for (std::size_t i = 0; i < stored; ++i) {
        const std::size_t g = aat_group(coding, first + i);
        std::copy_n(coding.aat.v.begin() + static_cast<std::ptrdiff_t>(g * nz), nz,
                    mem.aat_v.begin() + static_cast<std::ptrdiff_t>(i * nz));
        std::copy_n(coding.aat.q.begin() + static_cast<std::ptrdiff_t>(g * matrix), matrix,
                    mem.aat_q.begin() + static_cast<std::ptrdiff_t>(i * matrix));
    }
    AatCollectionInfo info;
    info.vectors = view_of(mem.aat_v.data(), stored * nz);
    info.matrices = view_of(mem.aat_q.data(), stored * matrix);
    const AatSideContext context{.bands = p.bands, .outputs = p.transformed_bands};
    return write_aat_side_info(writer, context, fields, info);
}

/// @param[in] coding the coding.
/// @param[in] collection the index c.
/// @param[in] mem the memory with the side information.
/// @param[in,out] writer the header being written.
/// @return Ok, or the status of the first part that refuses.
[[nodiscard]] inline Status write_header_parts(const CubeCoding &coding, std::uint64_t collection,
                                               const CubeMemory &mem, BitWriter &writer) noexcept {
    const CubeParams &p = coding.cube;
    const bool setup = has_setup_metadata(coding.setup, collection);
    // The parameters of a valid coding give metadata whose fields are all in range.
    const Status mandatory = write_mandatory_metadata(
        writer, make_mandatory_metadata(p, collection, coding.user_data, setup));
    assert_precondition(mandatory == Status::Ok);
    if (setup) {
        const Status described = write_setup_metadata(writer, make_setup_metadata(p));
        assert_precondition(described == Status::Ok);
    }
    if (p.transform == SpectralTransform::Pot) {
        return write_pot_part(coding, collection, mem, writer);
    }
    if (p.transform == SpectralTransform::Aat) {
        return write_aat_part(coding, collection, mem, writer);
    }
    return Status::Ok;
}

} // namespace internal

/// @req 5.4 Writes the header of one collection.
///
/// @param[in] coding a valid coding.
/// @param[in] collection the index c.
/// @param[in] mem the memory: the POT arrays hold the side information of the regions after
/// spectral_forward(); the staging of V and Q is used for the AAT.
/// @param[out] out receives the header.
/// @return the bytes of the header, padding included (a multiple of W); OutputOverflow when `out`
/// is too small; InvalidParameter when the side information has a field that the standard does
/// not allow.
[[nodiscard]] inline std::expected<std::size_t, Error>
write_collection_header(const CubeCoding &coding, std::uint64_t collection, const CubeMemory &mem,
                        std::span<std::uint8_t> out) noexcept {
    BitWriter writer(internal::view_of(out.data(), out.size()));
    const Status status = internal::write_header_parts(coding, collection, mem, writer);
    if (status != Status::Ok) {
        return std::unexpected(to_error(status));
    }
    write_padding(writer, coding.cube.word_size);
    if (writer.overflowed()) {
        return std::unexpected(Error::OutputOverflow);
    }
    return static_cast<std::size_t>((writer.bit_count() + 7U) / 8U);
}

/// What reading a header found.
struct HeaderRead {
    std::size_t bytes = 0;                 ///< the header, padding included
    unsigned omega = 0;                    ///< POT: the Omega
    FlipMode flip_mode = FlipMode::Bypass; ///< POT: the flip mode
    unsigned psi = 0;                      ///< AAT: the Scaling Factor
    std::uint8_t user_data = 0;            ///< the User-Defined Data field
};

namespace internal {

/// @param[in] a a Setup Metadata that was read.
/// @param[in] b what the parameters imply.
/// @return whether every field is equal.
[[nodiscard]] constexpr bool same_setup(const SetupMetadata &a, const SetupMetadata &b) noexcept {
    return a.transformed_bands == b.transformed_bands && a.upshift == b.upshift &&
           a.downshift == b.downshift && a.is_signed == b.is_signed && a.bit_depth == b.bit_depth &&
           a.word_size == b.word_size && a.transform == b.transform;
}

/// @param[in] p valid parameters.
/// @param[in] collection the index c.
/// @param[in,out] reader the header being read.
/// @param[out] user_data the User-Defined Data field.
/// @return Ok; the status of the part that fails; InvalidCodedData when a field disagrees with
/// the parameters.
[[nodiscard]] inline Status read_metadata_parts(const CubeParams &p, std::uint64_t collection,
                                                BitReader &reader,
                                                std::uint8_t &user_data) noexcept {
    MandatoryMetadata mandatory;
    Status status = read_mandatory_metadata(reader, mandatory);
    if (status != Status::Ok) {
        return status;
    }
    user_data = mandatory.user_data;
    if (mandatory.segments_per_band != collection_segment_count(p, collection) ||
        mandatory.first_collection != (collection == 0U) ||
        mandatory.last_collection != is_last_collection(p, collection)) {
        return Status::InvalidCodedData;
    }
    if (mandatory.setup_present) {
        SetupMetadata setup;
        status = read_setup_metadata(reader, setup);
        if (status == Status::Ok && !same_setup(setup, make_setup_metadata(p))) {
            status = Status::InvalidCodedData;
        }
    }
    return status;
}

/// @param[in] p valid parameters with the POT.
/// @param[in] collection the index c.
/// @param[in,out] reader the header being read.
/// @param[in] mem the memory that receives the side information.
/// @param[in] plan the plan of the POT.
/// @param[out] result receives the Omega and the flip mode of the collection.
/// @return Ok; the status of the part that fails; InvalidCodedData when the side information does
/// not describe the collection or the flips of its third piece do not follow equation 81.
[[nodiscard]] inline Status read_pot_part(const CubeParams &p, std::uint64_t collection,
                                          BitReader &reader, const CubeMemory &mem,
                                          const PotPlan &plan, HeaderRead &result) noexcept {
    PotSideContext context;
    context.bands = p.bands;
    context.mean_bits = p.bit_depth + p.upshift;
    context.is_signed = p.is_signed;
    const PotCollectionInfo info = pot_collection_info(mem.pot, p, collection);
    const PotCollectionInfo scratch{.means = info.means,
                                    .b = info.b,
                                    .c = info.c,
                                    .last_flips = view_of(mem.pot.last_flips.data(), p.bands - 1U)};
    PotSideFields fields;
    const Status status = read_pot_side_info(
        reader, context,
        view_of(static_cast<const std::uint32_t *>(mem.pot.detail_index.data()), p.bands), fields,
        scratch);
    if (status == Status::InsufficientMemory) {
        return Status::InvalidCodedData; // more regions than the parameters imply
    }
    const std::uint64_t count = collection_region_count(p, collection);
    if (status != Status::Ok) {
        return status;
    }
    if (fields.region_height != p.region_height || fields.regions != count) {
        return Status::InvalidCodedData;
    }
    result.omega = fields.omega;
    result.flip_mode = fields.flip_mode;
    const std::uint64_t first = collection_first_region(p, collection);
    PotSideInfo previous;
    if (collection > 0U) {
        previous = pot_region_info(mem.pot, p, first - 1U);
    }
    return derive_collection_flips(
        plan, fields.flip_mode, fields.regions,
        view_of(static_cast<const std::int32_t *>(info.b.data()), info.b.size()),
        view_of(static_cast<const std::int32_t *>(info.c.data()), info.c.size()),
        view_of(static_cast<const std::uint8_t *>(scratch.last_flips.data()), p.bands - 1U),
        collection == 0U ? FlipContinuity::First : FlipContinuity::Continues,
        collection == 0U ? nullptr : &previous,
        view_of(mem.pot.flip.data() + (static_cast<std::size_t>(first) * (p.bands - 1U)),
                info.b.size()));
}

/// @param[in] aat the side information of the regions.
/// @param[in] vector_at where V of the first region of the collection starts.
/// @param[in] matrix_at where its Q starts.
/// @param[in] count the regions of the collection, each read.
/// @param[in] nz the elements of a V.
/// @param[in] matrix the elements of a Q.
/// @return whether every region has the V and Q of the first.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the places and the sizes of V and Q
[[nodiscard]] inline bool aat_instances_repeat(const AatOutput &aat, std::size_t vector_at,
                                               std::size_t matrix_at, std::size_t count,
                                               std::size_t nz, std::size_t matrix) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const auto *v = aat.v.data() + vector_at;
    const auto *q = aat.q.data() + matrix_at;
    for (std::size_t i = 1U; i < count; ++i) {
        if (!std::equal(v, v + nz, v + (i * nz)) || !std::equal(q, q + matrix, q + (i * matrix))) {
            return false;
        }
    }
    return true;
}

/// @param[in] p valid parameters with the AAT.
/// @param[in] collection the index c.
/// @param[in,out] reader the header being read.
/// @param[in] aat where the matrices, vectors and Psi of every region go.
/// @param[out] result receives the Scaling Factor.
/// @return Ok; the status of the part that fails; InvalidCodedData when the side information does
/// not describe the collection, or has Repeat 0 although every region has the same Q and V
/// (table 5-6).
[[nodiscard]] inline Status read_aat_part(const CubeParams &p, std::uint64_t collection,
                                          BitReader &reader, const AatOutput &aat,
                                          HeaderRead &result) noexcept {
    const std::size_t nz = p.bands;
    const std::size_t matrix = std::size_t{p.transformed_bands} * nz;
    const auto first = static_cast<std::size_t>(collection_first_region(p, collection));
    const auto count = static_cast<std::size_t>(collection_region_count(p, collection));
    AatCollectionInfo info;
    info.vectors = view_of(aat.v.data() + (first * nz), count * nz);
    info.matrices = view_of(aat.q.data() + (first * matrix), count * matrix);
    AatSideFields fields;
    const Status status = read_aat_side_info(
        reader, AatSideContext{.bands = p.bands, .outputs = p.transformed_bands}, fields, info);
    if (status == Status::InsufficientMemory) {
        return Status::InvalidCodedData;
    }
    if (status != Status::Ok) {
        return status;
    }
    if (fields.region_height != p.region_height || fields.regions != count) {
        return Status::InvalidCodedData;
    }
    if (!fields.repeat &&
        aat_instances_repeat(aat, first * nz, first * matrix, count, nz, matrix)) {
        return Status::InvalidCodedData; // Repeat shall be 1 then
    }
    result.psi = fields.psi;
    for (std::size_t i = 0; i < count; ++i) {
        if (fields.repeat && i > 0U) { // one instance was read: it is the one of every region
            std::copy_n(aat.v.begin() + static_cast<std::ptrdiff_t>(first * nz), nz,
                        aat.v.begin() + static_cast<std::ptrdiff_t>((first + i) * nz));
            std::copy_n(aat.q.begin() + static_cast<std::ptrdiff_t>(first * matrix), matrix,
                        aat.q.begin() + static_cast<std::ptrdiff_t>((first + i) * matrix));
        }
        aat.psi[first + i] = static_cast<std::uint8_t>(fields.psi);
    }
    return Status::Ok;
}

} // namespace internal

/// @req 5.4 Reads the header of one collection into the memory and checks it against the
/// parameters.
///
/// @param[in] coding a valid coding (for the decoder).
/// @param[in] collection the index c; the collections before it were read, in order.
/// @param[in] in the bytes from the start of the header on.
/// @param[in] mem the memory (POT arrays).
/// @param[in] plan the plan of the POT (ignored for the other transforms).
/// @param[in] aat where the AAT side information goes (ignored for the other transforms).
/// @return what was read; TruncatedData when the bytes end inside the header; InvalidCodedData for
/// a header that no compressor of these parameters can write (reserved or padding bit not zero,
/// a field that contradicts the parameters or the previous collection).
[[nodiscard]] inline std::expected<HeaderRead, Error>
read_collection_header(const CubeCoding &coding, std::uint64_t collection,
                       std::span<const std::uint8_t> in, const CubeMemory &mem, const PotPlan &plan,
                       const AatOutput &aat) noexcept {
    const CubeParams &p = coding.cube;
    BitReader reader(internal::view_of(in.data(), in.size()));
    HeaderRead result;
    Status status = internal::read_metadata_parts(p, collection, reader, result.user_data);
    if (status == Status::Ok && p.transform == SpectralTransform::Pot) {
        status = internal::read_pot_part(p, collection, reader, mem, plan, result);
    }
    if (status == Status::Ok && p.transform == SpectralTransform::Aat) {
        status = internal::read_aat_part(p, collection, reader, aat, result);
    }
    if (status == Status::Ok) {
        status = read_padding(reader, p.word_size);
    }
    if (status != Status::Ok) {
        return std::unexpected(to_error(status));
    }
    result.bytes = static_cast<std::size_t>(reader.bit_count() / 8U);
    return result;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_COLLECTION_IO_HPP
