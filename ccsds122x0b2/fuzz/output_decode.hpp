// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_decode defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): an arbitrary byte string decoded as a coded
// segment of CCSDS 122.0-B-2 (decode first). Input format:
// format_decode.hpp. The declared number of blocks is limited before decoding (64).
//
// Properties of a stream that decodes: the decoder is deterministic; the bits of the segment up to
// its end position are enough to decode it the same way, and one bit fewer are not; what is known
// about each coefficient is consistent (decode_support.hpp, check_structure); the coefficients,
// coded again with no loss and decoded, are the same coefficients with every bit known, and the
// decoder says that the new segment takes exactly the bytes that the encoder wrote.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_DECODE_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_DECODE_HPP

#include "decode_support.hpp"
#include "format_decode.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

inline constexpr std::uint32_t kDecodeBlockLimit = 64;

/// Misuse of the decoder is refused as a value: a segment of the wrong number of blocks, arrays
/// that are too small, known values that are not valid; and the bit reader says how many bits
/// exist.
///
/// @param[in] stream the bytes of a segment that decodes.
/// @param[in] known the values that it was decoded with.
/// @param[in] d the segment decoded.
inline void check_decode_misuse(std::span<const std::uint8_t> stream,
                                const ccsds122::KnownParts &known, const Decoded &d) {
    using namespace ccsds122;
    constexpr std::uint64_t kAll = std::numeric_limits<std::uint64_t>::max();
    const ArrayView<const std::uint8_t> in(stream.data(), stream.size());
    const std::uint32_t blocks = d.info.setup.part3.segment_blocks;
    std::vector<std::int32_t> storage(segment_buffer_size(blocks + 1U));
    std::vector<std::uint8_t> unknown(segment_buffer_size(blocks));
    std::vector<DecodeBlockState> work(blocks);
    SegmentDecodeInfo info;
    const SegmentBuffer one_more({storage.data(), storage.size()}, blocks + 1U);
    require(decode_segment(in, kAll, known, one_more, {unknown.data(), unknown.size()},
                           {work.data(), work.size()}, info) == Status::InvalidParameter);
    const SegmentBuffer right({storage.data(), storage.size()}, blocks);
    require(decode_segment(in, kAll, known, right, {unknown.data(), unknown.size() - 1U},
                           {work.data(), work.size()}, info) == Status::InsufficientMemory);
    require(decode_segment(in, kAll, known, right, {unknown.data(), unknown.size()},
                           {work.data(), blocks - 1U}, info) == Status::InsufficientMemory);
    KnownParts bad = known;
    bad.part2.seg_byte_limit = 0; // not a limit
    require(decode_segment(in, kAll, bad, right, {unknown.data(), unknown.size()},
                           {work.data(), work.size()}, info) == Status::InvalidParameter);
    const BitReader reader(in, 0, std::uint64_t{stream.size()} * 8U + 100U);
    require(reader.limit() == std::uint64_t{stream.size()} * 8U && !reader.overrun());
}

/// @param[in] in a case.
/// @return the output text.
inline std::string check_decode(const inputfmt::decode::Input &in) {
    constexpr std::uint64_t kAll = std::numeric_limits<std::uint64_t>::max();
    const ccsds122::KnownParts known = inputfmt::decode::known_parts(in);
    const std::span<const std::uint8_t> stream(in.stream);
    const Decoded d = decode(stream, kAll, known, kDecodeBlockLimit);
    if (d.status != ccsds122::Status::Ok) {
        require(d.status == ccsds122::Status::TruncatedData ||
                d.status == ccsds122::Status::InvalidCodedData);
        return d.status == ccsds122::Status::TruncatedData ? "refused: truncated header\n"
                                                           : "refused: invalid data\n";
    }
    if (d.too_large) {
        return "too many blocks\n";
    }
    check_structure(d);
    check_decode_misuse(stream, known, d);
    const ccsds122::SegmentDecodeInfo &info = d.info;
    const std::uint64_t available = std::uint64_t{stream.size()} * 8U;
    const std::uint64_t header_bits = std::uint64_t{info.setup.header_bytes} * 8U;
    // The header is within the data and within SegByteLimit (4.2.3.2.1 a).
    require(std::uint64_t{info.setup.part2.seg_byte_limit} * 8U >= header_bits);
    require(info.end_bit <= available && info.end_bit >= header_bits);
    if (info.end == ccsds122::SegmentEnd::DataEnded) {
        require(info.consumed_bytes == stream.size() && info.end_bit == available);
    } else if (info.end == ccsds122::SegmentEnd::ByteLimit) {
        require(info.consumed_bytes == info.setup.part2.seg_byte_limit);
    } else {
        require(info.consumed_bytes >= (info.end_bit + 7U) / 8U);
    }
    // Deterministic.
    const Decoded again = decode(stream, kAll, known, kDecodeBlockLimit);
    require(again.status == ccsds122::Status::Ok && again.coefficients == d.coefficients &&
            again.unknown == d.unknown && again.info.end_bit == info.end_bit);
    // The bits up to the end position are enough, and one fewer are not.
    if (info.end == ccsds122::SegmentEnd::Complete && info.end_bit > header_bits) {
        const Decoded exact = decode(stream, info.end_bit, known, kDecodeBlockLimit);
        require(exact.status == ccsds122::Status::Ok &&
                exact.info.end == ccsds122::SegmentEnd::Complete &&
                exact.coefficients == d.coefficients && exact.unknown == d.unknown &&
                exact.info.end_bit == info.end_bit);
        const Decoded less = decode(stream, info.end_bit - 1U, known, kDecodeBlockLimit);
        if (info.end_bit - 1U >= header_bits) {
            require(less.status == ccsds122::Status::Ok &&
                    less.info.end == ccsds122::SegmentEnd::DataEnded);
        } else {
            require(less.status == ccsds122::Status::TruncatedData);
        }
    }
    // Coded again with no loss, the coefficients come back whole.
    ccsds122::SegmentResult result;
    const std::vector<std::uint8_t> bytes = reencode(d, result);
    require(!result.truncated && result.total_bytes == bytes.size());
    const Decoded round =
        decode(bytes, kAll, known_of(lossless_params(info.setup)), kDecodeBlockLimit);
    require(round.status == ccsds122::Status::Ok &&
            round.info.end == ccsds122::SegmentEnd::Complete &&
            round.coefficients == d.coefficients && round.info.consumed_bytes == bytes.size());
    for (const std::uint8_t bits : round.unknown) {
        require(bits == 0);
    }
    return describe(d);
}

/// @param[in] input the bytes of a case of fuzz_decode.
/// @return the output of the case.
inline std::string decode_output(std::span<const std::uint8_t> input) {
    return check_decode(inputfmt::decode::parse(input));
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_DECODE_HPP
