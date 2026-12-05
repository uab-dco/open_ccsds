// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_band_interface, described once for the harness (parse) and for the case
// generator (serialize). The case is a band (a small image) and how it is coded:
//
//   0      width    17 + value mod 40
//   1      height   17 + value mod 40
//   2      depth    1 + value mod 16 (bits per pixel)
//   3      flags    bit 0 signed pixels, 1 float DWT, 2 OptDCSelect, 3 OptACSelect, 4 custom
//                   weights (integer DWT)
//   4      blocks   S = 16 + value mod 48 blocks per segment
//   5      word     1 + value mod 8 bytes per code word
//   6      mode     mod 5: 0 lossless, every part in every segment; 1 lossless, the parts that
//                   repeat only in the first segment; 2 fixed rate (fill); 3 quality stops; 4 a
//                   different byte limit and fill for each segment
//   7-8    rate     u16: the byte limit is words of the length: word * (ceil(10 / word) + value mod
//                   400) bytes, and at least the size of a header
//   9      plane    BitPlaneStop, mod 8 (mode 3)
//   10     stage    StageStop, mod 4 (mode 3)
//   11     chunk    1 + value mod 20 rows for each push of the band encoder
//   12     pattern  mod 4: 0 pseudo-random, 1 ramp, 2 extremes in a checkerboard, 3 constant
//   13-20  seed     u64
//   21-30  custom   the exponents of the weights, each mod 4
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_BAND_INTERFACE_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_BAND_INTERFACE_HPP

#include "../../common/fuzz/format_field.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

namespace inputfmt::band {

inline constexpr Field kWidth{.offset = 0, .size = 1};
inline constexpr Field kHeight{.offset = 1, .size = 1};
inline constexpr Field kDepth{.offset = 2, .size = 1};
inline constexpr Field kFlags{.offset = 3, .size = 1};
inline constexpr Field kBlocks{.offset = 4, .size = 1};
inline constexpr Field kWord{.offset = 5, .size = 1};
inline constexpr Field kMode{.offset = 6, .size = 1};
inline constexpr Field kRate{.offset = 7, .size = 2};
inline constexpr Field kPlane{.offset = 9, .size = 1};
inline constexpr Field kStage{.offset = 10, .size = 1};
inline constexpr Field kChunk{.offset = 11, .size = 1};
inline constexpr Field kPattern{.offset = 12, .size = 1};
inline constexpr Field kSeed{.offset = 13, .size = 8};
inline constexpr std::size_t kCustomOffset = 21;

struct Input {
    unsigned width = 17;  ///< 17 to 56
    unsigned height = 17; ///< 17 to 56
    unsigned depth = 8;   ///< 1 to 16
    bool is_signed = false;
    bool float_dwt = false;
    bool opt_dc = false;
    bool opt_ac = false;
    bool custom_weights = false;
    unsigned blocks = 16;    ///< 16 to 63
    unsigned word_bytes = 1; ///< 1 to 8
    unsigned mode = 0;       ///< 0 to 4
    unsigned rate_units = 0; ///< the u16 of the file
    unsigned plane = 0;      ///< 0 to 7
    unsigned stage = 3;      ///< 0 to 3
    unsigned chunk = 1;      ///< 1 to 20
    unsigned pattern = 0;    ///< 0 to 3
    std::uint64_t seed = 0;
    std::array<unsigned, 10> custom{};
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.width = 17U + static_cast<unsigned>(get(data, 0, kWidth) % 40U);
    in.height = 17U + static_cast<unsigned>(get(data, 0, kHeight) % 40U);
    in.depth = 1U + static_cast<unsigned>(get(data, 0, kDepth) % 16U);
    const auto flags = static_cast<unsigned>(get(data, 0, kFlags));
    in.is_signed = (flags & 1U) != 0U;
    in.float_dwt = (flags & 2U) != 0U;
    in.opt_dc = (flags & 4U) != 0U;
    in.opt_ac = (flags & 8U) != 0U;
    in.custom_weights = (flags & 16U) != 0U;
    in.blocks = 16U + static_cast<unsigned>(get(data, 0, kBlocks) % 48U);
    in.word_bytes = 1U + static_cast<unsigned>(get(data, 0, kWord) % 8U);
    in.mode = static_cast<unsigned>(get(data, 0, kMode) % 5U);
    in.rate_units = static_cast<unsigned>(get(data, 0, kRate));
    in.plane = static_cast<unsigned>(get(data, 0, kPlane) % 8U);
    in.stage = static_cast<unsigned>(get(data, 0, kStage) % 4U);
    in.chunk = 1U + static_cast<unsigned>(get(data, 0, kChunk) % 20U);
    in.pattern = static_cast<unsigned>(get(data, 0, kPattern) % 4U);
    in.seed = get(data, 0, kSeed);
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        in.custom[i] =
            static_cast<unsigned>(get(data, 0, Field{.offset = kCustomOffset + i, .size = 1}) % 4U);
    }
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    if (in.width < 17 || in.width > 56 || in.height < 17 || in.height > 56 || in.depth < 1 ||
        in.depth > 16 || in.blocks < 16 || in.blocks > 63 || in.word_bytes < 1 ||
        in.word_bytes > 8 || in.mode > 4 || in.rate_units > 65535 || in.plane > 7 || in.stage > 3 ||
        in.chunk < 1 || in.chunk > 20 || in.pattern > 3) {
        std::abort();
    }
    std::vector<std::uint8_t> out;
    put(out, 0, kWidth, in.width - 17U);
    put(out, 0, kHeight, in.height - 17U);
    put(out, 0, kDepth, in.depth - 1U);
    put(out, 0, kFlags,
        (in.is_signed ? 1U : 0U) | (in.float_dwt ? 2U : 0U) | (in.opt_dc ? 4U : 0U) |
            (in.opt_ac ? 8U : 0U) | (in.custom_weights ? 16U : 0U));
    put(out, 0, kBlocks, in.blocks - 16U);
    put(out, 0, kWord, in.word_bytes - 1U);
    put(out, 0, kMode, in.mode);
    put(out, 0, kRate, in.rate_units);
    put(out, 0, kPlane, in.plane);
    put(out, 0, kStage, in.stage);
    put(out, 0, kChunk, in.chunk - 1U);
    put(out, 0, kPattern, in.pattern);
    put(out, 0, kSeed, in.seed);
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        put(out, 0, Field{.offset = kCustomOffset + i, .size = 1}, in.custom[i]);
    }
    return out;
}

} // namespace inputfmt::band

#endif // CCSDS122X0B2_FUZZ_FORMAT_BAND_INTERFACE_HPP
