// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_header, described once for the harness (parse) and for the case generator
// (serialize). Mode 0xFF runs the exhaustive checks (the other bytes are ignored); else mode % 2:
//
//   0 fields   a header is described by its fields, written, compared with the literal writer and
//              read back. The record, after the mode byte (offset: size):
//                1: 1   flags 1: bit 0 StartImgFlag, 1 EndImgFlag, 2 Part 2 present, 3 Part 3
//                       present, 4 Part 4 present, 5 DCStop, 6 UseFill, 7 OptDCSelect
//                2: 1   flags 2: bit 0 OptACSelect, 1 integer DWT, 2 SignedPixels, 3 TransposeImg,
//                       4 CustomWtFlag
//                3: 1   SegmentCount                      (any)
//                4: 1   BitDepthDC                        (mod 35: 0 to 34; valid 1 to 32)
//                5: 1   BitDepthAC                        (mod 34: 0 to 33; valid 0 to 31)
//                6: 1   PadRows                           (mod 10: 0 to 9; valid 0 to 7)
//                7: 4   SegByteLimit                      (mod 2^27 + 4; valid 9 or 10 to 2^27)
//                11: 1  BitPlaneStop                      (mod 33; valid 0 to 31)
//                12: 1  StageStop                         (mod 5; valid 0 to 3)
//                13: 4  S                                 (mod 2^20 + 4; valid 1 to 2^20)
//                17: 1  pixel bit depth                   (mod 31; valid 1 to the limit)
//                18: 4  image width                       (mod 2^20 + 40; valid 17 to 2^20)
//                22: 1  code word length in bytes         (mod 10; valid 1 to 8)
//                23: 10 weight exponents HH1 ... LL3      (each mod 5; valid 0 to 3)
//   1 bytes    the rest of the input (at most 64 bytes) is read as a segment header.
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_HEADER_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_HEADER_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::header {

inline constexpr std::uint8_t kEveryMode = 0xFF;
inline constexpr std::size_t kMaxBytes = 64;

enum class Kind : std::uint8_t { Fields, Bytes };

inline constexpr Field kFlags1{.offset = 1, .size = 1};
inline constexpr Field kFlags2{.offset = 2, .size = 1};
inline constexpr Field kCount{.offset = 3, .size = 1};
inline constexpr Field kDepthDc{.offset = 4, .size = 1};
inline constexpr Field kDepthAc{.offset = 5, .size = 1};
inline constexpr Field kPadRows{.offset = 6, .size = 1};
inline constexpr Field kLimit{.offset = 7, .size = 4};
inline constexpr Field kPlane{.offset = 11, .size = 1};
inline constexpr Field kStage{.offset = 12, .size = 1};
inline constexpr Field kBlocks{.offset = 13, .size = 4};
inline constexpr Field kPixelDepth{.offset = 17, .size = 1};
inline constexpr Field kWidth{.offset = 18, .size = 4};
inline constexpr Field kWordBytes{.offset = 22, .size = 1};
inline constexpr std::size_t kWeightsOffset = 23;
inline constexpr std::size_t kRecordSize = 33;

/// The fields of a header, as the harness holds them; the values are numbers, not bits.
struct Fields {
    bool start = false;
    bool end = false;
    bool part2 = false;
    bool part3 = false;
    bool part4 = false;
    bool dc_stop = false;
    bool use_fill = false;
    bool opt_dc = false;
    bool opt_ac = false;
    bool integer = false;
    bool is_signed = false;
    bool transpose = false;
    bool custom = false;
    unsigned count = 0;
    unsigned bit_depth_dc = 0;
    unsigned bit_depth_ac = 0;
    unsigned pad_rows = 0;
    std::uint32_t limit = 0;
    unsigned plane = 0;
    unsigned stage = 0;
    std::uint32_t blocks = 0;
    unsigned pixel_depth = 0;
    std::uint32_t width = 0;
    unsigned word_bytes = 0;
    std::array<unsigned, 10> weights{};
};

struct Input {
    bool every = false;
    Kind kind = Kind::Fields;
    Fields fields;
    std::vector<std::uint8_t> bytes;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    const auto mode = static_cast<std::uint8_t>(get(data, 0, Field{.offset = 0, .size = 1}));
    if (mode == kEveryMode) {
        in.every = true;
        return in;
    }
    in.kind = static_cast<Kind>(mode % 2U);
    if (in.kind == Kind::Bytes) {
        const Region rest = tail_region(data.size(), 1);
        const std::size_t size = std::min(rest.size, kMaxBytes);
        in.bytes.assign(data.begin() + static_cast<std::ptrdiff_t>(rest.start),
                        data.begin() + static_cast<std::ptrdiff_t>(rest.start + size));
        return in;
    }
    Fields &f = in.fields;
    const auto flags1 = static_cast<unsigned>(get(data, 0, kFlags1));
    const auto flags2 = static_cast<unsigned>(get(data, 0, kFlags2));
    f.start = (flags1 & 1U) != 0U;
    f.end = (flags1 & 2U) != 0U;
    f.part2 = (flags1 & 4U) != 0U;
    f.part3 = (flags1 & 8U) != 0U;
    f.part4 = (flags1 & 16U) != 0U;
    f.dc_stop = (flags1 & 32U) != 0U;
    f.use_fill = (flags1 & 64U) != 0U;
    f.opt_dc = (flags1 & 128U) != 0U;
    f.opt_ac = (flags2 & 1U) != 0U;
    f.integer = (flags2 & 2U) != 0U;
    f.is_signed = (flags2 & 4U) != 0U;
    f.transpose = (flags2 & 8U) != 0U;
    f.custom = (flags2 & 16U) != 0U;
    f.count = static_cast<unsigned>(get(data, 0, kCount));
    f.bit_depth_dc = static_cast<unsigned>(get(data, 0, kDepthDc) % 35U);
    f.bit_depth_ac = static_cast<unsigned>(get(data, 0, kDepthAc) % 34U);
    f.pad_rows = static_cast<unsigned>(get(data, 0, kPadRows) % 10U);
    f.limit = static_cast<std::uint32_t>(get(data, 0, kLimit) % ((1ULL << 27) + 4U));
    f.plane = static_cast<unsigned>(get(data, 0, kPlane) % 33U);
    f.stage = static_cast<unsigned>(get(data, 0, kStage) % 5U);
    f.blocks = static_cast<std::uint32_t>(get(data, 0, kBlocks) % ((1ULL << 20) + 4U));
    f.pixel_depth = static_cast<unsigned>(get(data, 0, kPixelDepth) % 31U);
    f.width = static_cast<std::uint32_t>(get(data, 0, kWidth) % ((1ULL << 20) + 40U));
    f.word_bytes = static_cast<unsigned>(get(data, 0, kWordBytes) % 10U);
    for (std::size_t i = 0; i < f.weights.size(); ++i) {
        f.weights[i] = static_cast<unsigned>(
            get(data, 0, Field{.offset = kWeightsOffset + i, .size = 1}) % 5U);
    }
    return in;
}

/// @param[in] in an input with its values in their ranges.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.every) {
        put(out, 0, Field{.offset = 0, .size = 1}, kEveryMode);
        return out;
    }
    put(out, 0, Field{.offset = 0, .size = 1}, static_cast<std::uint64_t>(in.kind));
    if (in.kind == Kind::Bytes) {
        require(in.bytes.size() <= kMaxBytes);
        out.insert(out.end(), in.bytes.begin(), in.bytes.end());
        return out;
    }
    const Fields &f = in.fields;
    put(out, 0, kFlags1,
        (f.start ? 1U : 0U) | (f.end ? 2U : 0U) | (f.part2 ? 4U : 0U) | (f.part3 ? 8U : 0U) |
            (f.part4 ? 16U : 0U) | (f.dc_stop ? 32U : 0U) | (f.use_fill ? 64U : 0U) |
            (f.opt_dc ? 128U : 0U));
    put(out, 0, kFlags2,
        (f.opt_ac ? 1U : 0U) | (f.integer ? 2U : 0U) | (f.is_signed ? 4U : 0U) |
            (f.transpose ? 8U : 0U) | (f.custom ? 16U : 0U));
    put(out, 0, kCount, f.count);
    require(f.bit_depth_dc < 35 && f.bit_depth_ac < 34 && f.pad_rows < 10 &&
            f.limit < (1ULL << 27) + 4U && f.plane < 33 && f.stage < 5 &&
            f.blocks < (1ULL << 20) + 4U && f.pixel_depth < 31 && f.width < (1ULL << 20) + 40U &&
            f.word_bytes < 10);
    put(out, 0, kDepthDc, f.bit_depth_dc);
    put(out, 0, kDepthAc, f.bit_depth_ac);
    put(out, 0, kPadRows, f.pad_rows);
    put(out, 0, kLimit, f.limit);
    put(out, 0, kPlane, f.plane);
    put(out, 0, kStage, f.stage);
    put(out, 0, kBlocks, f.blocks);
    put(out, 0, kPixelDepth, f.pixel_depth);
    put(out, 0, kWidth, f.width);
    put(out, 0, kWordBytes, f.word_bytes);
    for (std::size_t i = 0; i < f.weights.size(); ++i) {
        require(f.weights[i] < 5);
        put(out, 0, Field{.offset = kWeightsOffset + i, .size = 1}, f.weights[i]);
    }
    out.resize(kRecordSize, 0);
    return out;
}

} // namespace inputfmt::header

#endif // CCSDS122X0B2_FUZZ_FORMAT_HEADER_HPP
