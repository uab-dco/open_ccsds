// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_header defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): the segment header of the core, written and
// read, against the literal writer and reader of literal_header.hpp, with the refusals (values out
// of range, reserved bits, truncated bytes, memory too small). Input format: format_header.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_HEADER_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_HEADER_HPP

#include <ccsds122x0b2/core/header.hpp>

#include "format_header.hpp"
#include "literal_header.hpp"
#include "test_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// @param[in] f the fields of the harness.
/// @return the header of the core with the same values.
inline ccsds122::SegmentHeader to_core(const inputfmt::header::Fields &f) {
    ccsds122::SegmentHeader h;
    h.part1.start_image = f.start;
    h.part1.end_image = f.end;
    h.part1.segment_count = static_cast<std::uint8_t>(f.count);
    h.part1.bit_depth_dc = f.bit_depth_dc;
    h.part1.bit_depth_ac = f.bit_depth_ac;
    h.part1.pad_rows = static_cast<std::uint8_t>(f.pad_rows);
    h.has_part2 = f.part2;
    h.has_part3 = f.part3;
    h.has_part4 = f.part4;
    h.part2.seg_byte_limit = f.limit;
    h.part2.dc_stop = f.dc_stop;
    h.part2.bit_plane_stop = static_cast<std::uint8_t>(f.plane);
    h.part2.stage_stop = static_cast<std::uint8_t>(f.stage);
    h.part2.use_fill = f.use_fill;
    h.part3.segment_blocks = f.blocks;
    h.part3.opt_dc_select = f.opt_dc;
    h.part3.opt_ac_select = f.opt_ac;
    h.part4.integer_dwt = f.integer;
    h.part4.signed_pixels = f.is_signed;
    h.part4.pixel_bit_depth = f.pixel_depth;
    h.part4.image_width = f.width;
    h.part4.transpose = f.transpose;
    h.part4.code_word_bytes = static_cast<std::uint8_t>(f.word_bytes);
    h.part4.custom_weights = f.custom;
    for (std::size_t i = 0; i < 10; ++i) {
        h.part4.weights.exponent[i] = static_cast<std::uint8_t>(f.weights[i]);
    }
    return h;
}

/// @param[in] h a header read by the core.
/// @return its fields; those of an absent part are zero.
inline inputfmt::header::Fields from_core(const ccsds122::SegmentHeader &h) {
    inputfmt::header::Fields f;
    f.start = h.part1.start_image;
    f.end = h.part1.end_image;
    f.count = h.part1.segment_count;
    f.bit_depth_dc = h.part1.bit_depth_dc;
    f.bit_depth_ac = h.part1.bit_depth_ac;
    f.pad_rows = h.part1.pad_rows;
    f.part2 = h.has_part2;
    f.part3 = h.has_part3;
    f.part4 = h.has_part4;
    if (h.has_part2) {
        f.limit = h.part2.seg_byte_limit;
        f.dc_stop = h.part2.dc_stop;
        f.plane = h.part2.bit_plane_stop;
        f.stage = h.part2.stage_stop;
        f.use_fill = h.part2.use_fill;
    }
    if (h.has_part3) {
        f.blocks = h.part3.segment_blocks;
        f.opt_dc = h.part3.opt_dc_select;
        f.opt_ac = h.part3.opt_ac_select;
    }
    if (h.has_part4) {
        f.integer = h.part4.integer_dwt;
        f.is_signed = h.part4.signed_pixels;
        f.pixel_depth = h.part4.pixel_bit_depth;
        f.width = h.part4.image_width;
        f.transpose = h.part4.transpose;
        f.word_bytes = h.part4.code_word_bytes;
        f.custom = h.part4.custom_weights;
        for (std::size_t i = 0; i < 10; ++i) {
            f.weights[i] = h.part4.weights.exponent[i];
        }
    }
    return f;
}

/// @param[in] a some fields.
/// @param[in] b some fields.
/// @return whether every field is equal.
inline bool same(const inputfmt::header::Fields &a, const inputfmt::header::Fields &b) {
    return literal122::text(a) == literal122::text(b) && a.part2 == b.part2 && a.part3 == b.part3 &&
           a.part4 == b.part4;
}

/// Reads bytes with the core.
///
/// @param[in] bytes the bytes.
/// @param[out] fields the fields read, when Ok.
/// @param[out] consumed the size of the header, when Ok.
/// @return the outcome.
inline literal122::ReadStatus core_read(std::span<const std::uint8_t> bytes,
                                        inputfmt::header::Fields &fields, std::size_t &consumed) {
    ccsds122::SegmentHeader header;
    const ccsds122::Status status =
        ccsds122::read_segment_header({bytes.data(), bytes.size()}, header, consumed);
    switch (status) {
    case ccsds122::Status::Ok:
        fields = from_core(header);
        return literal122::ReadStatus::Ok;
    case ccsds122::Status::TruncatedData:
        require(consumed == 0);
        return literal122::ReadStatus::Truncated;
    case ccsds122::Status::InvalidCodedData:
        require(consumed == 0);
        return literal122::ReadStatus::Invalid;
    case ccsds122::Status::InvalidParameter:
    case ccsds122::Status::InsufficientMemory:
        break;
    }
    require(false);
    return literal122::ReadStatus::Invalid;
}

/// Checks a header given by its fields in every way.
///
/// @param[in] f any fields in the ranges of the format.
/// @return the hexadecimal bytes of the header, or "invalid".
inline std::string check_fields(const inputfmt::header::Fields &f) {
    const ccsds122::SegmentHeader core = to_core(f);
    const bool is_valid = literal122::valid(f);
    require((ccsds122::validate_header(core) == ccsds122::Status::Ok) == is_valid);
    std::array<std::uint8_t, ccsds122::kMaxHeaderBytes> buffer{};
    std::size_t written = 99;
    const ccsds122::Status status =
        ccsds122::write_segment_header(core, {buffer.data(), buffer.size()}, written);
    if (!is_valid) {
        require(status == ccsds122::Status::InvalidParameter && written == 0);
        return "invalid";
    }
    require(status == ccsds122::Status::Ok);
    const std::vector<std::uint8_t> expected = literal122::to_bytes(literal122::write_bits(f));
    require(written == expected.size() && written == ccsds122::header_size(core));
    const std::vector<std::uint8_t> got(buffer.begin(),
                                        buffer.begin() + static_cast<std::ptrdiff_t>(written));
    require(got == expected);
    // Read back, by the core and by the literal reader.
    inputfmt::header::Fields back;
    std::size_t consumed = 0;
    require(core_read(got, back, consumed) == literal122::ReadStatus::Ok);
    require(consumed == written && same(back, literal122::canonical(f)));
    const literal122::ReadResult literal = literal122::read_bits(got);
    require(literal.status == literal122::ReadStatus::Ok && literal.consumed == written &&
            same(literal.fields, literal122::canonical(f)));
    // Every strict prefix is truncated.
    for (std::size_t cut = 0; cut < written; ++cut) {
        const std::span<const std::uint8_t> part(got.data(), cut);
        require(core_read(part, back, consumed) == literal122::ReadStatus::Truncated);
        require(literal122::read_bits(part).status == literal122::ReadStatus::Truncated);
    }
    // Extra bytes after the header are not read.
    std::vector<std::uint8_t> longer = got;
    longer.push_back(0xFF);
    require(core_read(longer, back, consumed) == literal122::ReadStatus::Ok && consumed == written);
    // A reserved bit that is set is refused.
    for (const std::size_t position : literal122::reserved_positions(f)) {
        std::vector<std::uint8_t> flipped = got;
        flipped[position / 8] =
            static_cast<std::uint8_t>(flipped[position / 8] ^ (0x80U >> (position % 8)));
        require(core_read(flipped, back, consumed) == literal122::ReadStatus::Invalid);
        require(literal122::read_bits(flipped).status == literal122::ReadStatus::Invalid);
    }
    // Memory that is too small is refused.
    std::size_t none = 99;
    require(ccsds122::write_segment_header(core, {buffer.data(), written - 1}, none) ==
                ccsds122::Status::InsufficientMemory &&
            none == 0);
    return hex(got);
}

/// Checks a header given by bytes in every way.
///
/// @param[in] bytes any bytes.
/// @return "ok <size> <fields>", "truncated" or "invalid".
inline std::string check_bytes(std::span<const std::uint8_t> bytes) {
    inputfmt::header::Fields fields;
    std::size_t consumed = 0;
    const literal122::ReadStatus status = core_read(bytes, fields, consumed);
    const literal122::ReadResult literal = literal122::read_bits(bytes);
    require(status == literal.status);
    if (status == literal122::ReadStatus::Truncated) {
        return "truncated\n";
    }
    if (status == literal122::ReadStatus::Invalid) {
        return "invalid\n";
    }
    require(consumed == literal.consumed && same(fields, literal.fields));
    // The header is unique: writing what was read gives back the bytes.
    std::array<std::uint8_t, ccsds122::kMaxHeaderBytes> buffer{};
    std::size_t written = 0;
    require(ccsds122::write_segment_header(to_core(fields), {buffer.data(), buffer.size()},
                                           written) == ccsds122::Status::Ok);
    require(written == consumed);
    for (std::size_t i = 0; i < written; ++i) {
        require(buffer[i] == bytes[i]);
    }
    return "ok " + std::to_string(consumed) + " " + literal122::text(fields) + "\n";
}

/// Headers over the whole range of each field, for every set of present parts.
inline void check_everything_header() {
    inputfmt::header::Fields base;
    base.bit_depth_dc = 12;
    base.bit_depth_ac = 10;
    base.limit = 4000;
    base.plane = 3;
    base.stage = 2;
    base.blocks = 64;
    base.pixel_depth = 12;
    base.width = 1024;
    base.word_bytes = 2;
    for (unsigned parts = 0; parts < 16; ++parts) {
        inputfmt::header::Fields f = base;
        f.end = (parts & 1U) != 0U;
        f.part2 = (parts & 2U) != 0U;
        f.part3 = (parts & 4U) != 0U;
        f.part4 = (parts & 8U) != 0U;
        f.integer = true;
        f.start = f.end;
        f.pad_rows = f.end ? 5 : 0;
        static_cast<void>(check_fields(f));
        for (unsigned v = 0; v < 256; v += (parts == 15 ? 1U : 255U)) { // the counter, once in full
            inputfmt::header::Fields g = f;
            g.count = v;
            static_cast<void>(check_fields(g));
        }
        for (unsigned v = 0; v < 40; ++v) { // every other field over its whole range
            inputfmt::header::Fields g = f;
            g.bit_depth_dc = v % 35;
            static_cast<void>(check_fields(g));
            g = f;
            g.bit_depth_ac = v % 34;
            static_cast<void>(check_fields(g));
            g = f;
            g.pad_rows = v % 10;
            static_cast<void>(check_fields(g));
            g = f;
            g.plane = v % 33;
            static_cast<void>(check_fields(g));
            g = f;
            g.stage = v % 5;
            static_cast<void>(check_fields(g));
            g = f;
            g.word_bytes = v % 10;
            g.limit = 8U * 7U * 5U * 3U * (v + 1);
            g.transpose = (v & 1U) != 0U;
            static_cast<void>(check_fields(g));
            g.limit += v % 9U; // not a multiple of the code word length, except when v % 9 is 0
            static_cast<void>(check_fields(g));
            g = f;
            g.custom = (v & 1U) != 0U;
            for (std::size_t i = 0; i < 10; ++i) {
                g.weights[i] = (v >> (i % 8)) % 5U;
            }
            static_cast<void>(check_fields(g));
        }
        for (unsigned depth = 0; depth < 31; ++depth) { // table 3-1 for every kind of DWT and pixel
            for (const bool integer : {false, true}) {
                for (const bool is_signed : {false, true}) {
                    inputfmt::header::Fields g = f;
                    g.pixel_depth = depth;
                    g.integer = integer;
                    g.is_signed = is_signed;
                    static_cast<void>(check_fields(g));
                }
            }
        }
        // The large fields, at their edges.
        for (const std::uint32_t edge :
             {0U, 1U, 8U, 9U, 10U, 11U, 15U, 16U, 17U, 18U, 40U, 41U, 63U, 64U}) {
            for (const std::uint32_t offset : {0U, (1U << 20) - 20U, (1U << 27) - 20U}) {
                inputfmt::header::Fields g = f;
                g.limit = std::min(edge + offset, (1U << 27) + 3U);
                g.limit -= g.limit % 2;
                g.blocks = std::min(edge + offset, (1U << 20) + 3U);
                g.width = std::min(edge + offset, (1U << 20) + 39U);
                static_cast<void>(check_fields(g));
                g.word_bytes = 1;
                g.limit = std::min(edge + offset, (1U << 27) + 3U);
                static_cast<void>(check_fields(g));
            }
        }
        for (const std::uint32_t top : {1U << 20, (1U << 20) + 1U, 1U << 27, (1U << 27) + 1U}) {
            inputfmt::header::Fields g = f;
            g.word_bytes = 1;
            g.limit = top;
            g.blocks = top <= (1U << 20) + 1U ? top : 64U;
            g.width = top <= (1U << 20) + 1U ? top : 64U;
            static_cast<void>(check_fields(g));
        }
    }
}

/// @param[in] input the bytes of a case of fuzz_header.
/// @return the output of the case.
inline std::string header_output(std::span<const std::uint8_t> input) {
    const inputfmt::header::Input in = inputfmt::header::parse(input);
    if (in.every) {
        check_everything_header();
        return "all headers consistent\n";
    }
    if (in.kind == inputfmt::header::Kind::Fields) {
        return check_fields(in.fields) + "\n";
    }
    return check_bytes(in.bytes);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_HEADER_HPP
