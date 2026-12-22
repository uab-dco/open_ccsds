// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_segment defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): a whole coded segment (header, DC data, AC bit
// depths, bit planes, stopping point, byte limit, fill bits, word length) of the core compared bit
// for bit with the independent reference model of reference/, with the
// segments that the model refuses refused by the core too. Input format: format_segment.hpp.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_SEGMENT_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_SEGMENT_HPP

#include <ccsds122x0b2/core/segment_encoder.hpp>

#include "format_segment.hpp"
#include "output_bpe.hpp"
#include "reference_bridge.hpp"
#include "simple_bit_sink.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// @param[in] in a case.
/// @return the parameters of the segment for the core.
inline ccsds122::SegmentParams segment_params(const inputfmt::segment::Input &in) {
    ccsds122::SegmentParams params;
    params.part1.start_image = in.start_image;
    params.part1.end_image = in.end_image;
    params.part1.segment_count = static_cast<std::uint8_t>(in.segment_count);
    params.part1.pad_rows = static_cast<std::uint8_t>(in.pad_rows);
    params.write_part2 = in.write_part2;
    params.write_part3 = in.write_part3;
    params.write_part4 = in.write_part4;
    params.part2.seg_byte_limit = inputfmt::segment::seg_byte_limit(in);
    params.part2.dc_stop = in.dc_stop;
    params.part2.bit_plane_stop = static_cast<std::uint8_t>(in.bit_plane_stop);
    params.part2.stage_stop = static_cast<std::uint8_t>(in.stage_stop);
    params.part2.use_fill = in.use_fill;
    params.part3.opt_dc_select = in.opt_dc;
    params.part3.opt_ac_select = in.opt_ac;
    params.part4.image_width = 32; // the width and depth of the reference model
    params.part4.pixel_bit_depth = 8;
    params.part4.integer_dwt = in.integer_dwt;
    params.part4.transpose = in.transpose;
    params.part4.code_word_bytes = static_cast<std::uint8_t>(in.word_bytes);
    params.part4.custom_weights = in.weight_mode != 0; // "no weights" is custom weights all zero
    if (in.weight_mode == 2) {
        for (std::size_t i = 0; i < 10; ++i) {
            params.part4.weights.exponent[i] = static_cast<std::uint8_t>(in.custom[i]);
        }
    }
    return params;
}

/// @param[in] in a case.
/// @return the header fields for the reference model.
inline reference::HeaderFields reference_fields(const inputfmt::segment::Input &in) {
    reference::HeaderFields fields;
    fields.p1.start_image = in.start_image;
    fields.p1.end_image = in.end_image;
    fields.p1.segment_count = static_cast<int>(in.segment_count);
    fields.p1.pad_rows = static_cast<int>(in.pad_rows);
    fields.has_part2 = in.write_part2;
    fields.has_part3 = in.write_part3;
    fields.has_part4 = in.write_part4;
    fields.p2.seg_byte_limit = inputfmt::segment::seg_byte_limit(in);
    fields.p2.dc_stop = in.dc_stop;
    fields.p2.bit_plane_stop = static_cast<int>(in.bit_plane_stop);
    fields.p2.stage_stop = static_cast<int>(in.stage_stop);
    fields.p2.use_fill = in.use_fill;
    fields.p3.opt_dc_select = in.opt_dc;
    fields.p3.opt_ac_select = in.opt_ac;
    fields.p4.integer_dwt = in.integer_dwt;
    fields.p4.transpose = in.transpose;
    fields.p4.code_word_bytes = static_cast<int>(in.word_bytes);
    fields.p4.custom_weights = in.weight_mode != 0;
    if (in.weight_mode == 2) {
        for (std::size_t i = 0; i < 10; ++i) {
            fields.p4.weight_exponent[i] = static_cast<int>(in.custom[i]);
        }
    }
    return fields;
}

/// Codes a segment with the core and the reference model, and checks the result.
///
/// @param[in] in a case that is not Every.
/// @return the output text.
inline std::string check_segment(const inputfmt::segment::Input &in) {
    const auto blocks = static_cast<std::uint32_t>(in.raw.size());
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(blocks));
    const ccsds122::ArrayView<std::int32_t> view(storage.data(), storage.size());
    const ccsds122::SegmentBuffer segment(view, blocks);
    std::vector<reference::Block> reference_blocks;
    for (std::uint32_t m = 0; m < blocks; ++m) {
        std::array<std::int32_t, 64> values{};
        for (unsigned i = 0; i < 64; ++i) {
            values[i] = inputfmt::segment::coefficient(in, m, i);
            segment.coefficient(m, i) = values[i];
        }
        reference_blocks.push_back(reference_block(values));
    }
    const ccsds122::SegmentParams params = segment_params(in);
    std::vector<ccsds122::BlockHistory> history(blocks);
    SimpleBitSink sink;
    ccsds122::SegmentResult result;
    const ccsds122::Status status =
        ccsds122::encode_segment(params, segment, {history.data(), history.size()}, sink, result);
    const std::expected<reference::Bits, std::string> expected =
        reference::encode_segment(reference_blocks, reference_fields(in));
    if (blocks > 1) { // memory that is too small is refused
        SimpleBitSink none;
        ccsds122::SegmentResult unused;
        require(ccsds122::encode_segment(params, segment, {history.data(), blocks - 1}, none,
                                         unused) == ccsds122::Status::InsufficientMemory);
    }
    // A segment refused by one is refused by the other.
    require(expected.has_value() == (status == ccsds122::Status::Ok));
    if (!expected) {
        require(status == ccsds122::Status::InvalidParameter && sink.bit_count() == 0);
        return "invalid\n";
    }
    require(sink.text() == *expected);
    const std::uint64_t bits = sink.bit_count();
    const std::uint64_t limit_bits = std::uint64_t{params.part2.seg_byte_limit} * 8;
    require(bits % 8 == 0 && result.total_bytes == bits / 8 && bits <= limit_bits);
    require(result.coded_bits <= bits);
    if (result.truncated) {
        require(bits == limit_bits && result.coded_bits == limit_bits);
    } else if (in.use_fill) {
        require(bits == limit_bits);
    } else {
        require(bits % (8 * std::uint64_t{in.word_bytes}) == 0);
    }
    // The header at the start reads back, with the bit depths of the segment.
    const std::vector<std::uint8_t> bytes = sink.bytes();
    if (bytes.size() >= 20) {
        ccsds122::SegmentHeader header;
        std::size_t consumed = 0;
        const ccsds122::Status read =
            ccsds122::read_segment_header({bytes.data(), bytes.size()}, header, consumed);
        if (read == ccsds122::Status::Ok) { // may be refused when the limit lies inside the header
            require(header.part1.bit_depth_dc == result.bit_depth_dc &&
                    header.part1.bit_depth_ac == result.bit_depth_ac);
            require(header.has_part2 == in.write_part2 && header.has_part3 == in.write_part3 &&
                    header.has_part4 == in.write_part4);
            require(!header.has_part3 || header.part3.segment_blocks == blocks);
        }
    }
    std::string text = "bytes=" + std::to_string(result.total_bytes) +
                       " coded=" + std::to_string(result.coded_bits) +
                       " truncated=" + std::to_string(result.truncated ? 1 : 0) + "\n";
    text += hex(bytes);
    text += "\n";
    return text;
}

/// The checks of the case of kind Every: many pseudo-random segments with every kind of stop, limit
/// and fill, and the prefix property of the byte limit.
inline void check_everything_segment() {
    Seeded seeded(23);
    for (unsigned round = 0; round < 120; ++round) {
        inputfmt::segment::Input in;
        in.spread = static_cast<unsigned>(seeded.next() % 12);
        in.weight_mode = static_cast<unsigned>(seeded.next() % 3);
        in.dc_stop = seeded.next() % 8 == 0;
        in.use_fill = seeded.next() % 3 == 0;
        in.opt_dc = (seeded.next() & 1U) != 0U;
        in.opt_ac = (seeded.next() & 1U) != 0U;
        in.end_image = seeded.next() % 3 != 0;
        in.write_part2 = (seeded.next() & 1U) != 0U;
        in.write_part3 = (seeded.next() & 1U) != 0U;
        in.write_part4 = (seeded.next() & 1U) != 0U;
        in.bit_plane_stop = round % 3 == 0 ? static_cast<unsigned>(seeded.next() % 14) : 0;
        in.stage_stop = round % 3 == 0 ? static_cast<unsigned>(seeded.next() % 4) : 3;
        in.word_bytes = 1 + static_cast<unsigned>(seeded.next() % 8);
        in.limit_units = static_cast<std::uint32_t>(seeded.next() % 400) + 1;
        in.segment_count = static_cast<unsigned>(seeded.next() % 256);
        in.pad_rows = in.end_image ? static_cast<unsigned>(seeded.next() % 8) : 0;
        in.start_image = (seeded.next() & 1U) != 0U;
        in.integer_dwt = seeded.next() % 4 != 0;
        in.transpose = (seeded.next() & 1U) != 0U;
        for (unsigned &e : in.custom) {
            e = static_cast<unsigned>(seeded.next() % 4);
        }
        const std::size_t blocks = in.end_image ? 1 + seeded.next() % 24 : 16 + seeded.next() % 10;
        const unsigned density = static_cast<unsigned>(seeded.next() % 4);
        in.raw.assign(blocks, std::array<std::int16_t, 64>{});
        for (auto &block : in.raw) {
            for (std::int16_t &value : block) {
                const bool present = density == 0 || seeded.next() % (1U << density) == 0;
                value = present ? static_cast<std::int16_t>(seeded.next()) : std::int16_t{0};
            }
        }
        const std::string full = check_segment(in);
        // The same segment with a smaller byte limit is a prefix, when neither is filled.
        if (full != "invalid\n" && !in.use_fill && in.limit_units % 64 != 0) {
            inputfmt::segment::Input cut = in;
            cut.limit_units = in.limit_units / 2 + 1;
            const std::string shorter = check_segment(cut);
            if (shorter != "invalid\n") {
                // After the header, whose Part 2 holds the limit.
                const std::size_t header_hex =
                    2U * (3U + (in.end_image ? 1U : 0U) + (in.write_part2 ? 5U : 0U) +
                          (in.write_part3 ? 3U : 0U) + (in.write_part4 ? 8U : 0U));
                const std::string a = full.substr(full.find('\n') + 1 + header_hex,
                                                  full.size() - full.find('\n') - 2 - header_hex);
                const std::string b =
                    shorter.substr(shorter.find('\n') + 1 + header_hex,
                                   shorter.size() - shorter.find('\n') - 2 - header_hex);
                const std::size_t common = std::min(a.size(), b.size());
                require(a.compare(0, common, b, 0, common) ==
                        0); // the same words up to the shorter end
            }
        }
    }
}

/// @param[in] input the bytes of a case of fuzz_segment.
/// @return the output of the case.
inline std::string segment_output(std::span<const std::uint8_t> input) {
    const inputfmt::segment::Input in = inputfmt::segment::parse(input);
    if (in.every) {
        check_everything_segment();
        return "all segments consistent\n";
    }
    return check_segment(in);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_SEGMENT_HPP
