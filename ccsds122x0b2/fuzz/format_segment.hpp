// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_segment, described once for the harness (parse) and for the case generator
// (serialize). The case is a whole coded segment: a header description and the blocks. Mode 0xFF
// runs the exhaustive checks (the other bytes are ignored); else:
//
//   0      mode     0xFF: exhaustive; anything else: one segment
//   1      blocks   S - 1, mod 40: S from 1 to 40
//   2      spread   mod 12: each raw coefficient is shifted right (arithmetically) by it
//   3      weights  mod 3: 0 the standard weights, 1 custom weights all zero (no weighting), 2 the
//   custom
//                   ones below
//   4      flags    bit 0 DCStop, 1 UseFill, 2 OptDCSelect, 3 OptACSelect, 4 EndImgFlag (the last
//                   segment of its image), 5 Part 2 is written, 6 Part 3 is written, 7 Part 4 is
//                   written
//   5      plane    BitPlaneStop, mod 32
//   6      stage    StageStop, mod 4 (0 stage 1 to 3 stage 4)
//   7      word     the code word length in bytes: 1 + value mod 8
//   8-9    limit    SegByteLimit as a number of words, u16: the limit is word * (value mod 300)
//                   plus word * ceil(10 / word) - so that it is a multiple of the word length and
//                   above 9 - or, when the value is a multiple of 64, 2^27 bytes (and then UseFill
//                   is not allowed: it would write 128 MiB)
//   10     count    SegmentCount
//   11     pad      PadRows, mod 8 (zero unless EndImgFlag)
//   12     flags 2  bit 0 StartImgFlag, bit 1 integer DWT (else float), bit 2 TransposeImg
//   13-22  custom   the exponents of the weights of HH1 ... LL3, each mod 4 (used when weights is
//                   2 and the DWT is the integer one)
//   23...  raw      S x 64 signed 16-bit numbers, little endian, block after block (DC, then the 63
//                   AC coefficients in the order of block_position); the coefficient is the raw
//                   number shifted right by `spread` and then multiplied by the weight of its
//                   subband (the exponent that the segment uses)
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_SEGMENT_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_SEGMENT_HPP

#include "format_bpe.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::segment {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::uint32_t kNoLimit = 1U << 27;

inline constexpr Field kMode{.offset = 0, .size = 1};
inline constexpr Field kBlocks{.offset = 1, .size = 1};
inline constexpr Field kSpread{.offset = 2, .size = 1};
inline constexpr Field kWeights{.offset = 3, .size = 1};
inline constexpr Field kFlags{.offset = 4, .size = 1};
inline constexpr Field kPlane{.offset = 5, .size = 1};
inline constexpr Field kStage{.offset = 6, .size = 1};
inline constexpr Field kWord{.offset = 7, .size = 1};
inline constexpr Field kLimit{.offset = 8, .size = 2};
inline constexpr Field kCount{.offset = 10, .size = 1};
inline constexpr Field kPad{.offset = 11, .size = 1};
inline constexpr Field kFlags2{.offset = 12, .size = 1};
inline constexpr std::size_t kCustomOffset = 13;
inline constexpr std::size_t kRawOffset = 23;
inline constexpr Field kRaw{.offset = 0, .size = 2};

struct Input {
    bool every = false;
    unsigned spread = 0;      ///< 0 to 11
    unsigned weight_mode = 0; ///< 0 standard, 1 none, 2 custom
    bool dc_stop = false;
    bool use_fill = false;
    bool opt_dc = false;
    bool opt_ac = false;
    bool end_image = false;
    bool write_part2 = false;
    bool write_part3 = false;
    bool write_part4 = false;
    unsigned bit_plane_stop = 0;   ///< 0 to 31
    unsigned stage_stop = 3;       ///< 0 to 3
    unsigned word_bytes = 1;       ///< 1 to 8
    std::uint32_t limit_units = 0; ///< the u16 of the file
    unsigned segment_count = 0;    ///< 0 to 255
    unsigned pad_rows = 0;         ///< 0 to 7
    bool start_image = false;
    bool integer_dwt = true;
    bool transpose = false;
    std::array<unsigned, 10> custom{};
    std::vector<std::array<std::int16_t, 64>> raw; ///< 1 to 40 blocks
};

/// @param[in] in a case.
/// @return SegByteLimit in bytes.
[[nodiscard]] inline std::uint32_t seg_byte_limit(const Input &in) {
    if (in.limit_units % 64U == 0U && !in.use_fill) {
        return kNoLimit;
    }
    const std::uint32_t word = in.word_bytes;
    return word * ((10U + word - 1U) / word + in.limit_units % 300U);
}

/// @param[in] in a case.
/// @return the weight exponents of the subbands, in the order of Part 4, that the segment uses.
[[nodiscard]] inline std::array<unsigned, 10> weight_exponents(const Input &in) {
    if (!in.integer_dwt || in.weight_mode == 1) {
        return {};
    }
    if (in.weight_mode == 0) {
        return {0, 1, 1, 1, 2, 2, 2, 3, 3, 3};
    }
    return in.custom;
}

/// @param[in] in a case.
/// @param[in] block the block.
/// @param[in] position 0 to 63.
/// @return the coefficient.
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
    const std::size_t blocks = 1U + static_cast<std::size_t>(get(data, 0, kBlocks) % 40U);
    in.spread = static_cast<unsigned>(get(data, 0, kSpread) % 12U);
    in.weight_mode = static_cast<unsigned>(get(data, 0, kWeights) % 3U);
    const auto flags = static_cast<unsigned>(get(data, 0, kFlags));
    in.dc_stop = (flags & 1U) != 0U;
    in.use_fill = (flags & 2U) != 0U;
    in.opt_dc = (flags & 4U) != 0U;
    in.opt_ac = (flags & 8U) != 0U;
    in.end_image = (flags & 16U) != 0U;
    in.write_part2 = (flags & 32U) != 0U;
    in.write_part3 = (flags & 64U) != 0U;
    in.write_part4 = (flags & 128U) != 0U;
    in.bit_plane_stop = static_cast<unsigned>(get(data, 0, kPlane) % 32U);
    in.stage_stop = static_cast<unsigned>(get(data, 0, kStage) % 4U);
    in.word_bytes = 1U + static_cast<unsigned>(get(data, 0, kWord) % 8U);
    in.limit_units = static_cast<std::uint32_t>(get(data, 0, kLimit));
    in.segment_count = static_cast<unsigned>(get(data, 0, kCount));
    in.pad_rows = in.end_image ? static_cast<unsigned>(get(data, 0, kPad) % 8U) : 0U;
    const auto flags2 = static_cast<unsigned>(get(data, 0, kFlags2));
    in.start_image = (flags2 & 1U) != 0U;
    in.integer_dwt = (flags2 & 2U) != 0U;
    in.transpose = (flags2 & 4U) != 0U;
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
    require(!in.raw.empty() && in.raw.size() <= 40 && in.spread < 12 && in.weight_mode < 3 &&
            in.bit_plane_stop < 32 && in.stage_stop < 4 && in.word_bytes >= 1 &&
            in.word_bytes <= 8 && in.limit_units < 65536 && in.segment_count < 256 &&
            in.pad_rows < 8 && (in.end_image || in.pad_rows == 0));
    put(out, 0, kMode, 0);
    put(out, 0, kBlocks, in.raw.size() - 1U);
    put(out, 0, kSpread, in.spread);
    put(out, 0, kWeights, in.weight_mode);
    put(out, 0, kFlags,
        (in.dc_stop ? 1U : 0U) | (in.use_fill ? 2U : 0U) | (in.opt_dc ? 4U : 0U) |
            (in.opt_ac ? 8U : 0U) | (in.end_image ? 16U : 0U) | (in.write_part2 ? 32U : 0U) |
            (in.write_part3 ? 64U : 0U) | (in.write_part4 ? 128U : 0U));
    put(out, 0, kPlane, in.bit_plane_stop);
    put(out, 0, kStage, in.stage_stop);
    put(out, 0, kWord, in.word_bytes - 1U);
    put(out, 0, kLimit, in.limit_units);
    put(out, 0, kCount, in.segment_count);
    put(out, 0, kPad, in.pad_rows);
    put(out, 0, kFlags2,
        (in.start_image ? 1U : 0U) | (in.integer_dwt ? 2U : 0U) | (in.transpose ? 4U : 0U));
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

} // namespace inputfmt::segment

#endif // CCSDS122X0B2_FUZZ_FORMAT_SEGMENT_HPP
