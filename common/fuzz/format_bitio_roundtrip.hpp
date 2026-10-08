// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_bitio_roundtrip, described once for the harness (parse) and for the sample
// generator (serialize).
//
//   header   1 byte   slack = byte % 12; bit 4 selects the one-call end mark
//   tail     rest     up to 4096 records, one operation each. A record starts with an opcode
//                     byte (kind = opcode % 6, variant = (opcode / 6) % 4) followed by the
//                     operands of its kind:
//                       Bit     offset 1, 1 byte   the bit is its lowest bit              (2 bytes)
//                       Field   offset 1, 1 byte   width = byte % 57
//                               offset 2, 7 bytes  value, little endian, masked to width  (9 bytes)
//                       Align   no operands                                               (1 byte)
//                       Signed  as Field
//                       Unary   offset 1, 1 byte   count of zero bits, 0..255             (2 bytes)
//                       Bytes   offset 1, 1 byte   length = byte % 17
//                               offset 2, length   the bytes                  (2 + length bytes)
//                     A byte past the end of the input reads as zero.
//
// Meaning of kinds and variants: see fuzz_bitio_roundtrip.cpp.
#ifndef COMMON_FUZZ_FORMAT_BITIO_ROUNDTRIP_HPP
#define COMMON_FUZZ_FORMAT_BITIO_ROUNDTRIP_HPP

#include "format_field.hpp"

#include <utility>

namespace inputfmt::bitio_roundtrip {

inline constexpr Field kHeader{.offset = 0, .size = 1};
inline constexpr std::size_t kHeaderSize = 1;
static_assert(tiles(std::array{kHeader}, kHeaderSize));
inline constexpr unsigned kSlackModulus = 12;
inline constexpr unsigned kOneCallMarkBit = 16;
static_assert(kSlackModulus <= kOneCallMarkBit); // the mark bit is above the slack range
static_assert(kOneCallMarkBit <= max_value(kHeader));
inline constexpr std::size_t kMaxOps = 4096;

inline constexpr Field kOpcode{.offset = 0, .size = 1};
inline constexpr unsigned kKindCount = 6;
inline constexpr unsigned kVariantCount = 4;
static_assert(kKindCount * kVariantCount <= max_value(kOpcode) + 1);

inline constexpr unsigned kWidthModulus = 57; ///< field width = byte % 57
inline constexpr unsigned kMaxWidth = 56;
inline constexpr unsigned kLengthModulus = 17; ///< bytes length = byte % 17
inline constexpr unsigned kMaxBytes = 16;
static_assert(kWidthModulus - 1 == kMaxWidth);
static_assert(kLengthModulus - 1 == kMaxBytes);

// Operand fields, relative to the start of the record (the opcode is at offset 0).
inline constexpr Field kBitOperand{.offset = 1, .size = 1};
inline constexpr std::size_t kBitRecordSize = 2;
static_assert(tiles(std::array{kOpcode, kBitOperand}, kBitRecordSize));

inline constexpr Field kWidth{.offset = 1, .size = 1};
inline constexpr Field kValue{.offset = 2, .size = 7};
inline constexpr std::size_t kFieldRecordSize = 9;
static_assert(tiles(std::array{kOpcode, kWidth, kValue}, kFieldRecordSize));
static_assert(max_value(kValue) >= (std::uint64_t{1} << kMaxWidth) - 1U);

inline constexpr std::size_t kAlignRecordSize = 1;
static_assert(tiles(std::array{kOpcode}, kAlignRecordSize));

inline constexpr Field kUnaryCount{.offset = 1, .size = 1};
inline constexpr std::size_t kUnaryRecordSize = 2;
static_assert(tiles(std::array{kOpcode, kUnaryCount}, kUnaryRecordSize));
inline constexpr std::uint64_t kMaxUnary = max_value(kUnaryCount);

inline constexpr Field kBytesLength{.offset = 1, .size = 1};
inline constexpr std::size_t kBytesFixedSize = 2; ///< the bytes follow at this offset
static_assert(tiles(std::array{kOpcode, kBytesLength}, kBytesFixedSize));
static_assert(kLengthModulus <= max_value(kBytesLength) + 1);

enum class Kind : std::uint8_t { Bit, Field, Align, Signed, Unary, Bytes };
static_assert(static_cast<unsigned>(Kind::Bytes) + 1 == kKindCount);

/// One operation. n is the field width (1 for Bit, the padding width for Align once the plan
/// resolves it, 0 here); value the field value, the bit, or the unary count.
struct Op {
    Kind kind;
    unsigned n;
    std::uint64_t value;
    unsigned variant;
    std::vector<std::uint8_t> bytes;
    bool operator==(const Op &) const = default;
};

struct Header {
    unsigned slack; ///< 0..11
    bool one_call_mark;
    bool operator==(const Header &) const = default;
};

struct Input {
    Header header;
    std::vector<Op> ops;
    bool operator==(const Input &) const = default;
};

/// @param[in] kind an operation kind.
/// @return the size of its record when it has no variable part.
[[nodiscard]] constexpr std::size_t fixed_size(Kind kind) noexcept {
    switch (kind) {
    case Kind::Bit:
        return kBitRecordSize;
    case Kind::Field:
    case Kind::Signed:
        return kFieldRecordSize;
    case Kind::Align:
        return kAlignRecordSize;
    case Kind::Unary:
        return kUnaryRecordSize;
    case Kind::Bytes:
        break;
    }
    return kBytesFixedSize;
}

/// Parses any byte string. Total: nothing makes it fail.
///
/// @param[in] data the input, possibly empty.
/// @return the header and the operations; field values are masked to their width.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    const std::uint64_t head = get(data, 0, kHeader);
    Input in{.header = {.slack = static_cast<unsigned>(head % kSlackModulus),
                        .one_call_mark = (head & kOneCallMarkBit) != 0},
             .ops = {}};
    std::size_t base = kHeaderSize;
    while (base < data.size() && in.ops.size() < kMaxOps) {
        const std::uint64_t opcode = get(data, base, kOpcode);
        Op op{.kind = static_cast<Kind>(opcode % kKindCount),
              .n = 0,
              .value = 0,
              .variant = static_cast<unsigned>((opcode / kKindCount) % kVariantCount),
              .bytes = {}};
        std::size_t size = fixed_size(op.kind);
        switch (op.kind) {
        case Kind::Bit:
            op.n = 1;
            op.value = get(data, base, kBitOperand) & 1U;
            break;
        case Kind::Field:
        case Kind::Signed:
            op.n = static_cast<unsigned>(get(data, base, kWidth) % kWidthModulus);
            op.value = get(data, base, kValue) & ((std::uint64_t{1} << op.n) - 1U);
            break;
        case Kind::Unary:
            op.value = get(data, base, kUnaryCount);
            break;
        case Kind::Bytes: {
            const std::size_t length = get(data, base, kBytesLength) % kLengthModulus;
            for (std::size_t i = 0; i < length; ++i) {
                op.bytes.push_back(
                    static_cast<std::uint8_t>(get(data, base, Field{kBytesFixedSize + i, 1})));
            }
            size += length;
            break;
        }
        case Kind::Align:
            break;
        }
        in.ops.push_back(std::move(op));
        base += size;
    }
    return in;
}

/// Serializes an input in canonical form (opcode = kind + 6 * variant, slack and mark in the
/// smallest header byte that parses back to them). Aborts on out-of-range fields.
///
/// @param[in] in the header and the operations; n must be 1 for Bit and 0 for Align and Unary.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.header.slack < kSlackModulus && in.ops.size() <= kMaxOps);
    unsigned head = in.header.slack;
    while (((head & kOneCallMarkBit) != 0) != in.header.one_call_mark) {
        head += kSlackModulus;
    }
    require(head <= max_value(kHeader));
    std::vector<std::uint8_t> out;
    put(out, 0, kHeader, head);
    for (const Op &op : in.ops) {
        const std::size_t base = out.size();
        require(op.variant < kVariantCount);
        put(out, base, kOpcode, static_cast<unsigned>(op.kind) + kKindCount * op.variant);
        switch (op.kind) {
        case Kind::Bit:
            require(op.n == 1);
            put(out, base, kBitOperand, op.value);
            break;
        case Kind::Field:
        case Kind::Signed:
            require(op.n <= kMaxWidth && op.value <= (std::uint64_t{1} << op.n) - 1U);
            put(out, base, kWidth, op.n);
            put(out, base, kValue, op.value);
            break;
        case Kind::Unary:
            put(out, base, kUnaryCount, op.value);
            break;
        case Kind::Bytes:
            require(op.bytes.size() <= kMaxBytes);
            put(out, base, kBytesLength, op.bytes.size());
            for (std::size_t i = 0; i < op.bytes.size(); ++i) {
                put(out, base, Field{kBytesFixedSize + i, 1}, op.bytes[i]);
            }
            break;
        case Kind::Align:
            break;
        }
    }
    return out;
}

} // namespace inputfmt::bitio_roundtrip

#endif // COMMON_FUZZ_FORMAT_BITIO_ROUNDTRIP_HPP
