// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CCSDS121_HPP
#define CCSDS121X0B3_CCSDS121_HPP

// The public interface of the library: CCSDS 121.0-B-3 lossless compression of samples to the
// file format of section 7 and to the packets of section 5.3 and the CIP of section 6, and the
// inverse (C++23). Memory is the caller's; errors are values (std::expected). The standard
// specifies the compressor: the decompression functions are derived from it
// (core/block_decoder.hpp).
//
// Samples are given as std::int64_t values of n bits, unsigned or two's complement
// (sample_layout.hpp reads and writes them as octets). The input is padded to whole blocks inside
// the functions (2.2, padding_sample); the padding is not part of what the decompressor delivers,
// which is told the number of samples N (the file header holds it, a packet needs it a
// priori, 5.3.2.2 f).
//
// File format (section 7): compress_file and decompress_file.
// Packets (5.3): compress_packet and decompress_packet, one call per packet (the primary header
// and the secondary header are those of the Space Packet Protocol and are not handled here).
// CIP (section 6): write_cip and read_cip, the bytes of its Source Data Field.

#include <ccsds121x0b3/bit_stream_adapters.hpp>
#include <ccsds121x0b3/core/block_decoder.hpp>
#include <ccsds121x0b3/core/block_encoder.hpp>
#include <ccsds121x0b3/core/cip_fields.hpp>
#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/file_header.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/packetizer.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/predictor.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/error.hpp>
#include <ccsds121x0b3/sample_layout.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds121 {

namespace internal {

/// @param[in] params valid parameters.
/// @param[in] samples any samples.
/// @return whether every sample is in the range of n bits and the sense.
[[nodiscard]] inline bool all_in_range(const Params &params,
                                       std::span<const std::int64_t> samples) noexcept {
    const std::int64_t low = sample_min(params.resolution, params.sense);
    const std::int64_t high = sample_max(params.resolution, params.sense);
    return std::ranges::all_of(
        samples, [low, high](std::int64_t x) noexcept { return x >= low && x <= high; });
}

/// @param[in] bytes a string of bits that starts at the first bit of the first byte.
/// @param[in] first_bit the number of bits that were read; at most 8 * bytes.size().
/// @return whether every bit from first_bit to the end of the bytes is zero (the fill bits).
[[nodiscard]] inline bool fill_is_zero(std::span<const std::uint8_t> bytes,
                                       std::uint64_t first_bit) noexcept {
    const auto whole = static_cast<std::size_t>(first_bit / 8U);
    const auto used = static_cast<unsigned>(first_bit % 8U);
    if (used != 0U && (bytes[whole] & (0xFFU >> used)) != 0U) {
        return false;
    }
    const std::size_t from = whole + (used != 0U ? 1U : 0U);
    return std::ranges::all_of(bytes.subspan(from),
                               [](std::uint8_t b) noexcept { return b == 0U; });
}

} // namespace internal

/// @param[in] params valid parameters.
/// @param[in] sample_count N, 1 to 2^48.
/// @param[in] word_size B, 1 to 8.
/// @return an upper bound of the size in bytes of the file that compress_file makes: the header
///         and, for every block, the longest coded data set that the selection of 3.7 can choose
///         (the no-compression option, with the longest ID).
// NOLINTBEGIN(bugprone-easily-swappable-parameters): N and then B
[[nodiscard]] constexpr std::uint64_t
max_file_bytes(const Params &params, std::uint64_t sample_count, std::uint32_t word_size) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const std::uint64_t blocks = (sample_count + params.block_size - 1U) / params.block_size;
    const std::uint64_t block_bits =
        kMaxIdWidth + std::uint64_t{params.block_size} * params.resolution;
    return file_size_bytes(8U * std::uint64_t{kFileHeaderBytes} + blocks * block_bits, word_size);
}

/// @param[in] coded_bytes the size of the coded data (a file, or a packet data field).
/// @return an upper bound of the number of samples that coded data of that size can hold. The
///         shortest coded data set has 7 bits (an ID of 2 bits and the ROS codeword of 5, table
///         3-2) and covers at most 64 blocks of 64 samples (3.5.2), so a header that claims more
///         samples than this is refused before any memory is asked for them.
[[nodiscard]] constexpr std::uint64_t max_decodable_samples(std::uint64_t coded_bytes) noexcept {
    return (coded_bytes * 8U / 7U + 1U) * kSegmentBlocks * kMaxBlockSize;
}

/// @req 7.2 Compresses samples to a file: the header of 7.2.2, the CDSes of the samples, and fill
/// bits of zero up to a multiple of B bytes of the whole file (7.2.3.2).
///
/// @param[in] params the parameters.
/// @param[in] word_size B, the Output Word Size in bytes, 1 to 8.
/// @param[in] samples the N input samples, 1 to 2^48 of them.
/// @param[out] out receives the file; at least max_file_bytes() octets are always enough.
/// @return the size of the file in bytes; Error::InvalidParameter for parameters, B or N that the
///         standard does not allow, Error::InvalidSamples for a sample outside the range of n
///         bits, or Error::OutputOverflow when the file does not fit (the content of `out` is then
///         not meaningful).
[[nodiscard]] inline std::expected<std::size_t, Error>
compress_file(const Params &params, std::uint32_t word_size, std::span<const std::int64_t> samples,
              std::span<std::uint8_t> out) noexcept {
    FileHeader header;
    header.params = params;
    header.word_size = word_size;
    header.sample_count = samples.size();
    if (validate_file_header(header) != Status::Ok) {
        return std::unexpected(Error::InvalidParameter);
    }
    if (!internal::all_in_range(params, samples)) {
        return std::unexpected(Error::InvalidSamples);
    }
    PackerSink sink(out);
    write_file_header(sink, header);
    BlockEncoder encoder;
    encoder.init(params);
    for (const std::int64_t x : samples) {
        encoder.push_sample(sink, x);
    }
    const std::int64_t padding = padding_sample(params.preprocessor, samples.back());
    while (!encoder.at_block_boundary()) {
        encoder.push_sample(sink, padding);
    }
    encoder.finish(sink);
    const std::uint64_t bits = sink.bit_count();
    const std::uint64_t total = file_size_bytes(bits, word_size);
    if (total > out.size()) {
        return std::unexpected(Error::OutputOverflow);
    }
    sink.finish();
    std::fill(out.begin() + static_cast<std::ptrdiff_t>((bits + 7U) / 8U),
              out.begin() + static_cast<std::ptrdiff_t>(total), std::uint8_t{0});
    return static_cast<std::size_t>(total);
}

/// @req 7.2.2 Reads the file header.
///
/// @param[in] bytes the file, or its first 12 bytes.
/// @return what the header says; Error::TruncatedData for fewer than 12 bytes,
///         Error::InvalidCodedData for a reserved field that is not zero or contradicting fields,
///         or Error::Unsupported for an application-specific predictor or mapper.
[[nodiscard]] inline std::expected<FileHeader, Error>
parse_file_header(std::span<const std::uint8_t> bytes) noexcept {
    UnpackerSource source(bytes);
    FileHeader header;
    const Status status = read_file_header(source, header);
    if (status != Status::Ok) {
        return std::unexpected(to_error(status));
    }
    return header;
}

/// What decompress_file found.
struct DecodedFile {
    FileHeader header;      ///< the header of the file
    std::size_t bytes = 0U; ///< the size of the file; what follows in the input is not used
};

/// @req 7.2 G120 5.4 Decompresses a file (derived from the compressor). Reads the
/// header, decodes N samples, and checks that the fill bits up to the next multiple of B bytes of
/// the file are zero. Anything after the file is not looked at, so files may follow one another
/// (G120 5.4).
///
/// @param[in] bytes the file, followed by anything.
/// @param[out] samples room for N samples (the header says N; parse_file_header can be asked
/// first);
///             the first N are written; after an error their content is not meaningful.
/// @return the header and the size of the file; the errors of parse_file_header,
///         Error::OutputOverflow when there is not room for N samples (nothing is decoded),
///         Error::TruncatedData when the file ends too early, or Error::InvalidCodedData for bits
///         that no compressor writes, or a fill bit that is not zero.
[[nodiscard]] inline std::expected<DecodedFile, Error>
decompress_file(std::span<const std::uint8_t> bytes, std::span<std::int64_t> samples) noexcept {
    UnpackerSource source(bytes);
    DecodedFile file;
    Status status = read_file_header(source, file.header);
    if (status != Status::Ok) {
        return std::unexpected(to_error(status));
    }
    if (samples.size() < file.header.sample_count) {
        return std::unexpected(Error::OutputOverflow);
    }
    BlockDecoder decoder;
    decoder.init(file.header.params, file.header.sample_count);
    std::size_t at = 0U;
    while (decoder.samples_left() != 0U) {
        status = decoder.next_sample(source, samples[at]);
        if (status != Status::Ok) {
            return std::unexpected(to_error(status));
        }
        at += 1U;
    }
    const std::uint64_t total = file_size_bytes(source.bit_count(), file.header.word_size);
    if (total > bytes.size()) {
        return std::unexpected(Error::TruncatedData);
    }
    if (!internal::fill_is_zero(bytes.first(static_cast<std::size_t>(total)), source.bit_count())) {
        return std::unexpected(Error::InvalidCodedData);
    }
    file.bytes = static_cast<std::size_t>(total);
    return file;
}

/// What compress_packet made.
struct PacketSize {
    std::size_t bytes = 0U;     ///< the octets of the packet data field
    std::uint64_t samples = 0U; ///< the input samples that it covers (all but the last block
                                ///< are a whole number of blocks)
};

/// @req 5.3 Compresses the start of the rest of the input to the Source Packet Data Field of one
/// packet: l CDSes, the first with the reference sample, then fill bits of zero up to a byte
/// boundary (5.3.2.1 d, e). The primary header and the secondary header are the caller's.
///
/// @param[in] params the parameters.
/// @param[in] cds_per_packet l, 1 to 4096.
/// @param[in] samples the samples of the rest of the input, at least one. The last packet is the
/// one
///            that covers them all.
/// @param[out] out receives the packet data field.
/// @return the size and what it covers; Error::InvalidParameter, Error::InvalidSamples for a sample
///         outside the range of n bits among those that the packet can cover, or
///         Error::OutputOverflow when it does not fit (the content of `out` is then not
///         meaningful).
[[nodiscard]] inline std::expected<PacketSize, Error>
compress_packet(const Params &params, std::uint32_t cds_per_packet,
                std::span<const std::int64_t> samples, std::span<std::uint8_t> out) noexcept {
    if (validate_params(params) != Status::Ok || cds_per_packet < kMinCdsPerPacket ||
        cds_per_packet > kMaxCdsPerPacket || samples.empty()) {
        return std::unexpected(Error::InvalidParameter);
    }
    // A CDS covers at most 64 blocks (a segment), so a packet covers at most this many samples.
    const std::uint64_t reach = std::uint64_t{cds_per_packet} * kSegmentBlocks * params.block_size;
    const std::span<const std::int64_t> window =
        samples.first(std::min<std::uint64_t>(reach, samples.size()));
    if (!internal::all_in_range(params, window)) {
        return std::unexpected(Error::InvalidSamples);
    }
    PackerSink sink(out);
    PacketSize size;
    size.samples =
        encode_packet(params, cds_per_packet,
                      ArrayView<const std::int64_t>(samples.data(), samples.size()), sink);
    if (sink.overflowed()) {
        return std::unexpected(Error::OutputOverflow);
    }
    sink.finish();
    size.bytes = static_cast<std::size_t>((sink.bit_count() + 7U) / 8U);
    return size;
}

/// @req 5.3.2 G120 5.4 Decompresses one packet data field (derived). The number of samples that
/// are left in the input is a priori information (5.3.2.2 f).
///
/// @param[in] params the parameters.
/// @param[in] cds_per_packet l, 1 to 4096.
/// @param[in] samples_left the samples of the rest of the input, at least one.
/// @param[in] packet exactly the packet data field: the CDSes and then fill bits, which must all be
///            zero (more than seven are accepted, as the note of 5.3.2.1 allows for an even number
///            of bytes).
/// @param[out] out room for samples_left samples; the first ones that the packet holds are written.
/// @return the number of samples of the packet; Error::InvalidParameter, Error::OutputOverflow when
///         there is not room for samples_left samples, Error::TruncatedData, or
///         Error::InvalidCodedData for bits that no compressor writes or a fill bit that is not
///         zero.
[[nodiscard]] inline std::expected<std::uint64_t, Error>
decompress_packet(const Params &params, std::uint32_t cds_per_packet, std::uint64_t samples_left,
                  std::span<const std::uint8_t> packet, std::span<std::int64_t> out) noexcept {
    if (validate_params(params) != Status::Ok || cds_per_packet < kMinCdsPerPacket ||
        cds_per_packet > kMaxCdsPerPacket || samples_left == 0U) {
        return std::unexpected(Error::InvalidParameter);
    }
    if (out.size() < samples_left) {
        return std::unexpected(Error::OutputOverflow);
    }
    UnpackerSource source(packet);
    std::uint64_t produced = 0U;
    const Status status = decode_packet(params, cds_per_packet, samples_left, source,
                                        ArrayView<std::int64_t>(out.data(), out.size()), produced);
    if (status != Status::Ok) {
        return std::unexpected(to_error(status));
    }
    // A decoder that returns Status::Ok has not read past the end (BlockDecoder checks).
    internal::assert_at_most(source.bit_count(), std::uint64_t{packet.size()} * 8U);
    if (!internal::fill_is_zero(packet, source.bit_count())) {
        return std::unexpected(Error::InvalidCodedData);
    }
    return produced;
}

/// @req 6.3.3 Writes the Source Data Field of a CIP: its fields and then the ICS, if any.
///
/// @param[in] fields the fields.
/// @param[in] ics the Instrument Configuration Subfield, mission specific: empty, or octets whose
///            first two bits are '10' (6.3.3.5.4).
/// @param[out] out receives the field.
/// @return the size in bytes; Error::InvalidParameter for fields that are not valid or an ICS whose
///         header bits are not '10', or Error::OutputOverflow.
[[nodiscard]] inline std::expected<std::size_t, Error>
write_cip(const CipFields &fields, std::span<const std::uint8_t> ics,
          std::span<std::uint8_t> out) noexcept {
    if (validate_cip_fields(fields) != Status::Ok || (!ics.empty() && (ics[0] >> 6U) != 0b10U)) {
        return std::unexpected(Error::InvalidParameter);
    }
    const std::size_t field_bytes = cip_fields_bits(fields.params) / 8U;
    if (out.size() < field_bytes + ics.size()) {
        return std::unexpected(Error::OutputOverflow);
    }
    PackerSink sink(out.first(field_bytes));
    write_cip_fields(sink, fields);
    sink.finish();
    std::ranges::copy(ics, out.begin() + static_cast<std::ptrdiff_t>(field_bytes));
    return field_bytes + ics.size();
}

/// What read_cip found.
struct CipField {
    CipFields fields;
    std::span<const std::uint8_t> ics; ///< the octets after the fields, a view of the input
};

/// @req 6.3.3 Reads the Source Data Field of a CIP.
///
/// @param[in] bytes exactly the Source Data Field.
/// @return the fields and the ICS; Error::TruncatedData, Error::InvalidCodedData or
///         Error::Unsupported as read_cip_fields.
[[nodiscard]] inline std::expected<CipField, Error>
read_cip(std::span<const std::uint8_t> bytes) noexcept {
    UnpackerSource source(bytes);
    CipField found;
    const Status status = read_cip_fields(source, std::uint64_t{bytes.size()} * 8U, found.fields);
    if (status != Status::Ok) {
        return std::unexpected(to_error(status));
    }
    found.ics = bytes.subspan(static_cast<std::size_t>(source.bit_count() / 8U));
    return found;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CCSDS121_HPP
