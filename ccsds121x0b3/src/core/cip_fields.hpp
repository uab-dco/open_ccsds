// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_CIP_FIELDS_HPP
#define CCSDS121X0B3_CORE_CIP_FIELDS_HPP

// Hardware-ready core (C++17). The Source Data Field of the Compression Identification Packet
// (CIP, 6.3.3) as a string of bits written to a bit sink or read from a bit source: the Grouping
// Data Length, the Compression Technique Identification, the Reference Sample Interval and the
// Source Configuration field with its Preprocessor, Entropy Coder and Extended Parameters
// subfields. The packet primary header and the secondary header are those of the Space Packet
// Protocol (6.2.1, another standard) and are not here. The Instrument Configuration Subfield is
// mission specific (6.3.3.5.4): only its two header bits are known, so the reader says where it
// starts and the library keeps its bytes.

#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/header_fields.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>

#include <cstdint>

namespace ccsds121 {

/// @req 6.3.3.2, 6.3.3.5.3.2 b Smallest and largest number of packets of a group with compressed
/// data, and of CDSes per packet l.
inline constexpr std::uint32_t kMinGroupPackets = 1U;
inline constexpr std::uint32_t kMaxGroupPackets = 4096U;
inline constexpr std::uint32_t kMinCdsPerPacket = 1U;
inline constexpr std::uint32_t kMaxCdsPerPacket = 4096U;
/// @req 6.3.3.2 The Grouping Data Length, the Compression Technique Identification and the
/// Reference Sample Interval, then two subfields of 16 bits (6.3.3.5.2.1, 6.3.3.5.3.1): the bits
/// of a CIP source data field without Extended Parameters and without ICS.
inline constexpr std::uint32_t kCipBaseBits = 16U + 8U + 8U + 16U + 16U;
/// @req 6.3.3.5.5.1 The Extended Parameters subfield has 16 bits.
inline constexpr std::uint32_t kCipExtendedBits = 16U;

/// @req 6.3.3.3 The compression technique that a group of packets uses.
enum class CompressionTechnique : std::uint8_t {
    NoCompression = 0b00000000U, ///< 6.3.3.3.2
    Lossless = 0b00000001U,      ///< 6.3.3.3.3
};

/// @req 6.2.2 The Sequence Flags of the primary header of a packet, as the two bits that are sent.
enum class SequenceFlags : std::uint8_t {
    Continuing = 0b00U, ///< 6.2.2.2: a packet with compressed data of the group, not the last
    First = 0b01U,      ///< 6.2.2.2: the first packet of the group, the CIP
    Last = 0b10U,       ///< 6.2.2.2: the last packet with compressed data of the group
    Single = 0b11U,     ///< 6.2.2.3: a packet that does not belong to a group
};

/// @req 6.2.2.2 The Sequence Flags of the packets of a group: the CIP, then the packets with
/// compressed data.
///
/// @param[in] position 0 for the CIP, 1 to packet_count for the packets with data.
/// @param[in] packet_count the packets with compressed data, 1 to 4096.
/// @return 01 for the CIP, 10 for the last packet, 00 for the others.
[[nodiscard]] constexpr SequenceFlags group_sequence_flags(std::uint32_t position,
                                                           std::uint32_t packet_count) noexcept {
    if (position == 0U) {
        return SequenceFlags::First;
    }
    return position == packet_count ? SequenceFlags::Last : SequenceFlags::Continuing;
}

/// What the Source Data Field of a CIP says.
struct CipFields {
    std::uint32_t packet_count = 1U; ///< packets with compressed data in the group, 1 to 4096
    CompressionTechnique technique = CompressionTechnique::Lossless;
    Params params;                     ///< n, J, r, the set, the sense and the preprocessor
    std::uint32_t cds_per_packet = 1U; ///< l, 1 to 4096
    /// Set by the reader: the bits that follow the fields are an Instrument Configuration
    /// Subfield, whose first two bits are '10'. The writer ignores it.
    bool has_ics = false;
};

/// @req 6.3.3.5.1.1 Whether the Extended Parameters subfield is required: when J > 16, r > 256 or
/// the Restricted set is used. When none holds it shall not be included.
///
/// @param[in] params valid parameters.
/// @return whether it is required.
[[nodiscard]] constexpr bool extended_required(const Params &params) noexcept {
    return params.block_size > 16U || params.reference_interval > 256U || params.restricted;
}

/// @param[in] params valid parameters.
/// @return the bits of the fields of a CIP source data field for them, without any ICS.
[[nodiscard]] constexpr std::uint32_t cip_fields_bits(const Params &params) noexcept {
    return kCipBaseBits + (extended_required(params) ? kCipExtendedBits : 0U);
}

/// @req 6.3.3 Checks the contents of the fields.
///
/// @param[in] fields any fields.
/// @return Status::Ok, or Status::InvalidParameter when the parameters are not valid
///         (validate_params), the packet count or l is outside 1 to 4096, or the technique is not
///         one of the two defined.
[[nodiscard]] constexpr Status validate_cip_fields(const CipFields &fields) noexcept {
    if (validate_params(fields.params) != Status::Ok) {
        return Status::InvalidParameter;
    }
    if (fields.packet_count < kMinGroupPackets || fields.packet_count > kMaxGroupPackets) {
        return Status::InvalidParameter;
    }
    if (fields.cds_per_packet < kMinCdsPerPacket || fields.cds_per_packet > kMaxCdsPerPacket) {
        return Status::InvalidParameter;
    }
    if (fields.technique != CompressionTechnique::NoCompression &&
        fields.technique != CompressionTechnique::Lossless) {
        return Status::InvalidParameter;
    }
    return Status::Ok;
}

/// @req 6.3.3 Writes the fields, cip_fields_bits(params) bits. An ICS, if any, is appended by the
/// caller; its first two bits must be '10' (6.3.3.5.4).
///
/// @tparam Sink a bit sink (stream_interface.hpp).
/// @param[in,out] sink the stream.
/// @param[in] fields valid fields (validate_cip_fields).
template <typename Sink> void write_cip_fields(Sink &sink, const CipFields &fields) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
    internal::assert_precondition(validate_cip_fields(fields) == Status::Ok);
    const Params &p = fields.params;
    const PreprocessorCodes codes = codes_of(p.preprocessor, p.sense);
    write_field(sink, 0U, 4U);                                           // 6.3.3.2: reserved
    write_field(sink, fields.packet_count - 1U, 12U);                    // packets minus one
    write_field(sink, static_cast<std::uint32_t>(fields.technique), 8U); // 6.3.3.3
    write_field(sink, (p.reference_interval - 1U) % 256U, 8U);           // 6.3.3.4
    // Preprocessor subfield (6.3.3.5.2): 2 + 1 + 3 + 2 + 2 + 1 + 5 bits.
    write_field(sink, 0b00U, 2U);
    write_field(sink, codes.present ? 1U : 0U, 1U);
    write_field(sink, codes.predictor, 3U);
    write_field(sink, codes.mapper, 2U);
    write_field(sink, cip_block_code(p.block_size), 2U);
    write_field(sink, codes.positive ? 1U : 0U, 1U);
    write_field(sink, p.resolution - 1U, 5U);
    // Entropy Coder subfield (6.3.3.5.3): 2 + 2 + 12 bits.
    write_field(sink, 0b01U, 2U);
    write_field(sink, resolution_range_code(p.resolution), 2U);
    write_field(sink, fields.cds_per_packet - 1U, 12U);
    if (extended_required(p)) {
        // Extended Parameters subfield (6.3.3.5.5): 2 + 2 + 4 + 1 + 1 + 2 + 4 bits.
        write_field(sink, 0b11U, 2U);
        write_field(sink, 0U, 2U);
        write_field(sink, extended_block_code(p.block_size), 4U);
        write_field(sink, 0U, 1U);
        write_field(sink, p.restricted ? 1U : 0U, 1U);
        write_field(sink, 0U, 2U);
        write_field(sink, (p.reference_interval - 1U) / 256U, 4U);
    }
}

namespace internal {

/// @param[in] code the 4-bit block size field of the Extended Parameters subfield.
/// @param[out] block_size written when the result is Ok.
/// @return Status::Ok for 0000 to 0011, Status::Unsupported for 1111 (application specific),
///         Status::InvalidCodedData for the reserved codes.
[[nodiscard]] constexpr Status extended_block_size(unsigned code,
                                                   std::uint32_t &block_size) noexcept {
    if (code == 0b1111U) {
        return Status::Unsupported;
    }
    if (code > 0b0011U) {
        return Status::InvalidCodedData;
    }
    block_size = block_size_of_code(code);
    return Status::Ok;
}

/// Reads the fields that every CIP has: the Grouping Data Length, the CTI, the Reference Sample
/// Interval and the Preprocessor and Entropy Coder subfields (kCipBaseBits bits).
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in,out] source the stream, at the first bit of the Source Data Field.
/// @param[out] found receives what is read, with the block size of the Preprocessor subfield (the
///             code 10 is 32 until the Extended Parameters subfield says more).
/// @param[out] block_code the 2-bit block size code of the Preprocessor subfield.
/// @return Status::Ok, Status::InvalidCodedData or Status::Unsupported as read_cip_fields.
template <typename Source>
[[nodiscard]] Status read_base_fields(Source &source, CipFields &found,
                                      unsigned &block_code) noexcept {
    const std::uint64_t reserved_grouping = read_field(source, 4U);
    const std::uint64_t packets = read_field(source, 12U) + 1U;
    const std::uint64_t technique = read_field(source, 8U);
    const std::uint64_t interval_low = read_field(source, 8U);
    const std::uint64_t first_header = read_field(source, 2U);
    PreprocessorCodes codes;
    codes.present = read_field(source, 1U) != 0U;
    codes.predictor = static_cast<unsigned>(read_field(source, 3U));
    codes.mapper = static_cast<unsigned>(read_field(source, 2U));
    block_code = static_cast<unsigned>(read_field(source, 2U));
    codes.positive = read_field(source, 1U) != 0U;
    const std::uint64_t resolution = read_field(source, 5U) + 1U;
    const std::uint64_t second_header = read_field(source, 2U);
    const std::uint64_t range = read_field(source, 2U);
    const std::uint64_t cds = read_field(source, 12U) + 1U;
    if (reserved_grouping != 0U || first_header != 0b00U || second_header != 0b01U ||
        technique > 1U || range != resolution_range_code(static_cast<std::uint32_t>(resolution))) {
        return Status::InvalidCodedData;
    }
    const Status status =
        mode_of(codes, kCipIgnoresCodesWhenAbsent, found.params.preprocessor, found.params.sense);
    if (status != Status::Ok) {
        return status;
    }
    if (block_code == 0b11U) {
        return Status::Unsupported;
    }
    found.packet_count = static_cast<std::uint32_t>(packets);
    found.technique = static_cast<CompressionTechnique>(technique);
    found.cds_per_packet = static_cast<std::uint32_t>(cds);
    found.params.resolution = static_cast<std::uint32_t>(resolution);
    found.params.reference_interval = static_cast<std::uint32_t>(interval_low) + 1U;
    found.params.block_size = block_size_of_code(block_code);
    return Status::Ok;
}

/// Reads the Extended Parameters subfield (16 bits), whose first two bits '11' were peeked but not
/// consumed, into the parameters.
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in,out] source the stream, at the first bit of the subfield.
/// @param[in] block_code the block size code of the Preprocessor subfield.
/// @param[in,out] found receives the block size, the set and the rest of r.
/// @return Status::Ok, Status::InvalidCodedData or Status::Unsupported as read_cip_fields.
template <typename Source>
[[nodiscard]] Status read_extended_fields(Source &source, unsigned block_code,
                                          CipFields &found) noexcept {
    source.skip_bits(2U);
    const std::uint64_t reserved_a = read_field(source, 2U);
    const auto extended_code = static_cast<unsigned>(read_field(source, 4U));
    const std::uint64_t reserved_b = read_field(source, 1U);
    const std::uint64_t restricted = read_field(source, 1U);
    const std::uint64_t reserved_c = read_field(source, 2U);
    const std::uint64_t interval_high = read_field(source, 4U);
    if (reserved_a != 0U || reserved_b != 0U || reserved_c != 0U) {
        return Status::InvalidCodedData;
    }
    std::uint32_t block_size = 0U;
    const Status status = extended_block_size(extended_code, block_size);
    if (status != Status::Ok) {
        return status;
    }
    // The two subfields tell the block size twice; they must agree (8, 16, 32 or 64).
    if (cip_block_code(block_size) != block_code) {
        return Status::InvalidCodedData;
    }
    found.params.block_size = block_size;
    found.params.restricted = restricted != 0U;
    found.params.reference_interval += static_cast<std::uint32_t>(interval_high) * 256U;
    return Status::Ok;
}

} // namespace internal

/// @req 6.3.3 Reads the fields and checks every reserved field, the presence rule of the Extended
/// Parameters subfield, and that the fields agree with each other (the block size of the two
/// subfields, the data resolution range with n).
///
/// The subfields are read in the order that 6.3.3.5.1.1 gives. What follows the last
/// subfield, if the field has more bits, must be an ICS: source.bit_count() is then its first bit.
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in,out] source the stream, at the first bit of the Source Data Field.
/// @param[in] total_bits the bits of the Source Data Field, including any ICS.
/// @param[out] fields written only when the result is Ok.
/// @return Status::Ok; Status::TruncatedData when total_bits is too small for the fields;
///         Status::InvalidCodedData for what is not allowed; Status::Unsupported for an
///         application-specific predictor, mapper or block size.
template <typename Source>
[[nodiscard]] Status read_cip_fields(Source &source, std::uint64_t total_bits,
                                     CipFields &fields) noexcept {
    static_assert(is_bit_source<Source>::value, "Source must be a bit source");
    if (total_bits < kCipBaseBits) {
        return Status::TruncatedData;
    }
    const std::uint64_t start = source.bit_count();
    CipFields found;
    unsigned block_code = 0U;
    Status status = internal::read_base_fields(source, found, block_code);
    if (status != Status::Ok) {
        return status;
    }
    std::uint64_t left = total_bits - kCipBaseBits;
    if (left == 1U) {
        return Status::TruncatedData;
    }
    if (left >= 2U && source.peek_bits(2U) == 0b11U) {
        if (left < kCipExtendedBits) {
            return Status::TruncatedData;
        }
        status = internal::read_extended_fields(source, block_code, found);
        if (status != Status::Ok) {
            return status;
        }
        left -= kCipExtendedBits;
        // "If none of the conditions holds, the subfield shall not be included".
        if (!extended_required(found.params)) {
            return Status::InvalidCodedData;
        }
    } else if (block_code == 0b10U) {
        return Status::InvalidCodedData; // J = 32 or 64 needs the Extended Parameters subfield
    }
    if (left == 1U) {
        return Status::TruncatedData;
    }
    if (left >= 2U) {
        if (source.peek_bits(2U) != 0b10U) {
            return Status::InvalidCodedData; // only an ICS can follow
        }
        found.has_ics = true;
    }
    internal::assert_precondition(source.bit_count() - start == cip_fields_bits(found.params));
    internal::assert_precondition(validate_cip_fields(found) == Status::Ok);
    fields = found;
    return Status::Ok;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_CIP_FIELDS_HPP
