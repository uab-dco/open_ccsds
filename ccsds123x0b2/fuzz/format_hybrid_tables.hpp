// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_hybrid_tables, described once for the harness (parse) and for the case
// generator (serialize).
//
//   header   9 bytes
//     0      code     the code index i = value % 16
//     1      damage   value % 8: what is wrong with the copy of the tables that the table
//                     builder of the library is given: 0 nothing (no copy is built); 1 one bit
//                     of the hex value of a row is inverted (bit `position` % n); 2 its number
//                     of bits n is one more (`position` even) or one less (odd; one more when
//                     n = 1); 3 the input symbol at `position` % length of its symbols is
//                     replaced by the character of "0123456789ABCXZ-" that is 1 + `choice` %
//                     15 places after it, cyclically (nothing when the row has no symbols); 4 the
//                     row is
//                     left out; 5 it is there twice; 6 its first r is one more; 7 its last r
//     2      table    value % 2: the code table (0) or the flush table (1) is damaged
//     3-4    row      value % the number of rows of the table
//     5      position see damage
//     6      choice   see damage
//     7-8    length   number of walk bytes, clamped to what follows
//   walk     length   input symbols for code i, one per byte: with bit 7 set, the symbol 0
//                     (value & 127) + 1 times; else the symbol of index value % (L_i + 2), where
//                     the index L_i + 1 is the escape symbol X
//   bits     rest     bit strings that the decoding trees of code i read backwards, at most 512
//                     bytes (more are ignored): enough for every word of a table once
#ifndef CCSDS123X0B2_FUZZ_FORMAT_HYBRID_TABLES_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_HYBRID_TABLES_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>
#include <string_view>

namespace inputfmt::hybrid_tables {

inline constexpr Field kCode{.offset = 0, .size = 1};
inline constexpr Field kDamage{.offset = 1, .size = 1};
inline constexpr Field kTable{.offset = 2, .size = 1};
inline constexpr Field kRow{.offset = 3, .size = 2};
inline constexpr Field kPosition{.offset = 5, .size = 1};
inline constexpr Field kChoice{.offset = 6, .size = 1};
inline constexpr Field kLength{.offset = 7, .size = 2};
inline constexpr std::size_t kHeaderSize = 9;
static_assert(tiles(std::array{kCode, kDamage, kTable, kRow, kPosition, kChoice, kLength},
                    kHeaderSize));

enum class Damage : std::uint8_t {
    None,
    Value,
    Length,
    Symbol,
    Delete,
    Duplicate,
    FirstRun,
    LastRun,
};
inline constexpr unsigned kDamageCount = 8;
/// The characters that a damaged input symbol can become; the last two are no symbols.
inline constexpr std::string_view kDamageCharacters = "0123456789ABCXZ-";

inline constexpr unsigned kRunFlag = 128U;
inline constexpr std::size_t kMaxBits = 512;

struct Input {
    std::uint8_t code = 0;
    std::uint8_t damage = 0;
    std::uint8_t table = 0;
    std::uint16_t row = 0;
    std::uint8_t position = 0;
    std::uint8_t choice = 0;
    std::vector<std::uint8_t> walk;
    std::vector<std::uint8_t> bits;
    bool operator==(const Input &) const = default;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the header fields, the walk and the bit string.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto byte = [&data](const Field &f) {
        return static_cast<std::uint8_t>(get(data, 0, f));
    };
    in.code = byte(kCode);
    in.damage = byte(kDamage);
    in.table = byte(kTable);
    in.row = static_cast<std::uint16_t>(get(data, 0, kRow));
    in.position = byte(kPosition);
    in.choice = byte(kChoice);
    const Region walk = prefixed_region(data, 0, kLength);
    const Region rest = tail_region(data.size(), walk.start + walk.size);
    const auto bytes = [&data](std::size_t start, std::size_t size) {
        return std::vector<std::uint8_t>(data.begin() + static_cast<std::ptrdiff_t>(start),
                                         data.begin() + static_cast<std::ptrdiff_t>(start + size));
    };
    in.walk = bytes(walk.start, walk.size);
    in.bits = bytes(rest.start, std::min(rest.size, kMaxBits));
    return in;
}

/// @param[in] in an input with at most 65535 walk bytes and kMaxBits bytes of bits.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.bits.size() <= kMaxBits);
    std::vector<std::uint8_t> out;
    put(out, 0, kCode, in.code);
    put(out, 0, kDamage, in.damage);
    put(out, 0, kTable, in.table);
    put(out, 0, kRow, in.row);
    put(out, 0, kPosition, in.position);
    put(out, 0, kChoice, in.choice);
    put(out, 0, kLength, in.walk.size());
    out.insert(out.end(), in.walk.begin(), in.walk.end());
    out.insert(out.end(), in.bits.begin(), in.bits.end());
    return out;
}

} // namespace inputfmt::hybrid_tables

#endif // CCSDS123X0B2_FUZZ_FORMAT_HYBRID_TABLES_HPP
