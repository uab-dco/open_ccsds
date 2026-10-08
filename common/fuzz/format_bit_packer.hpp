// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_bit_packer, described once for the harness (parse) and for the sample
// generator (serialize).
//
//   header   3 bytes  offset 0: sink capacity selector = byte % 19
//                     offset 1: bits cut from the end of the stream = byte % 193
//                     offset 2: read width skew = byte % 65
//   tail     rest     up to 4096 records, one field each. A record starts with one byte b:
//                     width = b % 65, and the field is consumed without peeking first when
//                     (b / 65) is odd. Then ceil(width / 8) bytes: the value, little endian,
//                     masked to width.
//   A byte past the end of the input reads as zero.
//
// Meaning of the header fields: see fuzz_bit_packer.cpp.
#ifndef COMMON_FUZZ_FORMAT_BIT_PACKER_HPP
#define COMMON_FUZZ_FORMAT_BIT_PACKER_HPP

#include "format_field.hpp"

namespace inputfmt::bit_packer {

inline constexpr Field kCapacity{.offset = 0, .size = 1};
inline constexpr Field kCut{.offset = 1, .size = 1};
inline constexpr Field kSkew{.offset = 2, .size = 1};
inline constexpr std::size_t kHeaderSize = 3;
static_assert(tiles(std::array{kCapacity, kCut, kSkew}, kHeaderSize));
inline constexpr unsigned kCapacityModulus = 19;
inline constexpr unsigned kCutModulus = 193;
inline constexpr unsigned kWidthModulus = 65; // widths 0 to 64
static_assert(kCapacityModulus <= max_value(kCapacity) + 1);
static_assert(kCutModulus <= max_value(kCut) + 1);
static_assert(kWidthModulus <= max_value(kSkew) + 1);

inline constexpr Field kOp{.offset = 0, .size = 1};
inline constexpr std::size_t kOpSize = 1;
static_assert(tiles(std::array{kOp}, kOpSize));
static_assert(2 * kWidthModulus <= max_value(kOp) + 1);
inline constexpr std::size_t kMaxRecords = 4096;

/// @param[in] width field width, 0 to 64.
/// @return a mask of the width least significant bits.
[[nodiscard]] constexpr std::uint64_t mask(unsigned width) noexcept {
    return width >= 64U ? ~std::uint64_t{0} : (std::uint64_t{1} << width) - 1U;
}

/// One field.
struct Record {
    unsigned width;      ///< 0 to 64
    bool peek;           ///< peek before consuming it
    std::uint64_t value; ///< below 2^width
    bool operator==(const Record &) const = default;
};

struct Input {
    unsigned capacity; ///< 0 to 18
    unsigned cut;      ///< 0 to 192
    unsigned skew;     ///< 0 to 64
    std::vector<Record> records;
    bool operator==(const Input &) const = default;
};

/// Parses any byte string. Total: nothing makes it fail.
///
/// @param[in] data the input, possibly empty or shorter than the header.
/// @return the header fields and the records.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in{.capacity = static_cast<unsigned>(get(data, 0, kCapacity) % kCapacityModulus),
             .cut = static_cast<unsigned>(get(data, 0, kCut) % kCutModulus),
             .skew = static_cast<unsigned>(get(data, 0, kSkew) % kWidthModulus),
             .records = {}};
    std::size_t at = kHeaderSize;
    while (at < data.size() && in.records.size() < kMaxRecords) {
        const auto op = static_cast<unsigned>(get(data, at, kOp));
        at += kOpSize;
        Record r{.width = op % kWidthModulus, .peek = (op / kWidthModulus) % 2U == 0, .value = 0};
        const std::size_t value_size = (r.width + 7U) / 8U;
        if (value_size > 0) {
            r.value = get(data, at, Field{.offset = 0, .size = value_size}) & mask(r.width);
        }
        at += value_size;
        in.records.push_back(r);
    }
    return in;
}

/// Serializes an input. Aborts on out-of-range fields.
///
/// @param[in] in the header fields and the records.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.capacity < kCapacityModulus && in.cut < kCutModulus && in.skew < kWidthModulus);
    require(in.records.size() <= kMaxRecords);
    std::vector<std::uint8_t> out;
    put(out, 0, kCapacity, in.capacity);
    put(out, 0, kCut, in.cut);
    put(out, 0, kSkew, in.skew);
    for (const Record &r : in.records) {
        require(r.width < kWidthModulus && (r.value & ~mask(r.width)) == 0);
        put(out, out.size(), kOp, r.width + (r.peek ? 0U : kWidthModulus));
        const std::size_t value_size = (r.width + 7U) / 8U;
        if (value_size > 0) {
            put(out, out.size(), Field{.offset = 0, .size = value_size}, r.value);
        }
    }
    return out;
}

} // namespace inputfmt::bit_packer

#endif // COMMON_FUZZ_FORMAT_BIT_PACKER_HPP
