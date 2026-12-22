// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_bpe, described once for the harness (parse) and for the case generator
// (serialize). The case is a segment of up to 40 blocks, coded from BitDepthAC - 1 down to the
// stopping point. Mode 0xFF runs the exhaustive checks (the other bytes are ignored); else:
//
//   0      mode     0xFF: exhaustive; anything else: one segment
//   1      blocks   S - 1, mod 40: S from 1 to 40
//   2      spread   mod 12: each raw coefficient is shifted right (arithmetically) by it
//   3      stop     BitPlaneStop, mod 32
//   4      stage    StageStop (the last stage coded of that plane) 1 to 4: 1 + value mod 4
//   5      q        the quantization factor q of the DC coefficients, mod 24: the DC bit of every
//                   plane below it is coded in stage 0
//   6      weights  mod 3: 0 the standard weights (table 3-4), 1 no weights, 2 the weights below
//   7-16   custom   the exponents of the weights of HH1 HL1 LH1 HH2 HL2 LH2 HH3 HL3 LH3 LL3, each
//   mod 4 17...  raw      S x 64 signed 16-bit numbers, little endian, block after block (DC, then
//   the 63
//                   AC coefficients in the order of block_position); the coefficient is the raw
//                   number shifted right by `spread` and then multiplied by the weight of its
//                   subband
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_BPE_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_BPE_HPP

#include "format_bpe_words.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::bpe {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::size_t kMaxBlocks = 40;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kBlocks{.offset = 1, .size = 1};
inline constexpr Field kSpread{.offset = 2, .size = 1};
inline constexpr Field kStop{.offset = 3, .size = 1};
inline constexpr Field kStage{.offset = 4, .size = 1};
inline constexpr Field kQ{.offset = 5, .size = 1};
inline constexpr Field kWeightMode{.offset = 6, .size = 1};
inline constexpr std::size_t kCustomOffset = 7;
inline constexpr std::size_t kRawOffset = 17;
inline constexpr Field kRaw{.offset = 0, .size = 2};

struct Input {
    bool every = false;
    unsigned spread = 0;                           ///< 0 to 11
    unsigned stop_plane = 0;                       ///< 0 to 31
    unsigned stop_stage = 4;                       ///< 1 to 4
    unsigned dc_q = 0;                             ///< 0 to 23
    unsigned weight_mode = 0;                      ///< 0 standard, 1 none, 2 custom
    std::array<unsigned, 10> custom{};             ///< exponents, 0 to 3
    std::vector<std::array<std::int16_t, 64>> raw; ///< the blocks, 1 to 40
};

/// @param[in] in a case.
/// @return the exponents of the weights of the ten subbands in the order of Part 4.
[[nodiscard]] inline std::array<unsigned, 10> weight_exponents(const Input &in) {
    if (in.weight_mode == 0) { // table 3-4: HH1 0; HL1 LH1 HH2 1; HL2 LH2 HH3 2; HL3 LH3 LL3 3
        return {0, 1, 1, 1, 2, 2, 2, 3, 3, 3};
    }
    return in.weight_mode == 1 ? std::array<unsigned, 10>{} : in.custom;
}

/// @param[in] in a case.
/// @param[in] block the block.
/// @param[in] position 0 to 63.
/// @return the coefficient: (raw >> spread) * 2^weight.
[[nodiscard]] inline std::int32_t coefficient(const Input &in, std::size_t block,
                                              unsigned position) {
    const std::int32_t shifted = static_cast<std::int32_t>(in.raw[block][position]) >> in.spread;
    return shifted * (1 << weight_exponents(in)[bpe_words::weight_index(position)]);
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto mode = static_cast<std::uint8_t>(get(data, 0, kMode));
    if (mode == kEveryMode) {
        in.every = true;
        return in;
    }
    const std::size_t blocks = 1U + static_cast<std::size_t>(get(data, 0, kBlocks) % kMaxBlocks);
    in.spread = static_cast<unsigned>(get(data, 0, kSpread) % 12U);
    in.stop_plane = static_cast<unsigned>(get(data, 0, kStop) % 32U);
    in.stop_stage = 1U + static_cast<unsigned>(get(data, 0, kStage) % 4U);
    in.dc_q = static_cast<unsigned>(get(data, 0, kQ) % 24U);
    in.weight_mode = static_cast<unsigned>(get(data, 0, kWeightMode) % 3U);
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        in.custom[i] =
            static_cast<unsigned>(get(data, 0, Field{.offset = kCustomOffset + i, .size = 1}) % 4U);
    }
    in.raw.assign(blocks, std::array<std::int16_t, 64>{});
    for (std::size_t m = 0; m < blocks; ++m) {
        for (std::size_t i = 0; i < 64; ++i) {
            in.raw[m][i] = static_cast<std::int16_t>(
                static_cast<std::uint16_t>(get(data, kRawOffset + 2U * (64U * m + i), kRaw)));
        }
    }
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every) {
        put(out, 0, kMode, kEveryMode);
        return out;
    }
    require(!in.raw.empty() && in.raw.size() <= kMaxBlocks && in.spread < 12 &&
            in.stop_plane < 32 && in.stop_stage >= 1 && in.stop_stage <= 4 && in.dc_q < 24 &&
            in.weight_mode < 3);
    put(out, 0, kMode, 0);
    put(out, 0, kBlocks, in.raw.size() - 1U);
    put(out, 0, kSpread, in.spread);
    put(out, 0, kStop, in.stop_plane);
    put(out, 0, kStage, in.stop_stage - 1U);
    put(out, 0, kQ, in.dc_q);
    put(out, 0, kWeightMode, in.weight_mode);
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        require(in.custom[i] < 4);
        put(out, 0, Field{.offset = kCustomOffset + i, .size = 1}, in.custom[i]);
    }
    for (std::size_t m = 0; m < in.raw.size(); ++m) {
        for (std::size_t i = 0; i < 64; ++i) {
            put(out, kRawOffset + 2U * (64U * m + i), kRaw,
                static_cast<std::uint16_t>(in.raw[m][i]));
        }
    }
    return out;
}

} // namespace inputfmt::bpe

#endif // CCSDS122X0B2_FUZZ_FORMAT_BPE_HPP
