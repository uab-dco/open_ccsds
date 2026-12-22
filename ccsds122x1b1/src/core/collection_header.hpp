// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_COLLECTION_HEADER_HPP
#define CCSDS122X1B1_CORE_COLLECTION_HEADER_HPP

// Hardware-ready core (C++17). The parts of a collection header that every transform has (5.4):
// Mandatory Metadata (32 bits, table 5-1), Setup Metadata (40 bits, table 5-2) and Padding (5.4.5),
// written and read field by field in the order of the tables. The Side Information between them is
// in side_info_pot.hpp and side_info_aat.hpp.
//
// A writer takes values that a compressor chooses and refuses (InvalidParameter) the ones that the
// standard does not allow. A reader refuses (InvalidCodedData) a reserved bit that is not zero, a
// field outside its range (U - D above 5, a spectral transform code is always one of four) and
// padding that is not zero, and reports data that ends too early as TruncatedData. A field that the
// standard writes modulo 2^k is read back as the one value of 1 to 2^k that it can stand for (zero
// stands for 2^k), because none of them can be zero.

#include <ccsds122x1b1/core/bit_io.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cstdint>

namespace ccsds122x1 {

/// @req 5.4.2 Table 5-1: 8 + 16 + 1 + 1 + 1 + 5 bits.
inline constexpr unsigned kMandatoryMetadataBits = 32U;
/// @req 5.4.3 Table 5-2: 16 + 4 + 4 + 1 + 3 + 4 + 3 + 3 + 2 bits.
inline constexpr unsigned kSetupMetadataBits = 40U;

/// The Mandatory Metadata part (table 5-1).
struct MandatoryMetadata {
    std::uint8_t user_data = 0;          ///< User-Defined Data, any value
    std::uint32_t segments_per_band = 1; ///< R (or R' for the last collection), 1 to 2^16
    bool first_collection = false;
    bool last_collection = false;
    bool setup_present = false; ///< the Setup Metadata Flag
};

/// The Setup Metadata part (table 5-2).
struct SetupMetadata {
    std::uint32_t transformed_bands = 1; ///< NTZ, 1 to 2^16
    unsigned upshift = 0;                ///< U
    unsigned downshift = 0;              ///< D
    bool is_signed = false;              ///< Sample Type
    unsigned bit_depth = 1;              ///< n, 1 to 16
    unsigned word_size = 1;              ///< W, 1 to 8
    SpectralTransform transform = SpectralTransform::Identity;
};

/// @param[in] metadata the part.
/// @return Ok when R is 1 to 2^16, else InvalidParameter.
[[nodiscard]] constexpr Status
validate_mandatory_metadata(const MandatoryMetadata &metadata) noexcept {
    const bool ok = metadata.segments_per_band >= kMinSegmentsPerCollection &&
                    metadata.segments_per_band <= kMaxSegmentsPerCollection;
    return ok ? Status::Ok : Status::InvalidParameter;
}

/// @param[in] metadata the part.
/// @return Ok when NTZ is 1 to 2^16, U and D allow (3.2.1), n is 1 to 16 and W is 1 to 8 and the
///         transform is one of the four, else InvalidParameter.
[[nodiscard]] constexpr Status validate_setup_metadata(const SetupMetadata &metadata) noexcept {
    const bool bands =
        metadata.transformed_bands >= kMinBands && metadata.transformed_bands <= kMaxBands;
    const bool others = validate_shifts(metadata.upshift, metadata.downshift) == Status::Ok &&
                        validate_bit_depth(metadata.bit_depth) == Status::Ok &&
                        metadata.word_size >= kMinWordSize && metadata.word_size <= kMaxWordSize &&
                        is_spectral_transform(static_cast<std::uint8_t>(metadata.transform));
    return (bands && others) ? Status::Ok : Status::InvalidParameter;
}

/// The Mandatory Metadata of one collection of an image.
///
/// @req 5.4.2
/// @param[in] params valid parameters.
/// @param[in] collection the index c.
/// @param[in] user_data the value of the field User-Defined Data.
/// @param[in] setup_present whether the header has a Setup Metadata part.
/// @return the part: R or R', the first and last flags.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the parameters of the standard
[[nodiscard]] inline MandatoryMetadata make_mandatory_metadata(const CubeParams &params,
                                                               std::uint64_t collection,
                                                               std::uint8_t user_data,
                                                               bool setup_present) noexcept {
    MandatoryMetadata out;
    out.user_data = user_data;
    out.segments_per_band =
        static_cast<std::uint32_t>(collection_segment_count(params, collection));
    out.first_collection = collection == 0U;
    out.last_collection = is_last_collection(params, collection);
    out.setup_present = setup_present;
    return out;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

/// @req 5.4.3
/// @param[in] params valid parameters.
/// @return the Setup Metadata that describes the image.
[[nodiscard]] constexpr SetupMetadata make_setup_metadata(const CubeParams &params) noexcept {
    SetupMetadata out;
    out.transformed_bands = params.transformed_bands;
    out.upshift = params.upshift;
    out.downshift = params.downshift;
    out.is_signed = params.is_signed;
    out.bit_depth = params.bit_depth;
    out.word_size = params.word_size;
    out.transform = params.transform;
    return out;
}

/// Writes the Mandatory Metadata part.
///
/// @req 5.4.2 Table 5-1
/// @param[in,out] writer the header being written; 32 bits are added.
/// @param[in] metadata the part.
/// @return Ok, or InvalidParameter (nothing is written).
[[nodiscard]] inline Status write_mandatory_metadata(BitWriter &writer,
                                                     const MandatoryMetadata &metadata) noexcept {
    if (validate_mandatory_metadata(metadata) != Status::Ok) {
        return Status::InvalidParameter;
    }
    writer.write(metadata.user_data, 8U);
    writer.write(metadata.segments_per_band % kMaxSegmentsPerCollection, 16U); // modulo 2^16
    writer.write(metadata.first_collection ? 1U : 0U, 1U);
    writer.write(metadata.last_collection ? 1U : 0U, 1U);
    writer.write(metadata.setup_present ? 1U : 0U, 1U);
    writer.write(0U, 5U); // reserved
    return Status::Ok;
}

/// Reads the Mandatory Metadata part.
///
/// @req 5.4.2 Table 5-1
/// @param[in,out] reader the header being read; 32 bits are taken.
/// @param[out] metadata the part.
/// @return Ok, TruncatedData when the data ends, or InvalidCodedData when the reserved bits are not
///         zero.
[[nodiscard]] inline Status read_mandatory_metadata(BitReader &reader,
                                                    MandatoryMetadata &metadata) noexcept {
    metadata.user_data = static_cast<std::uint8_t>(reader.read(8U));
    const std::uint64_t segments = reader.read(16U);
    metadata.segments_per_band =
        segments == 0U ? kMaxSegmentsPerCollection : static_cast<std::uint32_t>(segments);
    metadata.first_collection = reader.read(1U) != 0U;
    metadata.last_collection = reader.read(1U) != 0U;
    metadata.setup_present = reader.read(1U) != 0U;
    const std::uint64_t reserved = reader.read(5U);
    if (reader.overrun()) {
        return Status::TruncatedData;
    }
    return reserved == 0U ? Status::Ok : Status::InvalidCodedData;
}

/// Writes the Setup Metadata part.
///
/// @req 5.4.3 Table 5-2
/// @param[in,out] writer the header being written; 40 bits are added.
/// @param[in] metadata the part.
/// @return Ok, or InvalidParameter (nothing is written).
[[nodiscard]] inline Status write_setup_metadata(BitWriter &writer,
                                                 const SetupMetadata &metadata) noexcept {
    if (validate_setup_metadata(metadata) != Status::Ok) {
        return Status::InvalidParameter;
    }
    writer.write(metadata.transformed_bands % kMaxBands, 16U); // modulo 2^16
    writer.write(metadata.upshift, 4U);
    writer.write(metadata.downshift, 4U);
    writer.write(metadata.is_signed ? 1U : 0U, 1U);
    writer.write(0U, 3U);                       // reserved
    writer.write(metadata.bit_depth % 16U, 4U); // modulo 2^4
    writer.write(metadata.word_size % 8U, 3U);  // modulo 2^3
    writer.write(0U, 3U);                       // reserved
    writer.write(static_cast<std::uint64_t>(metadata.transform), 2U);
    return Status::Ok;
}

/// Reads the Setup Metadata part.
///
/// @req 5.4.3 Table 5-2
/// @param[in,out] reader the header being read; 40 bits are taken.
/// @param[out] metadata the part.
/// @return Ok, TruncatedData when the data ends, or InvalidCodedData when a reserved bit is not
///         zero or U - D is above 5.
[[nodiscard]] inline Status read_setup_metadata(BitReader &reader,
                                                SetupMetadata &metadata) noexcept {
    const std::uint64_t bands = reader.read(16U);
    metadata.transformed_bands = bands == 0U ? kMaxBands : static_cast<std::uint32_t>(bands);
    metadata.upshift = static_cast<unsigned>(reader.read(4U));
    metadata.downshift = static_cast<unsigned>(reader.read(4U));
    metadata.is_signed = reader.read(1U) != 0U;
    const std::uint64_t reserved_a = reader.read(3U);
    const std::uint64_t depth = reader.read(4U);
    metadata.bit_depth = depth == 0U ? 16U : static_cast<unsigned>(depth);
    const std::uint64_t word = reader.read(3U);
    metadata.word_size = word == 0U ? 8U : static_cast<unsigned>(word);
    const std::uint64_t reserved_b = reader.read(3U);
    metadata.transform = static_cast<SpectralTransform>(reader.read(2U));
    if (reader.overrun()) {
        return Status::TruncatedData;
    }
    const bool reserved_ok = reserved_a == 0U && reserved_b == 0U;
    return (reserved_ok && validate_shifts(metadata.upshift, metadata.downshift) == Status::Ok)
               ? Status::Ok
               : Status::InvalidCodedData;
}

/// @req 5.4.5.2
/// @param[in] header_bits the length of the parts before the padding, in bits.
/// @param[in] word_size W in bytes, 1 to 8.
/// @return the number of bits of padding: the smallest number that makes the header a multiple of
///         8 W bits (0 to 8 W - 1; the standard's "minimum of 1 bit" applies when padding is used
///         at all, that is, when this is not 0).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a length in bits and a word size
[[nodiscard]] constexpr unsigned padding_bits(std::uint64_t header_bits,
                                              unsigned word_size) noexcept {
    const std::uint64_t word_bits = 8U * static_cast<std::uint64_t>(word_size);
    return static_cast<unsigned>((word_bits - (header_bits % word_bits)) % word_bits);
}

/// Writes the Padding part, which is absent when the header is already a multiple of 8 W bits.
///
/// @req 5.4.5
/// @param[in,out] writer the header being written; its length so far is that of the other parts.
/// @param[in] word_size W in bytes, 1 to 8.
inline void write_padding(BitWriter &writer, unsigned word_size) noexcept {
    unsigned left = padding_bits(writer.bit_count(), word_size);
    while (left > 0U) { // at most 63 bits, 32 at a time
        const unsigned step = left < 32U ? left : 32U;
        writer.write(0U, step);
        left -= step;
    }
}

/// Reads the Padding part.
///
/// @req 5.4.5
/// @param[in,out] reader the header being read; its length so far is that of the other parts.
/// @param[in] word_size W in bytes, 1 to 8.
/// @return Ok, TruncatedData when the data ends, or InvalidCodedData when a padding bit is not
/// zero.
[[nodiscard]] inline Status read_padding(BitReader &reader, unsigned word_size) noexcept {
    unsigned left = padding_bits(reader.bit_count(), word_size);
    std::uint64_t bits = 0;
    while (left > 0U) { // at most 63 bits, 32 at a time
        const unsigned step = left < 32U ? left : 32U;
        bits |= reader.read(step);
        left -= step;
    }
    if (reader.overrun()) {
        return Status::TruncatedData;
    }
    return bits == 0U ? Status::Ok : Status::InvalidCodedData;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_COLLECTION_HEADER_HPP
