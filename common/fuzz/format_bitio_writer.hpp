// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_bitio_writer, described once for the harness (parse) and for the sample
// generator (serialize).
//
//   header   1 byte   capacity of the buffer = byte % 40; bit 7 selects finish_with_end_mark()
//   tail     rest     records, one operation each, until the input ends. A record starts with an
//                     opcode byte (kind = opcode % 8) followed by the operands of its kind:
//                       Bit        offset 1, 1 byte   the bit is its lowest bit            (2
//                       bytes) Bits       offset 1, 1 byte   width = byte % 57
//                                  offset 2, 7 bytes  value, little endian, masked        (9 bytes)
//                       Align      no operands                                             (1 byte)
//                       Bits56     offset 1, 7 bytes  value, little endian (56 bits)      (8 bytes)
//                       Signed     as Bits; the field is a two's complement value
//                       Unary      offset 1, 1 byte   count of zero bits, 0..255           (2
//                       bytes) Bytes      offset 1, 1 byte   length = byte % 12
//                                  offset 2, length   the bytes                 (2 + length bytes)
//                       Zero       no operands: write_bits(0, 0)                           (1 byte)
//                     A byte past the end of the input reads as zero.
//
// Meaning of kinds: see fuzz_bitio_writer.cpp.
#ifndef COMMON_FUZZ_FORMAT_BITIO_WRITER_HPP
#define COMMON_FUZZ_FORMAT_BITIO_WRITER_HPP

#include "format_field.hpp"

#include <utility>

namespace inputfmt::bitio_writer {

inline constexpr Field kHeader{.offset = 0, .size = 1};
inline constexpr std::size_t kHeaderSize = 1;
static_assert(tiles(std::array{kHeader}, kHeaderSize));
inline constexpr unsigned kCapacityModulus = 40;
inline constexpr unsigned kEndMarkBit = 128;
static_assert(kEndMarkBit <= max_value(kHeader));
static_assert(kCapacityModulus - 1U < kEndMarkBit);

inline constexpr Field kOpcode{.offset = 0, .size = 1};
inline constexpr unsigned kKindCount = 8;
static_assert(kKindCount <= max_value(kOpcode) + 1);

inline constexpr unsigned kWidthModulus = 57;
inline constexpr unsigned kMaxWidth = 56;
inline constexpr unsigned kLengthModulus = 12;
inline constexpr unsigned kMaxBytes = 11;
static_assert(kWidthModulus - 1 == kMaxWidth);
static_assert(kLengthModulus - 1 == kMaxBytes);

inline constexpr Field kBitOperand{.offset = 1, .size = 1};
inline constexpr std::size_t kBitRecordSize = 2;
static_assert(tiles(std::array{kOpcode, kBitOperand}, kBitRecordSize));

inline constexpr Field kWidth{.offset = 1, .size = 1};
inline constexpr Field kValue{.offset = 2, .size = 7};
inline constexpr std::size_t kBitsRecordSize = 9;
static_assert(tiles(std::array{kOpcode, kWidth, kValue}, kBitsRecordSize));
static_assert(max_value(kValue) >= (std::uint64_t{1} << kMaxWidth) - 1U);

inline constexpr Field kValue56{.offset = 1, .size = 7};
inline constexpr std::size_t kBits56RecordSize = 8;
static_assert(tiles(std::array{kOpcode, kValue56}, kBits56RecordSize));

inline constexpr std::size_t kAlignRecordSize = 1;
static_assert(tiles(std::array{kOpcode}, kAlignRecordSize));

inline constexpr Field kUnaryCount{.offset = 1, .size = 1};
inline constexpr std::size_t kUnaryRecordSize = 2;
static_assert(tiles(std::array{kOpcode, kUnaryCount}, kUnaryRecordSize));

inline constexpr Field kBytesLength{.offset = 1, .size = 1};
inline constexpr std::size_t kBytesFixedSize = 2;
static_assert(tiles(std::array{kOpcode, kBytesLength}, kBytesFixedSize));

inline constexpr std::size_t kZeroRecordSize = 1;
static_assert(tiles(std::array{kOpcode}, kZeroRecordSize));

enum class Kind : std::uint8_t { Bit, Bits, Align, Bits56, Signed, Unary, Bytes, Zero };
static_assert(static_cast<unsigned>(Kind::Zero) + 1 == kKindCount);

/// One operation. n is the width of Bits, Bits56 (56) and Signed; value the masked field
/// value, the bit, or the unary count; bytes the block of Bytes.
struct Op {
    Kind kind;
    unsigned n;
    std::uint64_t value;
    std::vector<std::uint8_t> bytes;
    bool operator==(const Op &) const = default;
};

struct Input {
    unsigned capacity; ///< 0..39
    bool end_mark;
    std::vector<Op> ops;
    bool operator==(const Input &) const = default;
};

/// @param[in] kind an operation kind.
/// @return the size of its record when it has no variable part.
[[nodiscard]] constexpr std::size_t fixed_size(Kind kind) noexcept {
    switch (kind) {
    case Kind::Bit:
        return kBitRecordSize;
    case Kind::Bits:
    case Kind::Signed:
        return kBitsRecordSize;
    case Kind::Align:
        return kAlignRecordSize;
    case Kind::Bits56:
        return kBits56RecordSize;
    case Kind::Unary:
        return kUnaryRecordSize;
    case Kind::Zero:
        return kZeroRecordSize;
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
    Input in{.capacity = static_cast<unsigned>(head % kCapacityModulus),
             .end_mark = (head & kEndMarkBit) != 0,
             .ops = {}};
    std::size_t base = kHeaderSize;
    while (base < data.size()) {
        Op op{.kind = static_cast<Kind>(get(data, base, kOpcode) % kKindCount),
              .n = 0,
              .value = 0,
              .bytes = {}};
        std::size_t size = fixed_size(op.kind);
        switch (op.kind) {
        case Kind::Bit:
            op.n = 1;
            op.value = get(data, base, kBitOperand) & 1U;
            break;
        case Kind::Bits:
        case Kind::Signed:
            op.n = static_cast<unsigned>(get(data, base, kWidth) % kWidthModulus);
            op.value = get(data, base, kValue) & ((std::uint64_t{1} << op.n) - 1U);
            break;
        case Kind::Bits56:
            op.n = kMaxWidth;
            op.value = get(data, base, kValue56);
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
        case Kind::Zero:
            break;
        }
        in.ops.push_back(std::move(op));
        base += size;
    }
    return in;
}

/// Serializes an input in canonical form (opcode = kind; the header byte is the smallest one
/// that parses back to the capacity and the end mark flag). Aborts on out-of-range fields.
///
/// @param[in] in the header and the operations; n must be 1 for Bit, 56 for Bits56 and 0 for
///            Align, Unary, Bytes and Zero.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.capacity < kCapacityModulus);
    unsigned head = in.capacity;
    while (((head & kEndMarkBit) != 0) != in.end_mark) {
        head += kCapacityModulus;
    }
    require(head <= max_value(kHeader));
    std::vector<std::uint8_t> out;
    put(out, 0, kHeader, head);
    for (const Op &op : in.ops) {
        const std::size_t base = out.size();
        put(out, base, kOpcode, static_cast<unsigned>(op.kind));
        switch (op.kind) {
        case Kind::Bit:
            require(op.n == 1);
            put(out, base, kBitOperand, op.value);
            break;
        case Kind::Bits:
        case Kind::Signed:
            require(op.n <= kMaxWidth && op.value <= (std::uint64_t{1} << op.n) - 1U);
            put(out, base, kWidth, op.n);
            put(out, base, kValue, op.value);
            break;
        case Kind::Bits56:
            require(op.n == kMaxWidth);
            put(out, base, kValue56, op.value);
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
        case Kind::Zero:
            break;
        }
    }
    return out;
}

} // namespace inputfmt::bitio_writer

#endif // COMMON_FUZZ_FORMAT_BITIO_WRITER_HPP
