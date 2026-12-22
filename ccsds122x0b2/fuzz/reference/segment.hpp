// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the coded segment (4.1 to 4.5): header, initial coding of
// the DC coefficients, additional DC bit planes, AC bit depths, bit planes, then the stopping
// point (DCStop, BitPlaneStop, StageStop), the byte limit (SegByteLimit) and the fill bits
// (UseFill, CodeWordLength) of 4.2.3. The result is the bit string of the segment.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_SEGMENT_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_SEGMENT_HPP

#include "blocks.hpp"
#include "bpe.hpp"
#include "gaggle.hpp"
#include "header.hpp"
#include "reading_switches.hpp"

#include <algorithm>
#include <array>
#include <expected>
#include <string>
#include <utility>
#include <vector>

namespace testing122::reference {

/// Equation 12: the number of bits needed to represent a DC coefficient in two's complement.
///
/// @param[in] c the DC coefficient.
/// @return 1 + ceil(log2 |c|) if c < 0, 1 + ceil(log2(1 + c)) if c >= 0.
inline int dc_bits_needed(Int c) { return c < 0 ? 1 + ceil_log2(-c) : 1 + ceil_log2(1 + c); }

/// Table 4-8: the DC quantization q'.
///
/// @param[in] bit_depth_dc BitDepthDC of the segment.
/// @param[in] bit_depth_ac BitDepthAC of the segment.
/// @return q'.
inline int dc_quantization_q_prime(int bit_depth_dc, int bit_depth_ac) {
    if (bit_depth_dc <= 3) {
        return 0;
    }
    const int excess = bit_depth_dc - (1 + bit_depth_ac / 2);
    if (excess <= 1) {
        return bit_depth_dc - 3;
    }
    if (excess > 10) {
        return bit_depth_dc - 10;
    }
    return 1 + bit_depth_ac / 2;
}

/// Section 4.3.1 to 4.3.2.2 for a segment: the DC quantization factor and the bits of the
/// quantized coefficients.
struct DcInfo {
    int bit_depth_dc = 1;
    int q = 0; ///< equation 15
    int n = 1; ///< equation 17
    std::vector<Int> quantized;
};

/// @param[in] dc the DC coefficients c_0 to c_(S-1).
/// @param[in] bit_depth_ac BitDepthAC of the segment.
/// @param[in] ll3_shift BitShift(LL3).
/// @return BitDepthDC, q, N and the quantized coefficients c'_m = floor(c_m / 2^q) (equation 16).
inline DcInfo dc_info(const std::vector<Int> &dc, int bit_depth_ac, int ll3_shift) {
    DcInfo info;
    for (const Int c : dc) {
        info.bit_depth_dc = std::max(info.bit_depth_dc, dc_bits_needed(c));
    }
    info.q = std::max(dc_quantization_q_prime(info.bit_depth_dc, bit_depth_ac), ll3_shift);
    info.n = std::max(info.bit_depth_dc - info.q, 1);
    for (const Int c : dc) {
        info.quantized.push_back(floor_div(c, pow2(info.q)));
    }
    return info;
}

/// The output of the coding of a segment before the stop, byte limit and fill rules, with the
/// positions where the stop can fall.
struct CodedBody {
    Bits bits;                ///< everything after the header
    Size after_dc = 0;        ///< bit count after 4.3.2 and 4.3.3
    Size after_ac_depths = 0; ///< bit count after 4.4
    /// stage_end[b][s]: bit count at the end of stage s (0 to 4) of bit plane b
    std::vector<std::array<Size, 5>> stage_end;
};

/// 4.3.2, 4.3.3, 4.4, 4.5: codes the DC coefficients, the additional DC bit planes, the AC bit
/// depths and all the bit planes of a segment.
///
/// @param[in] blocks the blocks of the segment, S >= 1.
/// @param[in] exponents the weight exponents (BitShift) of the subbands.
/// @param[in] opt_dc whether the optimum code option selection is used for the DC coefficients.
/// @param[in] opt_ac whether it is used for the AC bit depths.
/// @param[in] switches the reading switches.
/// @param[out] bit_depth_dc BitDepthDC of the segment.
/// @param[out] bit_depth_ac BitDepthAC of the segment.
/// @return the coded body.
inline CodedBody code_body(const std::vector<Block> &blocks, const std::array<int, 10> &exponents,
                           bool opt_dc, bool opt_ac, const ReadingSwitches &switches,
                           int &bit_depth_dc, int &bit_depth_ac) {
    const int ll3_shift = exponents[kLL3];
    std::vector<Int> dc;
    std::vector<int> depth;
    std::vector<AcBlock> ac;
    for (const Block &b : blocks) {
        dc.push_back(b.dc);
        depth.push_back(ac_bit_depth_of_block(b));
        ac.push_back(make_ac_block(b, exponents));
    }
    bit_depth_ac = *std::max_element(depth.begin(), depth.end()); // equation 14
    const DcInfo info = dc_info(dc, bit_depth_ac, ll3_shift);
    bit_depth_dc = info.bit_depth_dc;
    CodedBody out;
    // 4.3.2: the quantized DC coefficients. With N = 1 each coefficient c' (0 or
    // -1) is one bit, its two's-complement bit.
    if (info.n == 1) {
        for (const Int c : info.quantized) {
            out.bits += twos_bits(c, 1);
        }
    } else {
        GaggleInput in;
        in.values = info.quantized;
        in.n = info.n;
        in.xmin = -pow2(info.n - 1);
        in.xmax = pow2(info.n - 1) - 1;
        in.signed_reference = true;
        in.optimum = opt_dc;
        out.bits += encode_gaggles(in, switches);
    }
    // 4.3.3: additional bit planes of the DC coefficients, bit q-1 down to bit max(BitDepthAC,
    // shift) of the two's-complement coefficient. 4.3.1.1 says q - BitDepthAC
    // planes, 4.3.1.7 and 4.3.3.1 q - max{BitDepthAC, BitShift(LL3)}: the second is used; and
    // "(q-1)th most-significant bit" is read as bit index q-1 (0 is the least significant bit).
    const int lowest = std::max(bit_depth_ac, ll3_shift);
    for (int b = info.q - 1; b >= lowest; --b) {
        for (const Int c : dc) {
            out.bits += twos_bit(c, b) == 1 ? '1' : '0';
        }
    }
    out.after_dc = out.bits.size();
    // 4.4: the AC bit depths of the blocks.
    if (bit_depth_ac == 1) {
        for (const int d : depth) {
            out.bits += d == 1 ? '1' : '0';
        }
    } else if (bit_depth_ac > 1) {
        GaggleInput in;
        for (const int d : depth) {
            in.values.push_back(d);
        }
        in.n = ceil_log2(1 + bit_depth_ac); // equation 21
        in.xmin = 0;                        // equation 22
        in.xmax = pow2(in.n) - 1;
        in.signed_reference = false;
        in.optimum = opt_ac;
        out.bits += encode_gaggles(in, switches);
    }
    out.after_ac_depths = out.bits.size();
    // 4.5: the bit planes, from BitDepthAC - 1 down to 0.
    out.stage_end.assign(to_size(bit_depth_ac), std::array<Size, 5>{});
    for (int b = bit_depth_ac - 1; b >= 0; --b) {
        const std::array<Bits, 5> plane =
            encode_plane(ac, depth, dc, b, info.q, ll3_shift, switches);
        for (Size s = 0; s < 5; ++s) {
            out.bits += plane[s];
            out.stage_end[to_size(b)][s] = out.bits.size();
        }
    }
    return out;
}

/// 4.2.3.2.2 to 4.2.3.2.4: the number of bits of the body at which the coding stops.
///
/// @param[in] body the whole coded body.
/// @param[in] p2 the Part 2 fields.
/// @param[in] bit_depth_ac BitDepthAC of the segment.
/// @param[in] switches the reading switches (stop_before_ac_depths_when_no_plane).
/// @return the bit count after the DC information (DCStop), after the stage StageStop of bit plane
///         BitPlaneStop, or the whole body when every plane is coded.
inline Size stop_position(const CodedBody &body, const Part2 &p2, int bit_depth_ac,
                          const ReadingSwitches &switches) {
    if (p2.dc_stop) {
        return body.after_dc;
    }
    if (bit_depth_ac == 0 || p2.bit_plane_stop > bit_depth_ac - 1) {
        return switches.stop_before_ac_depths_when_no_plane ? body.after_dc : body.after_ac_depths;
    }
    return body.stage_end[to_size(p2.bit_plane_stop)][to_size(p2.stage_stop + 1)];
}

/// The size in bytes of a segment header with the parts it has.
///
/// @param[in] f the header fields.
/// @return 3 or 4 bytes for Part 1, plus 5, 3 and 8 for the optional parts present.
inline Size header_bytes(const HeaderFields &f) {
    return (f.p1.end_image ? 4U : 3U) + (f.has_part2 ? 5U : 0U) + (f.has_part3 ? 3U : 0U) +
           (f.has_part4 ? 8U : 0U);
}

/// Produces the coded segment (the whole of 4.1 to 4.5) as a bit string.
///
/// The fields BitDepthDC, BitDepthAC (Part 1A) and S (Part 3) are computed from the blocks; the
/// others are taken from the header fields. The effects of Part 2 (stop, limit, fill) and of Part
/// 4 (weights, word length) apply also when the part is absent from the header: the user then
/// knows these parameters (4.2.1.3). The text does not say what an omitted part
/// means for a segment; the model takes the values of the fields.
///
/// @param[in] blocks the S blocks of the segment, coefficients after weighting or rounding (4.1);
///                   every coefficient is a multiple of 2^BitShift of its subband.
/// @param[in] fields the header fields and so the parameters.
/// @param[in] switches the reading switches.
/// @return the bits of the segment, a whole number of bytes (a multiple of the word length), or
///         the reason why the parameters are invalid.
inline std::expected<Bits, std::string>
encode_segment(const std::vector<Block> &blocks, HeaderFields fields,
               const ReadingSwitches &switches = ReadingSwitches()) {
    const Int count = static_cast<Int>(blocks.size());
    if (count < 1 || count > pow2(20)) {
        return std::unexpected("S out of range (1 to 2^20)");
    }
    if (!fields.p1.end_image && count < 16) {
        return std::unexpected("S < 16 is only allowed in the last segment of an image");
    }
    const std::array<int, 10> exponents = effective_exponents(fields.p4);
    for (const Block &b : blocks) {
        std::vector<std::pair<Int, int>> coefficients;
        coefficients.emplace_back(b.dc, exponents[kLL3]);
        for (Size i = 0; i < 3; ++i) {
            coefficients.emplace_back(b.parent[i], exponents[static_cast<Size>(kParentSubband[i])]);
            for (Size m = 0; m < 4; ++m) {
                coefficients.emplace_back(b.child[i][m],
                                          exponents[static_cast<Size>(kChildSubband[i])]);
                for (Size j = 0; j < 4; ++j) {
                    coefficients.emplace_back(b.grand[i][j][m],
                                              exponents[static_cast<Size>(kGrandSubband[i])]);
                }
            }
        }
        for (const auto &[value, shift] : coefficients) {
            if (value % pow2(shift) != 0) {
                return std::unexpected("a coefficient is not a multiple of 2^BitShift");
            }
        }
    }
    fields.p3.segment_blocks = count;
    const Part2 &p2 = fields.p2;
    if (fields.has_part2 && p2.seg_byte_limit % fields.p4.code_word_bytes != 0) {
        return std::unexpected(
            "SegByteLimit is not a multiple of the word length (4.2.3.2.1 NOTE)");
    }
    int bit_depth_dc = 1;
    int bit_depth_ac = 0;
    const CodedBody body = code_body(blocks, exponents, fields.p3.opt_dc_select,
                                     fields.p3.opt_ac_select, switches, bit_depth_dc, bit_depth_ac);
    fields.p1.bit_depth_dc = bit_depth_dc;
    fields.p1.bit_depth_ac = bit_depth_ac;
    const std::expected<Bits, std::string> header = encode_header(fields);
    if (!header) {
        return header;
    }
    if (fields.has_part2 && to_size(p2.seg_byte_limit) < header_bytes(fields) + 1) {
        return std::unexpected("SegByteLimit leaves no room for data after the header");
    }
    // The limit counts the bytes of the header (4.2.3.2.1 a), also when Part 2 is not written.
    if (to_size(p2.seg_byte_limit) < header_bytes(fields)) {
        return std::unexpected("SegByteLimit is smaller than the header");
    }
    // The stopping point (4.2.3.2.2 to 4.2.3.2.4).
    const Size cut = stop_position(body, p2, bit_depth_ac, switches);
    Bits bits = *header + body.bits.substr(0, cut);
    // The byte limit, then the fill bits (4.2.3.2.1, 4.2.3.2.5). A segment that
    // reaches SegByteLimit is cut at exactly 8 * SegByteLimit bits, wherever that falls (in a
    // codeword, or even in the DC data), after the whole header; the smallest limit is the header
    // size plus one byte (the NOTE gives 9 and 10 for Parts 1 and 2).
    const Size limit_bits = 8 * to_size(p2.seg_byte_limit);
    const Size word_bits = 8 * to_size(fields.p4.code_word_bytes);
    if (bits.size() > limit_bits) {
        bits.resize(limit_bits);
    } else if (p2.use_fill) {
        bits.resize(limit_bits, '0');
    } else {
        bits.resize((bits.size() + word_bits - 1) / word_bits * word_bits, '0');
    }
    return bits;
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_SEGMENT_HPP
