// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_tools_roundtrip, described once for the harness (parse) and the case
// generator (serialize). Every byte string stands for VALID parameters of an end-to-end case
// (tools_case.hpp gives the meaning).
//
//   header   16 bytes, little endian
//     0      size        below 252: dimensions of the predictor header (tools_case.hpp);
//                        252: NX = 65536; 253: NY = 65536; 254 and 255: NZ = 65536; with these
//                        the other two dimensions are 1 + (predictor nx, ny or nz) % 2
//     1      coder       value % 3: 0 sample-adaptive, 1 hybrid, 2 block-adaptive
//     2      unary       Umax = 8 + value % 25
//     3      count_exp   gamma0 = 1 + value % 8
//     4      counter     gamma* = low + value % (12 - low), low = max(4, gamma0 + 1)
//     5      constant    K = value % (min(D - 2, 14) + 1)
//     6      coder_flags bit 0: accumulator values per band instead of K (sample-adaptive);
//                        bit 1: restricted set of code options (only used when D <= 4)
//     7      block       J = 8 << (value % 4)
//     8-9    interval    r = 1 + value % 4096
//     10     word        B = 1 + value % 8
//     11     raw         bits 0-1 layout % 3 (BSQ, BIP, BIL); bit 2 little endian; bits 3-4:
//                        container = smallest that holds D, doubled (value % 3) times, at most 4
//     12-13  header      bit 0 weight exponent offset flag (without it the offsets are 0);
//                        bit 1 offset table in the header; bit 2 weight initialization table in
//                        the header; bit 3 leave out the Sample Representative subpart (damping
//                        and offsets then 0); bit 4 band-varying damping; bit 5 damping table in
//                        the header; bit 6 band-varying offset; bit 7 offset table in the
//                        header; bit 8 accumulator table in the header
//     14     user        user-defined data
//     15     tables      supplementary information tables: below 250: value % 4 of them; else 15
//   predictor            the input of format_predictor.hpp (header and data)
#ifndef CCSDS123X0B2_FUZZ_FORMAT_TOOLS_ROUNDTRIP_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_TOOLS_ROUNDTRIP_HPP

#include "format_predictor.hpp"

namespace inputfmt::tools_roundtrip {

inline constexpr Field kSize{.offset = 0, .size = 1};
inline constexpr Field kCoder{.offset = 1, .size = 1};
inline constexpr Field kUnary{.offset = 2, .size = 1};
inline constexpr Field kCountExponent{.offset = 3, .size = 1};
inline constexpr Field kCounter{.offset = 4, .size = 1};
inline constexpr Field kConstant{.offset = 5, .size = 1};
inline constexpr Field kCoderFlags{.offset = 6, .size = 1};
inline constexpr Field kBlock{.offset = 7, .size = 1};
inline constexpr Field kInterval{.offset = 8, .size = 2};
inline constexpr Field kWord{.offset = 10, .size = 1};
inline constexpr Field kRaw{.offset = 11, .size = 1};
inline constexpr Field kHeaderFlags{.offset = 12, .size = 2};
inline constexpr Field kUser{.offset = 14, .size = 1};
inline constexpr Field kTables{.offset = 15, .size = 1};
inline constexpr std::size_t kHeaderSize = 16;
static_assert(tiles(std::array{kSize, kCoder, kUnary, kCountExponent, kCounter, kConstant,
                               kCoderFlags, kBlock, kInterval, kWord, kRaw, kHeaderFlags, kUser,
                               kTables},
                    kHeaderSize));

// Values of the size field.
inline constexpr std::uint8_t kWidest = 252;
inline constexpr std::uint8_t kTallest = 253;
inline constexpr std::uint8_t kDeepest = 254;

// Bits of the header flags field.
inline constexpr std::uint16_t kOffsetsFlag = 1;
inline constexpr std::uint16_t kOffsetsInHeader = 2;
inline constexpr std::uint16_t kInitInHeader = 4;
inline constexpr std::uint16_t kNoRepresentativeSubpart = 8;
inline constexpr std::uint16_t kVaryingDamping = 16;
inline constexpr std::uint16_t kDampingInHeader = 32;
inline constexpr std::uint16_t kVaryingOffset = 64;
inline constexpr std::uint16_t kOffsetTableInHeader = 128;
inline constexpr std::uint16_t kAccumulatorInHeader = 256;
inline constexpr std::uint16_t kEveryTableInHeader = kOffsetsInHeader | kInitInHeader |
                                                     kDampingInHeader | kOffsetTableInHeader |
                                                     kAccumulatorInHeader;

/// The raw values of the header fields.
struct Header {
    std::uint8_t size = 0;
    std::uint8_t coder = 0;
    std::uint8_t unary = 0;
    std::uint8_t count_exponent = 0;
    std::uint8_t counter = 0;
    std::uint8_t constant = 0;
    std::uint8_t coder_flags = 0;
    std::uint8_t block = 0;
    std::uint16_t interval = 0;
    std::uint8_t word = 0;
    std::uint8_t raw = 0;
    std::uint16_t header_flags = 0;
    std::uint8_t user = 0;
    std::uint8_t tables = 0;
};

struct Input {
    Header header;
    predictor::Input predictor;
};

/// Calls visit(field, member) for every header field, so that parse and serialize cannot
/// disagree.
template <typename HeaderType, typename Visit>
void for_each_field(HeaderType &header, Visit visit) {
    visit(kSize, header.size);
    visit(kCoder, header.coder);
    visit(kUnary, header.unary);
    visit(kCountExponent, header.count_exponent);
    visit(kCounter, header.counter);
    visit(kConstant, header.constant);
    visit(kCoderFlags, header.coder_flags);
    visit(kBlock, header.block);
    visit(kInterval, header.interval);
    visit(kWord, header.word);
    visit(kRaw, header.raw);
    visit(kHeaderFlags, header.header_flags);
    visit(kUser, header.user);
    visit(kTables, header.tables);
}

/// @param[in] data any byte string.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    for_each_field(in.header, [data](const Field &field, auto &member) {
        member = static_cast<std::remove_reference_t<decltype(member)>>(get(data, 0, field));
    });
    const Region tail = tail_region(data.size(), kHeaderSize);
    in.predictor = predictor::parse(data.subspan(tail.start, tail.size));
    return in;
}

/// @param[in] in an input.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out(kHeaderSize, 0);
    for_each_field(in.header,
                   [&out](const Field &field, const auto &member) { put(out, 0, field, member); });
    const std::vector<std::uint8_t> tail = predictor::serialize(in.predictor);
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

} // namespace inputfmt::tools_roundtrip

#endif // CCSDS123X0B2_FUZZ_FORMAT_TOOLS_ROUNDTRIP_HPP
