// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// Reference model of CCSDS 122.0-B-2: the segment header (4.2), parts 1A, 1B, 2, 3 and 4, each
// written as a list of bits field by field, in the order and with the widths of tables 4-4 to 4-7.
#ifndef CCSDS122X0B2_FUZZ_REFMODEL_HEADER_HPP
#define CCSDS122X0B2_FUZZ_REFMODEL_HEADER_HPP

#include "bits.hpp"
#include "tables.hpp"

#include <array>
#include <expected>
#include <string>

namespace testing122::reference {

/// Part 1 (4.2.2): Part 1A always, Part 1B when end_image is set.
struct Part1 {
    bool start_image = false;
    bool end_image = false;
    int segment_count = 0; ///< encoded mod 256
    int bit_depth_dc = 1;  ///< encoded mod 32; computed by the segment coder
    int bit_depth_ac = 0;  ///< computed by the segment coder
    int pad_rows = 0;      ///< 0 to 7, Part 1B
};

/// Part 2 (4.2.3). The defaults mean "no limit and no stop": 2^27 bytes (encoded as zero, as the
/// Green Book does), DCStop 0, BitPlaneStop 0, StageStop 3.
struct Part2 {
    Int seg_byte_limit = 134217728; ///< 1 to 2^27, encoded mod 2^27
    bool dc_stop = false;
    int bit_plane_stop = 0; ///< 0 to 31
    int stage_stop = 3;     ///< 0 to 3: stage 1 to stage 4
    bool use_fill = false;
};

/// Part 3 (4.2.4).
struct Part3 {
    Int segment_blocks = 0; ///< S, 1 to 2^20, encoded mod 2^20; set by the segment coder
    bool opt_dc_select = false;
    bool opt_ac_select = false;
};

/// Part 4 (4.2.5).
struct Part4 {
    bool integer_dwt = true;
    bool signed_pixels = false;
    int pixel_bit_depth = 8; ///< 1 to 28
    Int image_width = 32;    ///< encoded mod 2^20
    bool transpose = false;
    int code_word_bytes = 1; ///< 1 to 8
    bool custom_weights = false;
    std::array<int, 10> weight_exponent{}; ///< in the order of Subband, each 0 to 3
};

/// A segment header: which parts are present, and the fields of every part. The fields of an
/// absent part still describe the parameters (the user "must know" them, 4.2.1.3).
struct HeaderFields {
    Part1 p1;
    bool has_part2 = false;
    bool has_part3 = false;
    bool has_part4 = false;
    Part2 p2;
    Part3 p3;
    Part4 p4;
};

/// The weight exponents in effect for the BitShift of every subband (3.9, 4.1): zero for the Float
/// DWT (3.9.2: no weights; custom weights flagged with the Float DWT are ignored here),
/// those of the custom weights when flagged, those of table 3-4 otherwise.
///
/// @param[in] p the Part 4 fields.
/// @return the exponent of each subband, in the order of Subband.
inline std::array<int, 10> effective_exponents(const Part4 &p) {
    if (!p.integer_dwt) {
        return {};
    }
    return p.custom_weights ? p.weight_exponent : kStandardWeightExponent;
}

/// @param[in] bytes the word length in bytes.
/// @return the three bits of the CodeWordLength field (4.2.5.2.8).
inline Bits code_word_length_bits(int bytes) {
    switch (bytes) {
    case 1:
        return "000";
    case 2:
        return "010";
    case 3:
        return "100";
    case 4:
        return "110";
    case 5:
        return "001";
    case 6:
        return "011";
    case 7:
        return "101";
    case 8:
        return "111";
    default:
        fail("code_word_length_bits: 1 to 8 bytes");
    }
}

/// @param[in] v a value.
/// @param[in] width number of bits of the field.
/// @return v mod 2^width as an unsigned binary integer of width bits.
inline Bits field_mod(Int v, int width) {
    Int m = v % pow2(width);
    if (m < 0) {
        m += pow2(width);
    }
    return unsigned_bits(m, width);
}

/// Part 1A, 24 bits (4.2.2.2, table 4-4).
///
/// @param[in] p the Part 1 fields.
/// @param[in] part2 whether Part 2 follows.
/// @param[in] part3 whether Part 3 follows.
/// @param[in] part4 whether Part 4 follows.
/// @return bit 0 StartImgFlag, bit 1 EndImgFlag, bits 2-9 SegmentCount, bits 10-14 BitDepthDC mod
///         32, bits 15-19 BitDepthAC, bit 20 reserved, bits 21, 22, 23 the Part2, Part3, Part4
///         flags.
inline Bits part_1a(const Part1 &p, bool part2, bool part3, bool part4) {
    Bits b;
    b += p.start_image ? '1' : '0';
    b += p.end_image ? '1' : '0';
    b += field_mod(p.segment_count, 8);
    b += field_mod(p.bit_depth_dc, 5);
    b += unsigned_bits(p.bit_depth_ac, 5);
    b += '0';
    b += part2 ? '1' : '0';
    b += part3 ? '1' : '0';
    b += part4 ? '1' : '0';
    return b;
}

/// Part 1B, 8 bits (4.2.2.3).
///
/// @param[in] p the Part 1 fields.
/// @return bits 0-2 PadRows, bits 3-7 reserved zeros.
inline Bits part_1b(const Part1 &p) { return unsigned_bits(p.pad_rows, 3) + "00000"; }

/// Part 2, 40 bits (4.2.3, table 4-5).
///
/// @param[in] p the Part 2 fields.
/// @return bits 0-26 SegByteLimit mod 2^27, bit 27 DCStop, bits 28-32 BitPlaneStop, bits 33-34
///         StageStop, bit 35 UseFill, bits 36-39 reserved zeros.
inline Bits part_2(const Part2 &p) {
    Bits b = field_mod(p.seg_byte_limit, 27);
    b += p.dc_stop ? '1' : '0';
    b += unsigned_bits(p.bit_plane_stop, 5);
    b += unsigned_bits(p.stage_stop, 2);
    b += p.use_fill ? '1' : '0';
    b += "0000";
    return b;
}

/// Part 3, 24 bits (4.2.4, table 4-6).
///
/// @param[in] p the Part 3 fields.
/// @return bits 0-19 S mod 2^20, bit 20 OptDCSelect, bit 21 OptACSelect, bits 22-23 reserved
///         zeros.
inline Bits part_3(const Part3 &p) {
    Bits b = field_mod(p.segment_blocks, 20);
    b += p.opt_dc_select ? '1' : '0';
    b += p.opt_ac_select ? '1' : '0';
    b += "00";
    return b;
}

/// Part 4, 64 bits (4.2.5, table 4-7).
///
/// @param[in] p the Part 4 fields.
/// @return bit 0 DWTtype, bit 1 reserved, bit 2 ExtendedPixelBitDepthFlag, bit 3 SignedPixels,
///         bits 4-7 PixelBitDepth mod 16, bits 8-27 ImageWidth mod 2^20, bit 28 TransposeImg, bits
///         29-31 CodeWordLength, bit 32 CustomWtFlag, bits 33-52 the ten custom weights (zeros
///         when the flag is zero), bits 53-63 reserved zeros.
inline Bits part_4(const Part4 &p) {
    Bits b;
    b += p.integer_dwt ? '1' : '0';
    b += '0';
    b += p.pixel_bit_depth > 16 ? '1' : '0';
    b += p.signed_pixels ? '1' : '0';
    b += field_mod(p.pixel_bit_depth, 4);
    b += field_mod(p.image_width, 20);
    b += p.transpose ? '1' : '0';
    b += code_word_length_bits(p.code_word_bytes);
    b += p.custom_weights ? '1' : '0';
    for (const int e : p.weight_exponent) {
        b += p.custom_weights ? unsigned_bits(e, 2) : Bits("00");
    }
    b += "00000000000";
    return b;
}

/// 4.2.1.1: the segment header, the parts in order.
///
/// @param[in] f the fields.
/// @return the header bits, or the reason why a field is out of its range.
inline std::expected<Bits, std::string> encode_header(const HeaderFields &f) {
    if (f.p1.segment_count < 0 || f.p1.bit_depth_dc < 1 || f.p1.bit_depth_ac < 0 ||
        f.p1.bit_depth_ac > 31 || f.p1.pad_rows < 0 || f.p1.pad_rows > 7) {
        return std::unexpected("part 1: a field is out of range");
    }
    if (f.p1.pad_rows != 0 && !f.p1.end_image) {
        return std::unexpected("part 1: PadRows needs Part 1B, which is only in the last segment");
    }
    if (f.has_part2 &&
        (f.p2.seg_byte_limit < 1 || f.p2.seg_byte_limit > 134217728 || f.p2.bit_plane_stop < 0 ||
         f.p2.bit_plane_stop > 31 || f.p2.stage_stop < 0 || f.p2.stage_stop > 3)) {
        return std::unexpected("part 2: a field is out of range");
    }
    if (f.has_part3 && (f.p3.segment_blocks < 1 || f.p3.segment_blocks > pow2(20))) {
        return std::unexpected("part 3: S out of range");
    }
    if (f.has_part4) {
        if (f.p4.pixel_bit_depth < 1 || f.p4.pixel_bit_depth > 28 || f.p4.image_width < 17 ||
            f.p4.image_width > pow2(20) || f.p4.code_word_bytes < 1 || f.p4.code_word_bytes > 8) {
            return std::unexpected("part 4: a field is out of range");
        }
        for (const int e : f.p4.weight_exponent) {
            if (e < 0 || e > 3) {
                return std::unexpected("part 4: a weight exponent is out of range");
            }
        }
    }
    Bits b = part_1a(f.p1, f.has_part2, f.has_part3, f.has_part4);
    if (f.p1.end_image) {
        b += part_1b(f.p1);
    }
    if (f.has_part2) {
        b += part_2(f.p2);
    }
    if (f.has_part3) {
        b += part_3(f.p3);
    }
    if (f.has_part4) {
        b += part_4(f.p4);
    }
    return b;
}

} // namespace testing122::reference

#endif // CCSDS122X0B2_FUZZ_REFMODEL_HEADER_HPP
