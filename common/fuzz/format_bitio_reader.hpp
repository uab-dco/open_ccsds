// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_bitio_reader, described once for the harness (parse) and for the sample
// generator (serialize).
//
//   header   1 byte   length L of the stream (prefix of a variable region, clipped to what remains)
//   stream   L bytes  arbitrary content
//   tail     rest     read script: steps of 2 bytes (opcode, argument); a missing byte reads as
//   zero
//
// Meaning of a step: see the table in fuzz_bitio_reader.cpp.
#ifndef COMMON_FUZZ_FORMAT_BITIO_READER_HPP
#define COMMON_FUZZ_FORMAT_BITIO_READER_HPP

#include "format_field.hpp"

#include <optional>

namespace inputfmt::bitio_reader {

inline constexpr Field kLength{.offset = 0, .size = 1};
inline constexpr std::size_t kHeaderSize = 1;
inline constexpr std::size_t kMaxStream = 255;
static_assert(tiles(std::array{kLength}, kHeaderSize));
static_assert(max_value(kLength) == kMaxStream);

inline constexpr Field kOpcode{.offset = 0, .size = 1};
inline constexpr Field kArgument{.offset = 1, .size = 1};
inline constexpr std::size_t kStepSize = 2;
static_assert(tiles(std::array{kOpcode, kArgument}, kStepSize));

inline constexpr unsigned kKindCount = 12;    ///< kind = opcode % kKindCount
inline constexpr unsigned kWidthModulus = 57; ///< n = argument % kWidthModulus
inline constexpr unsigned kMaxWidth = 56;
inline constexpr unsigned kBytesModulus = 9; ///< read_bytes count = argument % kBytesModulus
inline constexpr unsigned kSeekScale = 255;  ///< seek target = argument * (size_bits + 8) / 255
static_assert(kWidthModulus - 1 == kMaxWidth);
static_assert(kKindCount <= max_value(kOpcode) + 1);
static_assert(kWidthModulus <= max_value(kArgument) + 1);
static_assert(kSeekScale == max_value(kArgument));

/// Operation of a step. The forward reader and the backward reader interpret each kind
/// (see the table in fuzz_bitio_reader.cpp).
enum class Kind : unsigned {
    ReadBit = 0,
    ReadBits = 1,
    Align = 2,
    Read56 = 3,
    Peek = 4,
    Skip = 5,
    PeekSkip = 6,
    Signed = 7,
    Unary = 8,
    Seek = 9,
    ReadBytes = 10,
    Rewind = 11,
};
static_assert(static_cast<unsigned>(Kind::Rewind) + 1 == kKindCount);

struct Step {
    Kind kind;
    unsigned argument; ///< 0..255

    /// @return the width n of the step, argument % kWidthModulus (0..56).
    [[nodiscard]] unsigned n() const { return argument % kWidthModulus; }
    bool operator==(const Step &) const = default;
};

struct Input {
    std::vector<std::uint8_t> stream;
    std::vector<Step> steps;
    bool operator==(const Input &) const = default;
};

/// Parses any byte string. Total, except that an empty input has no header and gives nullopt
/// (the harness returns at once).
///
/// @param[in] data the input.
/// @return the stream and the script, or nullopt for an empty input.
[[nodiscard]] inline std::optional<Input> parse(std::span<const std::uint8_t> data) {
    if (data.empty()) {
        return std::nullopt;
    }
    const Region stream = prefixed_region(data, 0, kLength);
    const Region script = tail_region(data.size(), stream.start + stream.size);
    Input in;
    in.stream.assign(data.begin() + static_cast<std::ptrdiff_t>(stream.start),
                     data.begin() + static_cast<std::ptrdiff_t>(stream.start + stream.size));
    for (std::size_t base = script.start; base < data.size(); base += kStepSize) {
        in.steps.push_back(Step{.kind = static_cast<Kind>(get(data, base, kOpcode) % kKindCount),
                                .argument = static_cast<unsigned>(get(data, base, kArgument))});
    }
    return in;
}

/// Serializes an input with a coherent length prefix.
///
/// @param[in] in the stream (at most kMaxStream bytes) and the script.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    put(out, 0, kLength, in.stream.size());
    out.insert(out.end(), in.stream.begin(), in.stream.end());
    for (const Step &s : in.steps) {
        const std::size_t base = out.size();
        put(out, base, kOpcode, static_cast<unsigned>(s.kind));
        put(out, base, kArgument, s.argument);
    }
    return out;
}

} // namespace inputfmt::bitio_reader

#endif // COMMON_FUZZ_FORMAT_BITIO_READER_HPP
