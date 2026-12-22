// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_bpe_words, described once for the harness (parse) and for the case
// generator (serialize). The case is one block of 64 coefficients. Mode 0xFF runs the exhaustive
// checks (the other bytes are ignored); else:
//
//   0      mode     0xFF: exhaustive; anything else: one block
//   1      spread   mod 12: each raw coefficient is shifted right (arithmetically) by it
//   2-11   weights  the exponent of the weight of HH1 HL1 LH1 HH2 HL2 LH2 HH3 HL3 LH3 LL3, each mod
//   4 12...  raw      64 signed 16-bit numbers, little endian (the DC coefficient, then the 63 AC
//                   coefficients in the order DC, p0 p1 p2, C0 C1 C2, H00 ... H23); the
//                   coefficient is the raw number shifted right by `spread` and then multiplied
//                   by the weight of its subband, so that it is a multiple of 2^BitShift as the
//                   weighted DWT output is
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_BPE_WORDS_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_BPE_WORDS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::bpe_words {

inline constexpr std::uint8_t kEveryMode = 0xFF;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kSpread{.offset = 1, .size = 1};
inline constexpr std::size_t kWeightsOffset = 2;
inline constexpr std::size_t kRawOffset = 12;
inline constexpr Field kRaw{.offset = 0, .size = 2};

/// The subband of each of the 64 positions of a block as the index of its weight in the order of
/// Part 4 (HH1 HL1 LH1 HH2 HL2 LH2 HH3 HL3 LH3 LL3): DC is LL3 (9); p0 p1 p2 are HL3 LH3 HH3 (7,
/// 8, 6); the children of the families are HL2 LH2 HH2 (4, 5, 3); the grandchildren HL1 LH1 HH1
/// (1, 2, 0). Typed here from table 4-2, not taken from the core.
[[nodiscard]] inline std::size_t weight_index(unsigned position) {
    constexpr std::array<std::size_t, 3> kParents = {7, 8, 6};
    constexpr std::array<std::size_t, 3> kChildren = {4, 5, 3};
    constexpr std::array<std::size_t, 3> kGrandchildren = {1, 2, 0};
    if (position == 0) {
        return 9;
    }
    if (position <= 3) {
        return kParents[position - 1];
    }
    if (position <= 15) {
        return kChildren[(position - 4) / 4];
    }
    return kGrandchildren[(position - 16) / 16];
}

struct Input {
    bool every = false;
    unsigned spread = 0;                ///< 0 to 11
    std::array<unsigned, 10> weights{}; ///< exponents, 0 to 3
    std::array<std::int16_t, 64> raw{}; ///< before the shift and the weight
};

/// @param[in] in a case.
/// @param[in] position 0 to 63.
/// @return the coefficient: (raw >> spread) * 2^weight.
[[nodiscard]] inline std::int32_t coefficient(const Input &in, unsigned position) {
    const std::int32_t shifted = static_cast<std::int32_t>(in.raw[position]) >> in.spread;
    return shifted * (1 << in.weights[weight_index(position)]);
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
    in.spread = static_cast<unsigned>(get(data, 0, kSpread) % 12U);
    for (std::size_t i = 0; i < in.weights.size(); ++i) {
        in.weights[i] = static_cast<unsigned>(
            get(data, 0, Field{.offset = kWeightsOffset + i, .size = 1}) % 4U);
    }
    for (std::size_t i = 0; i < in.raw.size(); ++i) {
        in.raw[i] = static_cast<std::int16_t>(
            static_cast<std::uint16_t>(get(data, kRawOffset + 2U * i, kRaw)));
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
    require(in.spread < 12);
    put(out, 0, kMode, 0);
    put(out, 0, kSpread, in.spread);
    for (std::size_t i = 0; i < in.weights.size(); ++i) {
        require(in.weights[i] < 4);
        put(out, 0, Field{.offset = kWeightsOffset + i, .size = 1}, in.weights[i]);
    }
    for (std::size_t i = 0; i < in.raw.size(); ++i) {
        put(out, kRawOffset + 2U * i, kRaw, static_cast<std::uint16_t>(in.raw[i]));
    }
    return out;
}

} // namespace inputfmt::bpe_words

#endif // CCSDS122X0B2_FUZZ_FORMAT_BPE_WORDS_HPP
