// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input formats of fuzz_wide and fuzz_rounding, described once for the harnesses (parse) and for
// the case generators (serialize). Numbers are little endian; parsing never fails (bytes past the
// end of the input read as zero).
//
// An operand is a signed 128-bit value, 18 bytes:
//
//   0-15   bytes    a two's complement integer, least significant byte first
//   16     kind     value % 4: 0 the integer as it is;
//                   1 the integer shifted right by `amount` bits (floor);
//                   2 the low (amount + 1) bits of the integer, sign extended;
//                   3 +-2^amount + d, where the sign is bit 0 of byte 0 (set: minus) and d is
//                     byte 1 as a signed 8-bit integer; when the result does not fit 128 bits,
//                     the integer as it is
//   17     amount   value % 128
//
// fuzz_wide
//   0      op       value % 11, see WideOp
//   1-18   a        operand
//   19-36  b        operand
//   37     count    shift count, value % 128
//
// fuzz_rounding
//   0      mode     0xFF: exhaustive over small operands; else value % 10, see RoundingKind
//   1-18   a        operand
//   19-36  b        operand
//   37     count    shift count (value % 64 for int64, value % 128 for Wide)
#ifndef CCSDS122X1B1_FUZZ_FORMAT_WIDE_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_WIDE_HPP

#include "../../common/fuzz/format_field.hpp"
#include "bigint.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::wide {

inline constexpr std::size_t kOperandBytes = 18;
inline constexpr unsigned kBits = 128;

/// The operations of fuzz_wide.
enum class WideOp : std::uint8_t {
    Add,
    Subtract,
    Negate,
    Multiply,
    MultiplyInt64,
    Compare,
    ShiftLeft,
    FloorShiftRight,
    FloorDivide,
    Magnitude,
    ToInt64,
    Count
};

/// The operations of fuzz_rounding, each on int64_t or Wide.
enum class RoundingKind : std::uint8_t {
    FloorShift64,
    FloorShiftWide,
    FloorDiv64,
    FloorDivWide,
    HalfUpDiv64,
    HalfUpDivWide,
    IsqrtHalfUp64,
    IsqrtHalfUpWide,
    TieZeroShift64,
    TieZeroShiftWide,
    Count
};

inline constexpr std::uint8_t kExhaustiveMode = 0xFF;

/// @param[in] value a value.
/// @return whether it is in the range of a signed 128-bit integer.
[[nodiscard]] inline bool fits_wide(const testing122x1::BigInt &value) {
    return value.fits_signed(kBits);
}

/// @param[in] data the whole input.
/// @param[in] base the offset of the operand.
/// @return the value of the operand.
[[nodiscard]] inline testing122x1::BigInt parse_operand(std::span<const std::uint8_t> data,
                                                        std::size_t base) {
    using testing122x1::BigInt;
    std::array<std::uint8_t, 16> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(get(data, base + i, Field{.offset = 0, .size = 1}));
    }
    const auto kind =
        static_cast<unsigned>(get(data, base + 16, Field{.offset = 0, .size = 1}) % 4U);
    const auto amount =
        static_cast<unsigned>(get(data, base + 17, Field{.offset = 0, .size = 1}) % kBits);
    const BigInt raw = BigInt::from_signed_bytes(bytes);
    if (kind == 0) {
        return raw;
    }
    if (kind == 1) {
        return BigInt::floor_div(raw, BigInt::pow2(amount));
    }
    if (kind == 2) {
        return raw.wrapped_signed(amount + 1U);
    }
    const bool minus = (bytes[0] & 1U) != 0U;
    const BigInt offset = BigInt::from_int64(static_cast<std::int8_t>(bytes[1]));
    const BigInt value = (minus ? -BigInt::pow2(amount) : BigInt::pow2(amount)) + offset;
    return fits_wide(value) ? value : raw;
}

/// @param[in] value a signed 128-bit value.
/// @return its 16 bytes, least significant first.
[[nodiscard]] inline std::array<std::uint8_t, 16> to_bytes(const testing122x1::BigInt &value) {
    std::array<std::uint8_t, 16> bytes{};
    const std::uint64_t low = value.low_word();
    const std::uint64_t high = value.second_word();
    for (std::size_t i = 0; i < 8; ++i) {
        bytes[i] = static_cast<std::uint8_t>(low >> (8U * i));
        bytes[8 + i] = static_cast<std::uint8_t>(high >> (8U * i));
    }
    return bytes;
}

/// @param[in,out] out the input being built.
/// @param[in] value a signed 128-bit value; the operand has kind 0.
inline void append_operand(std::vector<std::uint8_t> &out, const testing122x1::BigInt &value) {
    require(fits_wide(value));
    const std::array<std::uint8_t, 16> bytes = to_bytes(value);
    out.insert(out.end(), bytes.begin(), bytes.end());
    out.push_back(0);
    out.push_back(0);
}

/// @param[in,out] out the input being built.
/// @param[in] negative whether the operand is -2^exponent + offset rather than 2^exponent + offset.
/// @param[in] exponent 0 to 127.
/// @param[in] offset -128 to 127.
inline void append_power_operand(std::vector<std::uint8_t> &out, bool negative, unsigned exponent,
                                 int offset) {
    require(exponent < kBits && offset >= -128 && offset <= 127);
    std::array<std::uint8_t, 16> bytes{};
    bytes[0] = negative ? 1U : 0U;
    bytes[1] = static_cast<std::uint8_t>(offset);
    out.insert(out.end(), bytes.begin(), bytes.end());
    out.push_back(3);
    out.push_back(static_cast<std::uint8_t>(exponent));
}

/// What both harnesses read: an operation, two operands and a count.
struct Input {
    std::uint8_t op = 0; ///< the first byte, as it is
    testing122x1::BigInt a;
    testing122x1::BigInt b;
    unsigned count = 0; ///< 0 to 127
};

/// @param[in] data any input.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.op = static_cast<std::uint8_t>(get(data, 0, Field{.offset = 0, .size = 1}));
    in.a = parse_operand(data, 1);
    in.b = parse_operand(data, 1 + kOperandBytes);
    in.count = static_cast<unsigned>(
        get(data, 1 + 2 * kOperandBytes, Field{.offset = 0, .size = 1}) % kBits);
    return in;
}

/// @param[in] op the first byte.
/// @param[in] a an operand value.
/// @param[in] b an operand value.
/// @param[in] count 0 to 127.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(std::uint8_t op,
                                                         const testing122x1::BigInt &a,
                                                         const testing122x1::BigInt &b,
                                                         unsigned count) {
    require(count < kBits);
    std::vector<std::uint8_t> out{op};
    append_operand(out, a);
    append_operand(out, b);
    out.push_back(static_cast<std::uint8_t>(count));
    return out;
}

} // namespace inputfmt::wide

#endif // CCSDS122X1B1_FUZZ_FORMAT_WIDE_HPP
