// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_tools_header_params, described once for the harness (parse) and the case
// generator (serialize). It stands for a valid image, predictor and encoder with ARBITRARY header
// options, supplementary tables and band values around them.
//
//   header   13 bytes, little endian
//     0      nx       NX = 1 + value % 4
//     1      ny       NY = 1 + value % 4
//     2      nz       NZ = 1 + value % 5
//     3      bands    P = value % 4
//     4      modes    bit 0 full prediction (reduced when NX = 1); bit 1 custom weight
//                     initialization; bit 2 lossless (else absolute limits); bit 3
//                     sample-adaptive coder (else hybrid); bit 4 accumulator constant
//     5      theta    Theta = value % 5
//     6-7    flags    the nine Boolean members of HeaderParams, bit 0 first, in their order:
//                     weight exponent offset flag, its table flag, weight initialization table
//                     flag, sample representative flag, band-varying damping, damping table,
//                     band-varying offset, offset table, accumulator table
//     8      tables   number of supplementary tables = value % 18
//     9      band     the band that gets the values of the next three fields, modulo NZ
//     10     damping  its damping, reduced modulo 2^Theta
//     11     offset   its offset, reduced modulo 2^Theta (0 when lossless)
//     12     weight   bits 0-3: a weight exponent offset of value % 12 - 6; bit 4: it is the
//                     intra-band one; bits 5-7: else which inter-band one
//   tables   15 bytes for each table; missing bytes are zero
//     0      type        value % 4
//     1      purpose     value % 18
//     2      structure   value % 5
//     3      user        value % 20
//     4      depth       DI = value % 35
//     5      significand DF = value % 26
//     6      exponent    DE = value % 11
//     7      bias        any
//     8      count       value % 8: 6: one element too few; 7: one too many; else as many as
//                        the structure asks for
//     9      index       of the element that gets the next field, modulo the number of elements
//     10-13  element     its value; the others are 0
//     14     base        the damping, offset and weight exponent offset of the other bands:
//                        value of the first table record only: bits 0-1 damping, bits 2-3
//                        offset (both reduced modulo 2^Theta)
#ifndef CCSDS123X0B2_FUZZ_FORMAT_TOOLS_HEADER_PARAMS_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_TOOLS_HEADER_PARAMS_HPP

#include "../../common/fuzz/format_field.hpp"

namespace inputfmt::tools_header_params {

inline constexpr Field kNx{.offset = 0, .size = 1};
inline constexpr Field kNy{.offset = 1, .size = 1};
inline constexpr Field kNz{.offset = 2, .size = 1};
inline constexpr Field kBands{.offset = 3, .size = 1};
inline constexpr Field kModes{.offset = 4, .size = 1};
inline constexpr Field kTheta{.offset = 5, .size = 1};
inline constexpr Field kFlags{.offset = 6, .size = 2};
inline constexpr Field kTables{.offset = 8, .size = 1};
inline constexpr Field kBand{.offset = 9, .size = 1};
inline constexpr Field kDamping{.offset = 10, .size = 1};
inline constexpr Field kOffset{.offset = 11, .size = 1};
inline constexpr Field kWeight{.offset = 12, .size = 1};
inline constexpr std::size_t kHeaderSize = 13;
static_assert(tiles(std::array{kNx, kNy, kNz, kBands, kModes, kTheta, kFlags, kTables, kBand,
                               kDamping, kOffset, kWeight},
                    kHeaderSize));

inline constexpr Field kType{.offset = 0, .size = 1};
inline constexpr Field kPurpose{.offset = 1, .size = 1};
inline constexpr Field kStructure{.offset = 2, .size = 1};
inline constexpr Field kUser{.offset = 3, .size = 1};
inline constexpr Field kDepth{.offset = 4, .size = 1};
inline constexpr Field kSignificand{.offset = 5, .size = 1};
inline constexpr Field kExponent{.offset = 6, .size = 1};
inline constexpr Field kBias{.offset = 7, .size = 1};
inline constexpr Field kCount{.offset = 8, .size = 1};
inline constexpr Field kIndex{.offset = 9, .size = 1};
inline constexpr Field kElement{.offset = 10, .size = 4};
inline constexpr Field kBase{.offset = 14, .size = 1};
inline constexpr std::size_t kRecordSize = 15;
static_assert(tiles(std::array{kType, kPurpose, kStructure, kUser, kDepth, kSignificand, kExponent,
                               kBias, kCount, kIndex, kElement, kBase},
                    kRecordSize));

inline constexpr unsigned kMaxTables = 17;

struct Table {
    std::uint8_t type = 0;
    std::uint8_t purpose = 0;
    std::uint8_t structure = 0;
    std::uint8_t user = 0;
    std::uint8_t depth = 8;
    std::uint8_t significand = 1;
    std::uint8_t exponent = 2;
    std::uint8_t bias = 0;
    std::uint8_t count = 0;
    std::uint8_t index = 0;
    std::uint32_t element = 0;
    std::uint8_t base = 0;
};

struct Input {
    std::uint8_t nx = 0;
    std::uint8_t ny = 0;
    std::uint8_t nz = 0;
    std::uint8_t bands = 0;
    std::uint8_t modes = 0;
    std::uint8_t theta = 0;
    std::uint16_t flags = 0;
    std::uint8_t tables = 0;
    std::uint8_t band = 0;
    std::uint8_t damping = 0;
    std::uint8_t offset = 0;
    std::uint8_t weight = 6;
    std::array<Table, kMaxTables> records = {};
};

template <typename InputType, typename Visit> void for_each_field(InputType &in, Visit visit) {
    visit(kNx, in.nx);
    visit(kNy, in.ny);
    visit(kNz, in.nz);
    visit(kBands, in.bands);
    visit(kModes, in.modes);
    visit(kTheta, in.theta);
    visit(kFlags, in.flags);
    visit(kTables, in.tables);
    visit(kBand, in.band);
    visit(kDamping, in.damping);
    visit(kOffset, in.offset);
    visit(kWeight, in.weight);
}

template <typename TableType, typename Visit>
void for_each_table_field(TableType &table, Visit visit) {
    visit(kType, table.type);
    visit(kPurpose, table.purpose);
    visit(kStructure, table.structure);
    visit(kUser, table.user);
    visit(kDepth, table.depth);
    visit(kSignificand, table.significand);
    visit(kExponent, table.exponent);
    visit(kBias, table.bias);
    visit(kCount, table.count);
    visit(kIndex, table.index);
    visit(kElement, table.element);
    visit(kBase, table.base);
}

/// @param[in] data any byte string.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto read_at = [data](std::size_t base) {
        return [data, base](const Field &field, auto &member) {
            member = static_cast<std::remove_reference_t<decltype(member)>>(get(data, base, field));
        };
    };
    for_each_field(in, read_at(0));
    for (unsigned i = 0; i < in.tables % (kMaxTables + 1U); ++i) {
        for_each_table_field(in.records[i], read_at(kHeaderSize + i * kRecordSize));
    }
    return in;
}

/// @param[in] in an input.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out(kHeaderSize, 0);
    const auto write_at = [&out](std::size_t base) {
        return
            [&out, base](const Field &field, const auto &member) { put(out, base, field, member); };
    };
    for_each_field(in, write_at(0));
    for (unsigned i = 0; i < in.tables % (kMaxTables + 1U); ++i) {
        for_each_table_field(in.records[i], write_at(kHeaderSize + i * kRecordSize));
    }
    return out;
}

} // namespace inputfmt::tools_header_params

#endif // CCSDS123X0B2_FUZZ_FORMAT_TOOLS_HEADER_PARAMS_HPP
