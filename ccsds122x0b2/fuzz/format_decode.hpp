// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_decode, described once for the harness (parse) and for the case generator
// (serialize). The case is the values that a decoder is told for the parts that the header omits
// (4.2.1.3) and then an arbitrary byte string, which the harness decodes:
//
//   0      blocks   known S - 1, mod 40 (used when Part 3 is omitted)
//   1      word     known code word length in bytes - 1, mod 8
//   2      flags    bit 0 DCStop, 1 UseFill, 2 OptDCSelect, 3 OptACSelect, 4 integer DWT, 5 custom
//                   weights (the exponents below; else the standard ones for the integer DWT)
//   3      plane    known BitPlaneStop, mod 32
//   4      stage    known StageStop, mod 4
//   5-6    limit    u16: the known SegByteLimit is 2^27 rounded down to a whole number of words
//                   when the value is a multiple of 64, else word * (1 + value mod 300)
//   7-16   custom   the exponents of the weights of HH1 ... LL3, each mod 4
//   17...  stream   the bytes to decode
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_DECODE_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_DECODE_HPP

#include "../../common/fuzz/format_field.hpp"

#include <ccsds122x0b2/core/segment_decoder.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::decode {

inline constexpr Field kBlocks{.offset = 0, .size = 1};
inline constexpr Field kWord{.offset = 1, .size = 1};
inline constexpr Field kFlags{.offset = 2, .size = 1};
inline constexpr Field kPlane{.offset = 3, .size = 1};
inline constexpr Field kStage{.offset = 4, .size = 1};
inline constexpr Field kLimit{.offset = 5, .size = 2};
inline constexpr std::size_t kCustomOffset = 7;
inline constexpr std::size_t kStreamOffset = 17;

struct Input {
    unsigned blocks = 1;     ///< 1 to 40
    unsigned word_bytes = 1; ///< 1 to 8
    bool dc_stop = false;
    bool use_fill = false;
    bool opt_dc = false;
    bool opt_ac = false;
    bool integer_dwt = true;
    bool custom_weights = false;
    unsigned bit_plane_stop = 0; ///< 0 to 31
    unsigned stage_stop = 3;     ///< 0 to 3
    unsigned limit_units = 64;   ///< the u16 of the file
    std::array<unsigned, 10> custom{};
    std::vector<std::uint8_t> stream;
};

/// @param[in] in a case.
/// @return the values of the parts that the header may omit.
[[nodiscard]] inline ccsds122::KnownParts known_parts(const Input &in) {
    ccsds122::KnownParts known;
    known.part2.seg_byte_limit = in.limit_units % 64U == 0U
                                     ? ccsds122::kMaxSegByteLimit / in.word_bytes * in.word_bytes
                                     : in.word_bytes * (1U + in.limit_units % 300U);
    known.part2.dc_stop = in.dc_stop;
    known.part2.bit_plane_stop = static_cast<std::uint8_t>(in.bit_plane_stop);
    known.part2.stage_stop = static_cast<std::uint8_t>(in.stage_stop);
    known.part2.use_fill = in.use_fill;
    known.part3.segment_blocks = in.blocks;
    known.part3.opt_dc_select = in.opt_dc;
    known.part3.opt_ac_select = in.opt_ac;
    known.part4.integer_dwt = in.integer_dwt;
    known.part4.code_word_bytes = static_cast<std::uint8_t>(in.word_bytes);
    known.part4.custom_weights = in.custom_weights;
    if (in.custom_weights) {
        for (std::size_t i = 0; i < in.custom.size(); ++i) {
            known.part4.weights.exponent[i] = static_cast<std::uint8_t>(in.custom[i]);
        }
    }
    return known;
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.blocks = 1U + static_cast<unsigned>(get(data, 0, kBlocks) % 40U);
    in.word_bytes = 1U + static_cast<unsigned>(get(data, 0, kWord) % 8U);
    const auto flags = static_cast<unsigned>(get(data, 0, kFlags));
    in.dc_stop = (flags & 1U) != 0U;
    in.use_fill = (flags & 2U) != 0U;
    in.opt_dc = (flags & 4U) != 0U;
    in.opt_ac = (flags & 8U) != 0U;
    in.integer_dwt = (flags & 16U) != 0U;
    in.custom_weights = (flags & 32U) != 0U;
    in.bit_plane_stop = static_cast<unsigned>(get(data, 0, kPlane) % 32U);
    in.stage_stop = static_cast<unsigned>(get(data, 0, kStage) % 4U);
    in.limit_units = static_cast<unsigned>(get(data, 0, kLimit));
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        in.custom[i] =
            static_cast<unsigned>(get(data, 0, Field{.offset = kCustomOffset + i, .size = 1}) % 4U);
    }
    if (data.size() > kStreamOffset) {
        in.stream.assign(data.begin() + static_cast<std::ptrdiff_t>(kStreamOffset), data.end());
    }
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out;
    if (in.blocks < 1 || in.blocks > 40 || in.word_bytes < 1 || in.word_bytes > 8 ||
        in.bit_plane_stop > 31 || in.stage_stop > 3 || in.limit_units > 65535) {
        std::abort();
    }
    put(out, 0, kBlocks, in.blocks - 1U);
    put(out, 0, kWord, in.word_bytes - 1U);
    put(out, 0, kFlags,
        (in.dc_stop ? 1U : 0U) | (in.use_fill ? 2U : 0U) | (in.opt_dc ? 4U : 0U) |
            (in.opt_ac ? 8U : 0U) | (in.integer_dwt ? 16U : 0U) | (in.custom_weights ? 32U : 0U));
    put(out, 0, kPlane, in.bit_plane_stop);
    put(out, 0, kStage, in.stage_stop);
    put(out, 0, kLimit, in.limit_units);
    for (std::size_t i = 0; i < in.custom.size(); ++i) {
        put(out, 0, Field{.offset = kCustomOffset + i, .size = 1}, in.custom[i]);
    }
    out.resize(kStreamOffset, 0);
    out.insert(out.end(), in.stream.begin(), in.stream.end());
    return out;
}

} // namespace inputfmt::decode

#endif // CCSDS122X0B2_FUZZ_FORMAT_DECODE_HPP
