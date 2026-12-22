// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Independent reference model of CCSDS 121.0-B-3: parameters and Table 5-1.
//
// Written as a literal, simple and slow transcription of the Blue Book text (121.0-B-3, August
// 2020), sharing no code with the production core. Strings of '0' and '1' stand for bit
// streams. Test code, not library code: the STL is used freely. Every point where the text allows
// more than one reading carries a comment with the interpretation taken.
#ifndef CCSDS121X0B3_FUZZ_REFERENCE_PARAMS_HPP
#define CCSDS121X0B3_FUZZ_REFERENCE_PARAMS_HPP

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace ref121 {

/// Stops the program when an internal property of the model fails (the model is test code, and
/// errors of the caller are returned as texts, never thrown).
///
/// @param[in] condition must hold.
/// @param[in] what what failed otherwise.
inline void model_check(bool condition, const char *what) {
    if (!condition) {
        static_cast<void>(std::fprintf(stderr, "reference model: internal check failed: %s\n", what));
        std::abort();
    }
}

/// Section 4.2: what the preprocessor does.
enum class Preprocessor {
    Absent,    ///< no preprocessor: the coder sees the samples themselves (4.1.1, 5.2.2)
    Bypass,    ///< bypass predictor: predicted values are zero, the mapper stays (4.2.3)
    UnitDelay, ///< unit-delay predictor (4.2.5), with reference samples (4.2.6)
};

/// The parameters of one coded data set.
struct Params {
    unsigned n = 8;                           ///< sample resolution, 1 to 32 (3.1.6)
    unsigned j = 16;                          ///< samples per block: 8, 16, 32 or 64 (3.1.6)
    unsigned r = 1;                           ///< reference sample interval in blocks, 1 to 4096 (4.3)
    bool is_signed = false;                   ///< two's complement samples (3.1.6, 4.4)
    Preprocessor pre = Preprocessor::UnitDelay; ///< 4.2
    bool restricted = false;                  ///< Restricted set of code options (5.2.1.1)
};

/// Section 3.1.6, 4.3 and 5.2.1.
///
/// @param[in] p the parameters.
/// @return the empty text if they are valid, else why not.
inline std::string check_params(const Params &p) {
    if (p.n < 1U || p.n > 32U) {
        return "n outside 1..32";
    }
    if (p.j != 8U && p.j != 16U && p.j != 32U && p.j != 64U) {
        return "J not in {8, 16, 32, 64}";
    }
    if (p.r < 1U || p.r > 4096U) {
        return "r outside 1..4096";
    }
    // 4.2.3 says the bypass predictor is useful to map negative samples, but the
    // CIP and the file header (6.3.3.5.2 e, 7.2.2) say the data sense is "positive; mandatory if
    // preprocessor is bypassed or preprocessor absent". The model accepts signed samples with the
    // bypass predictor (4.2.3, 4.4) and refuses them only without any preprocessor, where there
    // is no mapper to turn a negative sample into the nonnegative integer the coder needs.
    if (p.pre == Preprocessor::Absent && p.is_signed) {
        return "no preprocessor: samples must be unsigned";
    }
    return "";
}

/// The reference sample interval of an absent preprocessor still partitions the zero-block
/// segments (4.3), so r is always used.
///
/// @param[in] p the parameters.
/// @return whether the first block of every interval carries a reference sample (4.2.6).
inline bool uses_reference(const Params &p) { return p.pre == Preprocessor::UnitDelay; }

/// @param[in] p the parameters.
/// @return the smallest sample value (4.4).
inline std::int64_t sample_min(const Params &p) {
    model_check(p.n >= 1U && p.n <= 32U, "n outside 1..32");
    return p.is_signed ? -(std::int64_t{1} << (p.n - 1U)) : 0;
}

/// @param[in] p the parameters.
/// @return the largest sample value (4.4).
inline std::int64_t sample_max(const Params &p) {
    model_check(p.n >= 1U && p.n <= 32U, "n outside 1..32");
    return p.is_signed ? (std::int64_t{1} << (p.n - 1U)) - 1 : (std::int64_t{1} << p.n) - 1;
}

// ---------------------------------------------------------------------------------------------
// Table 5-1: Selected Code Option Identification Key (page 5-2), retyped by hand.
//
// Columns, left to right as printed:
//   0: Restricted, n = 1, 2
//   1: Restricted, n = 3, 4
//   2: Basic, n <= 8; Restricted, 4 < n <= 8
//   3: 8 < n <= 16 (Basic and Restricted)
//   4: 16 < n <= 32 (Basic and Restricted)
// Rows: Zero-Block, Second-Extension, then the k options with FS as k = 0, then No-compression.
// An empty text is a dash of the table ("no applicable value"). The printed table shows rows up
// to k = 15 and k = 29 and an ellipsis between them; rows k = 16 to 28 are the
// "obvious" continuation, the 5-bit binary representation of k + 1 (checked against every
// printed row by the self-test). In the Restricted set for n = 1, 2 the FS row is a
// dash, so a block that is not All-Zeros can only use second extension or no-compression; the
// model takes the table at its word.
// ---------------------------------------------------------------------------------------------
inline constexpr std::size_t kColumns = 5;
inline constexpr std::size_t kRowZeroBlock = 0;
inline constexpr std::size_t kRowSecondExt = 1;
inline constexpr std::size_t kRowFirstK = 2; ///< row of k = 0 (the FS option); row of k is 2 + k
inline constexpr std::size_t kMaxK = 29;
inline constexpr std::size_t kRowNoCompression = kRowFirstK + kMaxK + 1;
inline constexpr std::size_t kRows = kRowNoCompression + 1;

// clang-format off
inline constexpr const char *const kTable51[kRows][kColumns] = {
    /* Zero-Block        */ {"00", "000", "0000", "00000", "000000"},
    /* Second-Extension  */ {"01", "001", "0001", "00001", "000001"},
    /* FS (k=0)          */ {"",   "01",  "001",  "0001",  "00001"},
    /* k=1               */ {"",   "10",  "010",  "0010",  "00010"},
    /* k=2               */ {"",   "",    "011",  "0011",  "00011"},
    /* k=3               */ {"",   "",    "100",  "0100",  "00100"},
    /* k=4               */ {"",   "",    "101",  "0101",  "00101"},
    /* k=5               */ {"",   "",    "110",  "0110",  "00110"},
    /* k=6               */ {"",   "",    "",     "0111",  "00111"},
    /* k=7               */ {"",   "",    "",     "1000",  "01000"},
    /* k=8               */ {"",   "",    "",     "1001",  "01001"},
    /* k=9               */ {"",   "",    "",     "1010",  "01010"},
    /* k=10              */ {"",   "",    "",     "1011",  "01011"},
    /* k=11              */ {"",   "",    "",     "1100",  "01100"},
    /* k=12              */ {"",   "",    "",     "1101",  "01101"},
    /* k=13              */ {"",   "",    "",     "1110",  "01110"},
    /* k=14              */ {"",   "",    "",     "",      "01111"},
    /* k=15              */ {"",   "",    "",     "",      "10000"},
    /* k=16 (ellipsis)   */ {"",   "",    "",     "",      "10001"},
    /* k=17 (ellipsis)   */ {"",   "",    "",     "",      "10010"},
    /* k=18 (ellipsis)   */ {"",   "",    "",     "",      "10011"},
    /* k=19 (ellipsis)   */ {"",   "",    "",     "",      "10100"},
    /* k=20 (ellipsis)   */ {"",   "",    "",     "",      "10101"},
    /* k=21 (ellipsis)   */ {"",   "",    "",     "",      "10110"},
    /* k=22 (ellipsis)   */ {"",   "",    "",     "",      "10111"},
    /* k=23 (ellipsis)   */ {"",   "",    "",     "",      "11000"},
    /* k=24 (ellipsis)   */ {"",   "",    "",     "",      "11001"},
    /* k=25 (ellipsis)   */ {"",   "",    "",     "",      "11010"},
    /* k=26 (ellipsis)   */ {"",   "",    "",     "",      "11011"},
    /* k=27 (ellipsis)   */ {"",   "",    "",     "",      "11100"},
    /* k=28 (ellipsis)   */ {"",   "",    "",     "",      "11101"},
    /* k=29              */ {"",   "",    "",     "",      "11110"},
    /* No-compression    */ {"1",  "11",  "111",  "1111",  "11111"},
};
// clang-format on

/// Which column of table 5-1 applies. The Basic row of the table has dashes over
/// the first two columns, which this model reads as "the Basic set exists only from the n <= 8
/// column on, and serves n = 1 to 4 too"; and the Restricted set for n > 4 is the same as the
/// Basic set (the same codes in the same columns).
///
/// @param[in] p valid parameters.
/// @return the column, 0 to 4.
inline std::size_t table_column(const Params &p) {
    if (p.restricted && p.n <= 2U) {
        return 0;
    }
    if (p.restricted && p.n <= 4U) {
        return 1;
    }
    if (p.n <= 8U) {
        return 2;
    }
    if (p.n <= 16U) {
        return 3;
    }
    return 4;
}

/// @param[in] p valid parameters.
/// @param[in] row a row of table 5-1.
/// @return the ID bits of that row, or the empty text when the table has a dash there.
inline std::string id_bits(const Params &p, std::size_t row) { return kTable51[row][table_column(p)]; }

} // namespace ref121

#endif // CCSDS121X0B3_FUZZ_REFERENCE_PARAMS_HPP
