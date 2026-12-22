// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_tables, described once for the harness (parse) and for the case generator
// (serialize). A case asks one question of one of the tables 4-8 to 4-18, or, with kind 0xFF,
// runs every consistency check of every table (exhaustive; the other bytes are ignored).
//
//   0      kind   0xFF: all tables; else kind % 6:
//                 0 q' of table 4-8:           1 a: BitDepthDC - 1 (mod 32), 2 b: BitDepthAC (mod
//                 32) 1 identifier, table 4-9:     1 a: N - 2 (mod 9), 2 b: position in the list of
//                   options of N (k = 0 up, then uncoded last), mod the length of the list
//                 2 heuristic, table 4-10:     1 a: J - 1 (mod 16), 2 b: N - 2 (mod 9), 3-4 d: the
//                   sum of the mapped values, mod (J (2^N - 1) + 1)
//                 3 symbol, tables 4-12 to 4-14: 1 a: the word kind (mod 6: typesP, typesC,
//                   typesH, tranD, tranG, tranH), 2 b: length - 2 (mod the maximum length - 1),
//                   3 c: the word, mod 2^length
//                 4 code, tables 4-15 to 4-17: 1 a: length - 2 (mod 3), 2 b: position in the list
//                   of code options of that length, mod its length, 3 c: the symbol, mod 2^length
//                 5 option identifier, table 4-18: 1 a: length - 2 (mod 3), 2 b: as in kind 4
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_TABLES_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_TABLES_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::tables {

inline constexpr std::uint8_t kEveryKind = 0xFF;
/// The option of an identifier or code that stands for "uncoded" in Input::option.
inline constexpr unsigned kUncoded = 15;

enum class Kind : std::uint8_t {
    Quantization,
    OptionId,
    Heuristic,
    Symbol,
    Code,
    Identifier,
    Every
};

inline constexpr Field kKind{.offset = 0, .size = 1};
inline constexpr Field kA{.offset = 1, .size = 1};
inline constexpr Field kB{.offset = 2, .size = 1};
inline constexpr Field kC{.offset = 3, .size = 1};
inline constexpr Field kDelta{.offset = 3, .size = 2};
inline constexpr std::size_t kRecordSize = 5;

/// A question, with the values already in their ranges.
struct Input {
    Kind kind = Kind::Every;
    unsigned bit_depth_dc = 1; ///< Quantization: 1 to 32
    unsigned bit_depth_ac = 0; ///< Quantization: 0 to 31
    unsigned n = 2;            ///< OptionId, Heuristic: 2 to 10
    unsigned j = 1;            ///< Heuristic: 1 to 16
    unsigned delta = 0;        ///< Heuristic: 0 to j (2^n - 1)
    unsigned word_kind = 0;    ///< Symbol: 0 to 5
    unsigned length = 2;       ///< Symbol: 2 to 4; Code, Identifier: 2 to 4
    unsigned word = 0;         ///< Symbol: below 2^length
    unsigned option = 0;       ///< OptionId: k or kUncoded; Code, Identifier: the option number
    unsigned symbol = 0;       ///< Code: below 2^length
};

/// @param[in] n 2 to 10.
/// @return the options of table 4-9 for N, as k = 0 up and then kUncoded.
[[nodiscard]] inline std::vector<unsigned> id_options(unsigned n) {
    const unsigned max_k = n == 2 ? 0 : (n <= 4 ? 2 : (n <= 8 ? 6 : 8));
    std::vector<unsigned> list;
    for (unsigned k = 0; k <= max_k; ++k) {
        list.push_back(k);
    }
    list.push_back(kUncoded);
    return list;
}

/// @param[in] length 2 to 4.
/// @return the option numbers of the tables 4-15 to 4-17 for words of that length.
[[nodiscard]] inline std::vector<unsigned> code_options(unsigned length) {
    if (length == 2) {
        return {0, 1};
    }
    if (length == 3) {
        return {0, 1, 3};
    }
    return {0, 1, 2, 3};
}

/// @param[in] kind 0 to 5.
/// @return the maximum length of the word (table 4-11).
[[nodiscard]] inline unsigned word_max_length(unsigned kind) {
    return (kind == 0 || kind == 3 || kind == 4) ? 3 : 4;
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the question it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto kind = static_cast<std::uint8_t>(get(data, 0, kKind));
    const auto a = static_cast<unsigned>(get(data, 0, kA));
    const auto b = static_cast<unsigned>(get(data, 0, kB));
    const auto c = static_cast<unsigned>(get(data, 0, kC));
    const auto d = static_cast<unsigned>(get(data, 0, kDelta));
    if (kind == kEveryKind) {
        return in;
    }
    in.kind = static_cast<Kind>(kind % 6U);
    switch (in.kind) {
    case Kind::Quantization:
        in.bit_depth_dc = 1 + a % 32;
        in.bit_depth_ac = b % 32;
        break;
    case Kind::OptionId:
        in.n = 2 + a % 9;
        in.option = id_options(in.n)[b % id_options(in.n).size()];
        break;
    case Kind::Heuristic:
        in.j = 1 + a % 16;
        in.n = 2 + b % 9;
        in.delta = d % (in.j * ((1U << in.n) - 1U) + 1U);
        break;
    case Kind::Symbol:
        in.word_kind = a % 6;
        in.length = 2 + b % (word_max_length(in.word_kind) - 1);
        in.word = c % (1U << in.length);
        break;
    case Kind::Code:
        in.length = 2 + a % 3;
        in.option = code_options(in.length)[b % code_options(in.length).size()];
        in.symbol = c % (1U << in.length);
        break;
    case Kind::Identifier:
        in.length = 2 + a % 3;
        in.option = code_options(in.length)[b % code_options(in.length).size()];
        break;
    case Kind::Every:
        break;
    }
    return in;
}

/// @param[in] in a question with its values in their ranges.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.kind == Kind::Every) {
        put(out, 0, kKind, kEveryKind);
        return out;
    }
    put(out, 0, kKind, static_cast<std::uint64_t>(in.kind));
    const auto position = [](const std::vector<unsigned> &list, unsigned option) {
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i] == option) {
                return static_cast<std::uint64_t>(i);
            }
        }
        std::abort();
    };
    switch (in.kind) {
    case Kind::Quantization:
        put(out, 0, kA, in.bit_depth_dc - 1);
        put(out, 0, kB, in.bit_depth_ac);
        break;
    case Kind::OptionId:
        put(out, 0, kA, in.n - 2);
        put(out, 0, kB, position(id_options(in.n), in.option));
        break;
    case Kind::Heuristic:
        put(out, 0, kA, in.j - 1);
        put(out, 0, kB, in.n - 2);
        put(out, 0, kDelta, in.delta);
        break;
    case Kind::Symbol:
        put(out, 0, kA, in.word_kind);
        put(out, 0, kB, in.length - 2);
        put(out, 0, kC, in.word);
        break;
    case Kind::Code:
        put(out, 0, kA, in.length - 2);
        put(out, 0, kB, position(code_options(in.length), in.option));
        put(out, 0, kC, in.symbol);
        break;
    case Kind::Identifier:
        put(out, 0, kA, in.length - 2);
        put(out, 0, kB, position(code_options(in.length), in.option));
        break;
    case Kind::Every:
        break;
    }
    out.resize(kRecordSize, 0);
    return out;
}

} // namespace inputfmt::tables

#endif // CCSDS122X0B2_FUZZ_FORMAT_TABLES_HPP
