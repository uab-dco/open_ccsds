// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input formats of the harnesses of the block-adaptive coder, described once for the harnesses
// and the case generator. Test code, not library code: the STL is used freely.
//
// All three start with the same header (6 bytes):
//   resolution  1 byte   n = 2 + (value mod 31)
//   block size  1 byte   J = 8 << (value mod 4)
//   interval    2 bytes  r = 1 + (value mod 4096)
//   flags       2 bytes  bit 0: Restricted set of code options; bit 1: raw parameters, that is,
//                        the three fields above are n, J and r as they are, valid or not (and are
//                        reduced as above to make the samples)
//
// fuzz_block_adaptive_roundtrip and fuzz_block_adaptive_reference: the header, then the samples
// as records up to the end of the input (or kMaxSamples samples):
//   kind   1 byte   record type = value mod 4
//   count  2 bytes  number of samples: the value mod 128, or, when its ten top bits are all
//                   ones, 4096 times its 6 low bits, so that long runs are possible and rare
//                   among arbitrary bytes (type 2: the 2-byte value mod 257)
//   then
//     type 0, zeros:    nothing
//     type 1, repeat:   4 bytes, a value, reduced to its n low bits
//     type 2, literal:  1 byte w (reduced mod n + 1), then count values of ceil(w / 8) bytes
//                       each, reduced to their w low bits
//     type 3, maximum:  nothing; every sample is 2^n - 1
//
// fuzz_block_adaptive_decode: the header, then
//   samples  3 bytes  the length of the sequence to decode = value mod (kMaxSamples + 1)
//   the coded data up to the end of the input.
//
// All multi-byte fields are little endian (common/fuzz/format_field.hpp).
#ifndef CCSDS123X0B2_FUZZ_FORMAT_BLOCK_ADAPTIVE_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_BLOCK_ADAPTIVE_HPP

#include <ccsds123x0b2/block_adaptive/params.hpp>

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace format_block_adaptive {

using inputfmt::Field;

inline constexpr Field kResolution{.offset = 0, .size = 1};
inline constexpr Field kBlockSize{.offset = 1, .size = 1};
inline constexpr Field kInterval{.offset = 2, .size = 2};
inline constexpr Field kFlags{.offset = 4, .size = 2};
inline constexpr std::size_t kHeaderSize = 6;
static_assert(inputfmt::tiles(std::array{kResolution, kBlockSize, kInterval, kFlags}, kHeaderSize));

inline constexpr Field kKind{.offset = 0, .size = 1};
inline constexpr Field kCount{.offset = 1, .size = 2};
inline constexpr std::size_t kRecordSize = 3;
static_assert(inputfmt::tiles(std::array{kKind, kCount}, kRecordSize));

inline constexpr Field kSampleCount{.offset = 0, .size = 3};

inline constexpr std::uint64_t kRestrictedFlag = 1;
inline constexpr std::uint64_t kRawFlag = 2;

/// Enough for more than one interval of r = 4096 blocks of the largest size and a bit more.
inline constexpr std::size_t kMaxSamples = std::size_t{4097} * 64;
/// Largest literal record.
inline constexpr std::size_t kMaxLiteral = 256;
/// Largest count stored as it is, and the unit and mark of the long counts.
inline constexpr std::size_t kMaxShortCount = 127;
inline constexpr std::size_t kLongCountUnit = 4096;
inline constexpr std::size_t kLongCountMark = 0xFFC0;
inline constexpr std::size_t kMaxLongUnits = 0xFFFF - kLongCountMark;

enum class RecordType : std::uint8_t { Zeros = 0, Repeat = 1, Literal = 2, Maximum = 3 };

/// The parameters of a case.
struct Header {
    ccsds123::block_adaptive::Params params; ///< possibly invalid when raw
    unsigned sample_bits = 16;               ///< a valid n, which bounds the generated samples
};

/// @param[in] data the whole input.
/// @return its header.
[[nodiscard]] inline Header parse_header(std::span<const std::uint8_t> data) {
    const std::uint64_t n = inputfmt::get(data, 0, kResolution);
    const std::uint64_t j = inputfmt::get(data, 0, kBlockSize);
    const std::uint64_t r = inputfmt::get(data, 0, kInterval);
    const std::uint64_t flags = inputfmt::get(data, 0, kFlags);
    const bool raw = (flags & kRawFlag) != 0;
    Header header;
    header.sample_bits = static_cast<unsigned>(2 + n % 31);
    header.params.resolution = static_cast<std::uint8_t>(raw ? n : header.sample_bits);
    header.params.block_size = static_cast<std::uint8_t>(raw ? j : std::uint64_t{8} << (j % 4));
    header.params.reference_sample_interval = static_cast<std::uint16_t>(raw ? r : 1 + r % 4096);
    header.params.restricted_code_options = (flags & kRestrictedFlag) != 0;
    return header;
}

/// @param[in] bits 0 to 32.
/// @param[in] value any number.
/// @return the low bits of the value.
[[nodiscard]] inline std::uint32_t low_bits(unsigned bits, std::uint64_t value) {
    return static_cast<std::uint32_t>(value & ((std::uint64_t{1} << bits) - 1U));
}

/// @param[in] data the whole input.
/// @param[in] sample_bits the n of the header.
/// @return the samples that the records describe, at most kMaxSamples.
[[nodiscard]] inline std::vector<std::uint32_t> parse_samples(std::span<const std::uint8_t> data,
                                                              unsigned sample_bits) {
    std::vector<std::uint32_t> samples;
    std::size_t at = kHeaderSize;
    while (at < data.size() && samples.size() < kMaxSamples) {
        const auto type = static_cast<RecordType>(inputfmt::get(data, at, kKind) % 4);
        std::size_t count = inputfmt::get(data, at, kCount);
        at += kRecordSize;
        if (type == RecordType::Literal) {
            count %= kMaxLiteral + 1;
            const auto width = static_cast<unsigned>(
                inputfmt::get(data, at, {.offset = 0, .size = 1}) % (sample_bits + 1));
            at += 1;
            const std::size_t bytes = (width + 7U) / 8U;
            const std::size_t room = kMaxSamples - samples.size();
            for (std::size_t i = 0; i < std::min(count, room); ++i) {
                const std::uint64_t value =
                    bytes == 0 ? 0 : inputfmt::get(data, at, {.offset = 0, .size = bytes});
                samples.push_back(low_bits(width, value));
                at += bytes;
            }
            continue;
        }
        count = count >= kLongCountMark ? (count - kLongCountMark) * kLongCountUnit
                                        : count % (kMaxShortCount + 1);
        std::uint32_t value = 0;
        if (type == RecordType::Repeat) {
            value = low_bits(sample_bits, inputfmt::get(data, at, {.offset = 0, .size = 4}));
            at += 4;
        } else if (type == RecordType::Maximum) {
            value = low_bits(sample_bits, ~std::uint64_t{0});
        }
        samples.insert(samples.end(), std::min(count, kMaxSamples - samples.size()), value);
    }
    return samples;
}

/// The case of the decode harness.
struct DecodeCase {
    Header header;
    std::size_t sample_count = 0;
    std::span<const std::uint8_t> stream;
};

/// @param[in] data the whole input.
/// @return the case.
[[nodiscard]] inline DecodeCase parse_decode(std::span<const std::uint8_t> data) {
    DecodeCase result;
    result.header = parse_header(data);
    result.sample_count = static_cast<std::size_t>(inputfmt::get(data, kHeaderSize, kSampleCount) %
                                                   (kMaxSamples + 1));
    const inputfmt::Region tail =
        inputfmt::tail_region(data.size(), kHeaderSize + kSampleCount.size);
    result.stream = data.subspan(tail.start, tail.size);
    return result;
}

// Writers, for the case generator.

/// @param[in] n 2 to 32.
/// @param[in] j 8, 16, 32 or 64.
/// @param[in] r 1 to 4096.
/// @param[in] restricted the Restricted set of code options.
/// @return the header of a case with valid parameters.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline std::vector<std::uint8_t> make_header(unsigned n, unsigned j, unsigned r,
                                                           bool restricted = false) {
    std::vector<std::uint8_t> out;
    inputfmt::require(n >= 2 && n <= 32 && r >= 1 && r <= 4096);
    const unsigned code = j == 8 ? 0U : (j == 16 ? 1U : (j == 32 ? 2U : 3U));
    inputfmt::require((8U << code) == j);
    inputfmt::put(out, 0, kResolution, n - 2);
    inputfmt::put(out, 0, kBlockSize, code);
    inputfmt::put(out, 0, kInterval, r - 1);
    inputfmt::put(out, 0, kFlags, restricted ? kRestrictedFlag : 0);
    return out;
}

/// @param[in] n any byte.
/// @param[in] j any byte.
/// @param[in] r any 16-bit number.
/// @return the header of a case with raw parameters.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline std::vector<std::uint8_t> make_raw_header(unsigned n, unsigned j, unsigned r) {
    std::vector<std::uint8_t> out;
    inputfmt::put(out, 0, kResolution, n);
    inputfmt::put(out, 0, kBlockSize, j);
    inputfmt::put(out, 0, kInterval, r);
    inputfmt::put(out, 0, kFlags, kRawFlag);
    return out;
}

/// Appends a record without payload, or the fixed start of one with payload.
///
/// @param[in,out] out the case.
/// @param[in] type the record type.
/// @param[in] count at most 65535.
inline void put_record(std::vector<std::uint8_t> &out, RecordType type, std::size_t count) {
    const std::size_t at = out.size();
    inputfmt::put(out, at, kKind, static_cast<std::uint64_t>(type));
    inputfmt::put(out, at, kCount, count);
}

/// Appends records of a constant type until they hold count samples.
///
/// @param[in,out] out the case.
/// @param[in] type RecordType::Zeros, Repeat or Maximum.
/// @param[in] count samples to append; any number.
/// @param[in] value the repeated sample, used by RecordType::Repeat only.
inline void put_run(std::vector<std::uint8_t> &out, RecordType type, std::size_t count,
                    std::uint32_t value) {
    while (count > 0) {
        std::size_t part = 0;
        std::size_t stored = 0;
        if (count >= kLongCountUnit) {
            const std::size_t units = std::min(count / kLongCountUnit, kMaxLongUnits);
            part = units * kLongCountUnit;
            stored = kLongCountMark + units;
        } else {
            part = std::min(count, kMaxShortCount);
            stored = part;
        }
        put_record(out, type, stored);
        if (type == RecordType::Repeat) {
            inputfmt::put(out, out.size(), {.offset = 0, .size = 4}, value);
        }
        count -= part;
    }
}

/// @param[in,out] out the case.
/// @param[in] count zero samples to append; any number.
inline void put_zeros(std::vector<std::uint8_t> &out, std::size_t count) {
    put_run(out, RecordType::Zeros, count, 0);
}

/// @param[in,out] out the case.
/// @param[in] count any number; 0 appends nothing.
/// @param[in] value the repeated sample.
inline void put_repeat(std::vector<std::uint8_t> &out, std::size_t count, std::uint32_t value) {
    put_run(out, RecordType::Repeat, count, value);
}

/// @param[in,out] out the case.
/// @param[in] count samples of value 2^n - 1; any number.
inline void put_maximum(std::vector<std::uint8_t> &out, std::size_t count) {
    put_run(out, RecordType::Maximum, count, 0);
}

/// @param[in,out] out the case.
/// @param[in] sample_bits the n of the header.
/// @param[in] samples at most kMaxLiteral values below 2^n.
inline void put_literal(std::vector<std::uint8_t> &out, unsigned sample_bits,
                        const std::vector<std::uint32_t> &samples) {
    inputfmt::require(samples.size() <= kMaxLiteral);
    put_record(out, RecordType::Literal, samples.size());
    inputfmt::put(out, out.size(), {.offset = 0, .size = 1}, sample_bits);
    const std::size_t bytes = (sample_bits + 7U) / 8U;
    for (const std::uint32_t sample : samples) {
        inputfmt::require(low_bits(sample_bits, sample) == sample);
        inputfmt::put(out, out.size(), {.offset = 0, .size = bytes}, sample);
    }
}

/// @param[in] header a header made by make_header() or make_raw_header().
/// @param[in] sample_count the length of the sequence, at most kMaxSamples.
/// @param[in] stream the coded data.
/// @return the case of the decode harness.
[[nodiscard]] inline std::vector<std::uint8_t>
make_decode_case(std::vector<std::uint8_t> header, std::size_t sample_count,
                 const std::vector<std::uint8_t> &stream) {
    inputfmt::require(sample_count <= kMaxSamples);
    inputfmt::put(header, kHeaderSize, kSampleCount, sample_count);
    header.insert(header.end(), stream.begin(), stream.end());
    return header;
}

} // namespace format_block_adaptive

#endif // CCSDS123X0B2_FUZZ_FORMAT_BLOCK_ADAPTIVE_HPP
