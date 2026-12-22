// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_HEADER_HPP
#define CCSDS122X0B2_CORE_HEADER_HPP

// Hardware-ready core (C++17). The segment header (4.2): Part 1 (1A and, for the last segment of
// an image, 1B), and the optional Parts 2, 3 and 4. Bit 0 of a part is the most significant bit
// of its first byte. This module writes and reads one header as it stands; which parts a stream
// omits, and which values persist from earlier segments when a part is omitted, is the business
// of the caller (4.2.1.3).
//
// Values are held as the quantity they stand for: a field that holds a value modulo a power of
// two (BitDepthDC, SegByteLimit, S, ImageWidth, 4.2.2.2.4, 4.2.3.2.1, 4.2.4.2.1, 4.2.5.2.6) holds
// the largest value when the field is zero.

#include <ccsds122x0b2/core/array_view.hpp>
#include <ccsds122x0b2/core/contracts.hpp>
#include <ccsds122x0b2/core/image_params.hpp>
#include <ccsds122x0b2/core/limits.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>
#include <ccsds122x0b2/core/status.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// Part 1 (4.2.2): Part 1A, and Part 1B when end_image is set.
struct HeaderPart1 {
    bool start_image = false;       ///< StartImgFlag
    bool end_image = false;         ///< EndImgFlag; Part 1B follows Part 1A when set
    std::uint8_t segment_count = 0; ///< SegmentCount, 0 to 255
    std::uint32_t bit_depth_dc = 1; ///< BitDepthDC, 1 to 32
    std::uint32_t bit_depth_ac = 0; ///< BitDepthAC, 0 to 31
    std::uint8_t pad_rows = 0;      ///< PadRows, 0 to 7; must be 0 unless end_image
};

/// Part 2 (4.2.3).
struct HeaderPart2 {
    std::uint32_t seg_byte_limit = kMaxSegByteLimit; ///< SegByteLimit, 1 to 2^27
    bool dc_stop = false;                            ///< DCStop
    std::uint8_t bit_plane_stop = 0;                 ///< BitPlaneStop, 0 to 31
    std::uint8_t stage_stop = 3;                     ///< StageStop, 0 (stage 1) to 3 (stage 4)
    bool use_fill = false;                           ///< UseFill
};

/// Part 3 (4.2.4).
struct HeaderPart3 {
    std::uint32_t segment_blocks = kMinSegmentBlocks; ///< S, 1 to 2^20
    bool opt_dc_select = false;                       ///< OptDCSelect (optimum selection of k)
    bool opt_ac_select = false;                       ///< OptACSelect
};

/// Part 4 (4.2.5).
struct HeaderPart4 {
    bool integer_dwt = true;           ///< DWTtype: integer (1) or float (0)
    bool signed_pixels = false;        ///< SignedPixels
    std::uint32_t pixel_bit_depth = 8; ///< input pixel bit depth R (ExtendedPixelBitDepthFlag and
                                       ///< PixelBitDepth), within the limit of table 3-1
    std::uint32_t image_width = kMinImageWidth; ///< ImageWidth, 17 to 2^20
    bool transpose = false;                     ///< TransposeImg
    std::uint8_t code_word_bytes = 1;           ///< CodeWordLength as a number of bytes, 1 to 8
    bool custom_weights = false;                ///< CustomWtFlag
    SubbandWeights weights; ///< custom weight exponents; all zero unless custom_weights
};

/// A segment header: Part 1 and the optional parts that are present.
struct SegmentHeader {
    HeaderPart1 part1;
    bool has_part2 = false;
    bool has_part3 = false;
    bool has_part4 = false;
    HeaderPart2 part2;
    HeaderPart3 part3;
    HeaderPart4 part4;
};

/// @req 4.2.5.2.8 table of CodeWordLength: the length of a code word in bytes for the 3-bit field.
///
/// @param[in] field the field, 0 to 7 (000 to 111).
/// @return 1, 5, 2, 6, 3, 7, 4, 8 bytes for the fields 0 to 7.
[[nodiscard]] constexpr unsigned code_word_bytes_of_field(unsigned field) noexcept {
    internal::assert_precondition(field < 8U);
    constexpr std::array<unsigned, 8> kBytes = {1U, 5U, 2U, 6U, 3U, 7U, 4U, 8U};
    return kBytes[field];
}

/// @req 4.2.5.2.8 The 3-bit field for a length of the code word.
///
/// @param[in] bytes 1 to 8.
/// @return the field (000 for 8 bits, 010 for 16, 100 for 24, 110 for 32, 001 for 40, 011 for 48,
/// 101 for 56, 111 for 64).
[[nodiscard]] constexpr unsigned field_of_code_word_bytes(unsigned bytes) noexcept {
    internal::assert_in_range(bytes, 1U, kMaxCodeWordBytes);
    constexpr std::array<unsigned, 9> kFields = {0U, 0U, 2U, 4U, 6U, 1U, 3U, 5U, 7U}; // by length
    return kFields[bytes];
}

/// @req 4.2.1 The size of a header in bytes.
///
/// @param[in] header any header.
/// @return 3 for Part 1A, 1 more for Part 1B when end_image is set, 5, 3 and 8 for each optional
/// part present.
[[nodiscard]] constexpr std::size_t header_size(const SegmentHeader &header) noexcept {
    std::size_t size = kPart1aBytes;
    size += header.part1.end_image ? kPart1bBytes : 0U;
    size += header.has_part2 ? kPart2Bytes : 0U;
    size += header.has_part3 ? kPart3Bytes : 0U;
    size += header.has_part4 ? kPart4Bytes : 0U;
    return size;
}

/// @req 4.2 Checks that every field of a header is in its range and that the parts agree, which
/// is what a compressor must satisfy and what the reader checks on what it reads.
///
/// @param[in] header any header.
/// @return Ok; InvalidParameter when a value is outside the range given at its member, when
/// pad_rows is not 0 although end_image is not set, when S is below 16 in a segment that is not the
/// last, when SegByteLimit is 0 (a value of the field, not of the limit), when the weights are not
/// zero although custom_weights is not set, or when Parts 2 and 4 are both present and SegByteLimit
/// is not a multiple of the code word length (4.2.3.2.1 NOTE, which reads "must").
[[nodiscard]] constexpr Status validate_header_fields(const SegmentHeader &header) noexcept {
    const HeaderPart1 &p1 = header.part1;
    if (p1.bit_depth_dc < 1U || p1.bit_depth_dc > kMaxBitDepthDc ||
        p1.bit_depth_ac > kMaxBitDepthAc || p1.pad_rows >= kPaddingMultiple ||
        (!p1.end_image && p1.pad_rows != 0U)) {
        return Status::InvalidParameter;
    }
    if (header.has_part2) {
        const HeaderPart2 &p2 = header.part2;
        if (p2.seg_byte_limit < 1U || p2.seg_byte_limit > kMaxSegByteLimit ||
            p2.bit_plane_stop > 31U || p2.stage_stop > 3U) {
            return Status::InvalidParameter;
        }
    }
    if (header.has_part3 && !is_valid_segment_size(header.part3.segment_blocks, p1.end_image)) {
        return Status::InvalidParameter;
    }
    if (header.has_part4) {
        const HeaderPart4 &p4 = header.part4;
        bool weights_ok = true;
        for (const std::uint8_t e : p4.weights.exponent) {
            weights_ok = weights_ok && e <= kMaxWeightExponent && (p4.custom_weights || e == 0U);
        }
        const std::uint32_t max_depth = max_pixel_bit_depth(p4.integer_dwt, p4.signed_pixels);
        if (p4.pixel_bit_depth < kMinPixelBitDepth || p4.pixel_bit_depth > max_depth ||
            p4.image_width < kMinImageWidth || p4.image_width > kMaxImageWidth ||
            p4.code_word_bytes < 1U || p4.code_word_bytes > kMaxCodeWordBytes || !weights_ok) {
            return Status::InvalidParameter;
        }
        if (header.has_part2 && header.part2.seg_byte_limit % p4.code_word_bytes != 0U) {
            return Status::InvalidParameter;
        }
    }
    return Status::Ok;
}

/// @req 4.2.3.2.1 note Checks a header as validate_header_fields does and also that SegByteLimit
/// leaves room for at least one byte after the header that is written: 9 bytes with Parts 1A
/// and 2, 10 with Part 1B, as the NOTE says, and the size of the header plus one when Parts 3 and 4
/// are present too. Only a header with Part 2 has a SegByteLimit to check.
///
/// @param[in] header any header.
/// @return Ok, or InvalidParameter as validate_header_fields, or when SegByteLimit is not above
/// header_size(header).
[[nodiscard]] constexpr Status validate_header(const SegmentHeader &header) noexcept {
    if (validate_header_fields(header) != Status::Ok) {
        return Status::InvalidParameter;
    }
    if (header.has_part2 && header.part2.seg_byte_limit <= header_size(header)) {
        return Status::InvalidParameter;
    }
    return Status::Ok;
}

namespace internal {

/// @param[in] bytes a number of bytes.
/// @return the number of bits.
[[nodiscard]] constexpr std::size_t bits_of_bytes(unsigned bytes) noexcept {
    return std::size_t{bytes} * 8U;
}

/// Asserts that a value fits in a number of bits.
///
/// @param[in] value the value.
/// @param[in] width the number of bits, 1 to 32.
constexpr void assert_value_fits([[maybe_unused]] std::uint32_t value,
                                 [[maybe_unused]] unsigned width) noexcept {
    assert(width == 32U || value < (std::uint32_t{1} << width));
}

/// Sets `width` bits of a byte array to a value, bit 0 being the most significant bit of byte 0.
///
/// @param[in,out] bytes the array.
/// @param[in] first the number of the first bit.
/// @param[in] width the number of bits, 1 to 32.
/// @param[in] value the value, below 2^width; the most significant bit goes to bit `first`.
inline void set_bits(ArrayView<std::uint8_t> bytes, std::size_t first, unsigned width,
                     std::uint32_t value) noexcept {
    assert_in_range(width, 1U, 32U);
    assert_value_fits(value, width);
    for (unsigned i = 0U; i < width; ++i) {
        const std::size_t bit = first + i;
        const std::uint32_t one = (value >> (width - 1U - i)) & 1U;
        const unsigned shift = 7U - static_cast<unsigned>(bit % 8U);
        const unsigned mask = 1U << shift;
        const unsigned old = bytes[bit / 8U];
        const unsigned updated = (old & ~mask) | (one != 0U ? mask : 0U);
        bytes[bit / 8U] = static_cast<std::uint8_t>(updated);
    }
}

/// Reads `width` bits of a byte array, bit 0 being the most significant bit of byte 0.
///
/// @param[in] bytes the array.
/// @param[in] first the number of the first bit.
/// @param[in] width the number of bits, 1 to 32.
/// @return the value; the bit `first` is its most significant bit.
[[nodiscard]] inline std::uint32_t get_bits(ArrayView<const std::uint8_t> bytes, std::size_t first,
                                            unsigned width) noexcept {
    assert_in_range(width, 1U, 32U);
    std::uint32_t value = 0U;
    for (unsigned i = 0U; i < width; ++i) {
        const std::size_t bit = first + i;
        const unsigned shift = 7U - static_cast<unsigned>(bit % 8U);
        value = (value << 1U) | ((static_cast<std::uint32_t>(bytes[bit / 8U]) >> shift) & 1U);
    }
    return value;
}

} // namespace internal

/// @req 4.2.2 to 4.2.5 Writes a segment header: Part 1A, Part 1B if end_image is set, then the
/// parts that are present, in this order (4.2.1.1); reserved bits are zero (4.2.1.2).
///
/// @param[in] header a header for which validate_header gives Ok.
/// @param[out] out receives header_size(header) bytes.
/// @param[out] written the number of bytes written when Ok; 0 otherwise.
/// @return Ok; InvalidParameter when validate_header does not give Ok; InsufficientMemory when out
/// is smaller than header_size(header).
[[nodiscard]] inline Status write_segment_header(const SegmentHeader &header,
                                                 ArrayView<std::uint8_t> out,
                                                 std::size_t &written) noexcept {
    written = 0U;
    if (validate_header(header) != Status::Ok) {
        return Status::InvalidParameter;
    }
    const std::size_t size = header_size(header);
    if (out.size() < size) {
        return Status::InsufficientMemory;
    }
    for (std::size_t i = 0U; i < size; ++i) {
        out[i] = 0U;
    }
    const HeaderPart1 &p1 = header.part1;
    std::size_t at = 0U; // first bit of the part being written
    // Part 1A (4.2.2.2): the field BitDepthDC holds BitDepthDC mod 32.
    internal::set_bits(out, at + 0U, 1U, p1.start_image ? 1U : 0U);
    internal::set_bits(out, at + 1U, 1U, p1.end_image ? 1U : 0U);
    internal::set_bits(out, at + 2U, 8U, p1.segment_count);
    internal::set_bits(out, at + 10U, 5U, p1.bit_depth_dc % 32U);
    internal::set_bits(out, at + 15U, 5U, p1.bit_depth_ac);
    internal::set_bits(out, at + 21U, 1U, header.has_part2 ? 1U : 0U);
    internal::set_bits(out, at + 22U, 1U, header.has_part3 ? 1U : 0U);
    internal::set_bits(out, at + 23U, 1U, header.has_part4 ? 1U : 0U);
    at += internal::bits_of_bytes(kPart1aBytes);
    if (p1.end_image) { // Part 1B (4.2.2.3)
        internal::set_bits(out, at + 0U, 3U, p1.pad_rows);
        at += internal::bits_of_bytes(kPart1bBytes);
    }
    if (header.has_part2) { // Part 2 (4.2.3.2)
        const HeaderPart2 &p2 = header.part2;
        internal::set_bits(out, at + 0U, 27U, p2.seg_byte_limit % kMaxSegByteLimit);
        internal::set_bits(out, at + 27U, 1U, p2.dc_stop ? 1U : 0U);
        internal::set_bits(out, at + 28U, 5U, p2.bit_plane_stop);
        internal::set_bits(out, at + 33U, 2U, p2.stage_stop);
        internal::set_bits(out, at + 35U, 1U, p2.use_fill ? 1U : 0U);
        at += internal::bits_of_bytes(kPart2Bytes);
    }
    if (header.has_part3) { // Part 3 (4.2.4.2)
        const HeaderPart3 &p3 = header.part3;
        internal::set_bits(out, at + 0U, 20U, p3.segment_blocks % kMaxSegmentBlocks);
        internal::set_bits(out, at + 20U, 1U, p3.opt_dc_select ? 1U : 0U);
        internal::set_bits(out, at + 21U, 1U, p3.opt_ac_select ? 1U : 0U);
        at += internal::bits_of_bytes(kPart3Bytes);
    }
    if (header.has_part4) { // Part 4 (4.2.5.2)
        const HeaderPart4 &p4 = header.part4;
        internal::set_bits(out, at + 0U, 1U, p4.integer_dwt ? 1U : 0U);
        internal::set_bits(out, at + 2U, 1U, p4.pixel_bit_depth > 16U ? 1U : 0U);
        internal::set_bits(out, at + 3U, 1U, p4.signed_pixels ? 1U : 0U);
        internal::set_bits(out, at + 4U, 4U, p4.pixel_bit_depth % 16U);
        internal::set_bits(out, at + 8U, 20U, p4.image_width % kMaxImageWidth);
        internal::set_bits(out, at + 28U, 1U, p4.transpose ? 1U : 0U);
        internal::set_bits(out, at + 29U, 3U, field_of_code_word_bytes(p4.code_word_bytes));
        internal::set_bits(out, at + 32U, 1U, p4.custom_weights ? 1U : 0U);
        for (std::size_t s = 0U; s < kSubbandCount; ++s) {
            internal::set_bits(out, at + 33U + 2U * s, 2U, p4.weights.exponent[s]);
        }
        at += internal::bits_of_bytes(kPart4Bytes);
    }
    written = at / 8U;
    return Status::Ok;
}

namespace internal {

/// Reads Part 4 from its 8 bytes.
///
/// @param[in] bytes at least 8 bytes starting at Part 4.
/// @param[in] first the number of the first bit of Part 4 in the array.
/// @param[out] p4 the part read, when Ok.
/// @return Ok; InvalidCodedData when a reserved bit is set or the pixel bit depth is not one that
/// the integer or float DWT allows (including 32, which the fields can hold).
[[nodiscard]] inline Status read_part4(ArrayView<const std::uint8_t> bytes, std::size_t first,
                                       HeaderPart4 &p4) noexcept {
    if (get_bits(bytes, first + 1U, 1U) != 0U || get_bits(bytes, first + 53U, 11U) != 0U) {
        return Status::InvalidCodedData;
    }
    p4.integer_dwt = get_bits(bytes, first + 0U, 1U) != 0U;
    p4.signed_pixels = get_bits(bytes, first + 3U, 1U) != 0U;
    const bool extended = get_bits(bytes, first + 2U, 1U) != 0U;
    const std::uint32_t depth_field = get_bits(bytes, first + 4U, 4U);
    // 4.2.5.2.3 note: flag and field together are the depth, except that 16 is sent as flag 0 and
    // field 0 (so flag 1 and field 0, which would be 32, is above every limit).
    if (extended) {
        p4.pixel_bit_depth = 16U + (depth_field == 0U ? 16U : depth_field);
    } else {
        p4.pixel_bit_depth = depth_field == 0U ? 16U : depth_field;
    }
    const std::uint32_t width_field = get_bits(bytes, first + 8U, 20U);
    p4.image_width = width_field == 0U ? kMaxImageWidth : width_field;
    p4.transpose = get_bits(bytes, first + 28U, 1U) != 0U;
    p4.code_word_bytes =
        static_cast<std::uint8_t>(code_word_bytes_of_field(get_bits(bytes, first + 29U, 3U)));
    p4.custom_weights = get_bits(bytes, first + 32U, 1U) != 0U;
    for (std::size_t s = 0U; s < kSubbandCount; ++s) {
        p4.weights.exponent[s] =
            static_cast<std::uint8_t>(get_bits(bytes, first + 33U + 2U * s, 2U));
    }
    return Status::Ok;
}

} // namespace internal

/// @req 4.2.2 to 4.2.5 Reads a segment header from the start of a byte string.
///
/// @param[in] in the bytes of the segment.
/// @param[out] header the header when Ok; unspecified otherwise.
/// @param[out] consumed the size of the header in bytes when Ok; 0 otherwise.
/// @return Ok; TruncatedData when the bytes end before the header does (the header is then not
/// known to be valid); InvalidCodedData when a reserved bit is not zero, when a value is outside
/// its range or the parts disagree (everything validate_header refuses, including a pixel bit
/// depth above the limit of table 3-1).
[[nodiscard]] inline Status read_segment_header(ArrayView<const std::uint8_t> in,
                                                SegmentHeader &header,
                                                std::size_t &consumed) noexcept {
    consumed = 0U;
    header = SegmentHeader{};
    if (in.size() < kPart1aBytes) {
        return Status::TruncatedData;
    }
    HeaderPart1 &p1 = header.part1;
    p1.start_image = internal::get_bits(in, 0U, 1U) != 0U;
    p1.end_image = internal::get_bits(in, 1U, 1U) != 0U;
    p1.segment_count = static_cast<std::uint8_t>(internal::get_bits(in, 2U, 8U));
    const std::uint32_t depth_dc = internal::get_bits(in, 10U, 5U);
    p1.bit_depth_dc = depth_dc == 0U ? kMaxBitDepthDc : depth_dc; // 0 stands for 32
    p1.bit_depth_ac = internal::get_bits(in, 15U, 5U);
    header.has_part2 = internal::get_bits(in, 21U, 1U) != 0U;
    header.has_part3 = internal::get_bits(in, 22U, 1U) != 0U;
    header.has_part4 = internal::get_bits(in, 23U, 1U) != 0U;
    const bool reserved_1a = internal::get_bits(in, 20U, 1U) != 0U;
    const std::size_t size = header_size(header);
    if (in.size() < size) {
        return Status::TruncatedData;
    }
    std::size_t at = internal::bits_of_bytes(kPart1aBytes);
    bool reserved = reserved_1a;
    if (p1.end_image) {
        p1.pad_rows = static_cast<std::uint8_t>(internal::get_bits(in, at, 3U));
        reserved = reserved || internal::get_bits(in, at + 3U, 5U) != 0U;
        at += internal::bits_of_bytes(kPart1bBytes);
    }
    if (header.has_part2) {
        HeaderPart2 &p2 = header.part2;
        const std::uint32_t limit = internal::get_bits(in, at, 27U);
        p2.seg_byte_limit = limit == 0U ? kMaxSegByteLimit : limit;
        p2.dc_stop = internal::get_bits(in, at + 27U, 1U) != 0U;
        p2.bit_plane_stop = static_cast<std::uint8_t>(internal::get_bits(in, at + 28U, 5U));
        p2.stage_stop = static_cast<std::uint8_t>(internal::get_bits(in, at + 33U, 2U));
        p2.use_fill = internal::get_bits(in, at + 35U, 1U) != 0U;
        reserved = reserved || internal::get_bits(in, at + 36U, 4U) != 0U;
        at += internal::bits_of_bytes(kPart2Bytes);
    }
    if (header.has_part3) {
        HeaderPart3 &p3 = header.part3;
        const std::uint32_t blocks = internal::get_bits(in, at, 20U);
        p3.segment_blocks = blocks == 0U ? kMaxSegmentBlocks : blocks;
        p3.opt_dc_select = internal::get_bits(in, at + 20U, 1U) != 0U;
        p3.opt_ac_select = internal::get_bits(in, at + 21U, 1U) != 0U;
        reserved = reserved || internal::get_bits(in, at + 22U, 2U) != 0U;
        at += internal::bits_of_bytes(kPart3Bytes);
    }
    if (header.has_part4 && internal::read_part4(in, at, header.part4) != Status::Ok) {
        reserved = true; // a reserved bit of Part 4 is set
    }
    if (reserved || validate_header(header) != Status::Ok) {
        return Status::InvalidCodedData;
    }
    consumed = size;
    return Status::Ok;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_HEADER_HPP
