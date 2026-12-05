// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_truncate defines for an input, shared by the harness and by the
// expected-output check (main/check_expected.cpp): a coded segment (the input format of
// fuzz_segment, format_segment.hpp) is cut at many bit positions and each prefix is decoded.
//
// Properties: a header that is not whole is truncated data and nothing else is; any other prefix
// decodes, with everything that was complete in it; the end is DataEnded exactly before the end
// position of the whole segment; what is known about each coefficient only grows with the
// prefix (the interval of values shrinks inside the one of the shorter prefix), the coefficient
// of the encoder is inside every interval, and the whole segment decodes to exactly the
// coefficients that were coded when nothing cut or stopped the coding.
#ifndef CCSDS122X0B2_FUZZ_OUTPUT_TRUNCATE_HPP
#define CCSDS122X0B2_FUZZ_OUTPUT_TRUNCATE_HPP

#include "decode_support.hpp"
#include "output_segment.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

namespace truncate_detail {

/// @param[in] a an interval.
/// @param[in] b another.
/// @return whether a is inside b.
inline bool inside(const Interval &a, const Interval &b) {
    return a.low >= b.low && a.high <= b.high;
}

} // namespace truncate_detail

/// @param[in] in a case that is not Every.
/// @return the output text.
inline std::string check_truncate(const inputfmt::segment::Input &in) {
    const auto blocks = static_cast<std::uint32_t>(in.raw.size());
    std::vector<std::int32_t> storage(ccsds122::segment_buffer_size(blocks));
    const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, blocks);
    for (std::uint32_t m = 0; m < blocks; ++m) {
        for (unsigned i = 0; i < 64; ++i) {
            segment.coefficient(m, i) = inputfmt::segment::coefficient(in, m, i);
        }
    }
    const std::vector<std::int32_t> original = storage;
    ccsds122::SegmentParams params = segment_params(in);
    std::vector<ccsds122::BlockHistory> history(blocks);
    SimpleBitSink sink;
    ccsds122::SegmentResult result;
    if (ccsds122::encode_segment(params, segment, {history.data(), history.size()}, sink, result) !=
        ccsds122::Status::Ok) {
        return "invalid\n";
    }
    const std::vector<std::uint8_t> bytes = sink.bytes();
    ccsds122::KnownParts known;
    known.part2 = params.part2;
    known.part3.segment_blocks = blocks;
    known.part3.opt_dc_select = params.part3.opt_dc_select;
    known.part3.opt_ac_select = params.part3.opt_ac_select;
    known.part4 = params.part4;
    constexpr std::uint64_t kAll = std::numeric_limits<std::uint64_t>::max();
    const Decoded full = decode(bytes, kAll, known, 64);
    require(full.status == ccsds122::Status::Ok && !full.too_large);
    check_structure(full);
    require(full.info.end != ccsds122::SegmentEnd::DataEnded);
    require(full.info.consumed_bytes == result.total_bytes);
    require(full.info.setup.part3.segment_blocks == blocks);
    require(full.info.bit_depth_dc == result.bit_depth_dc &&
            full.info.bit_depth_ac == result.bit_depth_ac);
    const bool nothing_lost =
        !in.dc_stop && in.bit_plane_stop == 0 && in.stage_stop == 3 && !result.truncated;
    for (std::size_t k = 0; k < original.size(); ++k) {
        const Interval whole = possible_values(full, k / 64, static_cast<unsigned>(k % 64));
        require(original[k] >= whole.low && original[k] <= whole.high);
        if (nothing_lost) {
            require(full.coefficients[k] == original[k] && full.unknown[k] == 0);
        }
    }
    // The prefixes: every bit position when there are few, else about 700 of them and the last.
    const std::uint64_t total_bits = std::uint64_t{bytes.size()} * 8U;
    const std::uint64_t header_bits = std::uint64_t{full.info.setup.header_bytes} * 8U;
    const std::uint64_t step = std::max<std::uint64_t>(1U, (total_bits - header_bits) / 700U);
    std::vector<Interval> before;
    unsigned checked = 0;
    std::uint64_t n = header_bits;
    for (;;) {
        const Decoded d = decode(bytes, n, known, 64);
        require(d.status == ccsds122::Status::Ok);
        check_structure(d);
        require(d.info.end_bit <= n);
        const bool whole_segment = n >= full.info.end_bit;
        require((d.info.end == ccsds122::SegmentEnd::DataEnded) == !whole_segment);
        std::vector<Interval> now;
        for (std::size_t k = 0; k < original.size(); ++k) {
            now.push_back(possible_values(d, k / 64, static_cast<unsigned>(k % 64)));
            const Interval whole = possible_values(full, k / 64, static_cast<unsigned>(k % 64));
            require(truncate_detail::inside(whole, now.back()));
            require(original[k] >= now.back().low && original[k] <= now.back().high);
            if (!before.empty()) {
                require(truncate_detail::inside(now.back(), before[k]));
            }
        }
        if (whole_segment) {
            require(d.coefficients == full.coefficients && d.unknown == full.unknown &&
                    d.info.end == full.info.end && d.info.end_bit == full.info.end_bit);
        }
        before = std::move(now);
        ++checked;
        if (n == total_bits) {
            break;
        }
        n = std::min(n + step, total_bits);
    }
    require(checked >= 1);
    if (header_bits > 0) { // a header that is not whole
        for (const std::uint64_t cut : {std::uint64_t{0}, header_bits - 1U}) {
            const Decoded d = decode(bytes, cut, known, 64);
            require(d.status == ccsds122::Status::TruncatedData);
        }
    }
    return "all prefixes consistent\n";
}

/// The checks of the case of kind Every: pseudo-random segments with every kind of stop, limit,
/// fill and weights.
inline void check_everything_truncate() {
    Seeded seeded(41);
    for (unsigned round = 0; round < 24; ++round) {
        inputfmt::segment::Input in;
        in.spread = static_cast<unsigned>(seeded.next() % 12);
        in.weight_mode = static_cast<unsigned>(seeded.next() % 3);
        in.dc_stop = seeded.next() % 8 == 0;
        in.use_fill = seeded.next() % 4 == 0;
        in.opt_dc = (seeded.next() & 1U) != 0U;
        in.opt_ac = (seeded.next() & 1U) != 0U;
        in.end_image = seeded.next() % 3 != 0;
        in.write_part2 = (seeded.next() & 1U) != 0U;
        in.write_part3 = (seeded.next() & 1U) != 0U;
        in.write_part4 = (seeded.next() & 1U) != 0U;
        in.bit_plane_stop = round % 4 == 0 ? static_cast<unsigned>(seeded.next() % 14) : 0;
        in.stage_stop = round % 4 == 0 ? static_cast<unsigned>(seeded.next() % 4) : 3;
        in.word_bytes = 1 + static_cast<unsigned>(seeded.next() % 8);
        in.limit_units = round % 3 == 0 ? static_cast<unsigned>(seeded.next() % 120) + 1 : 64;
        in.segment_count = static_cast<unsigned>(seeded.next() % 256);
        in.pad_rows = in.end_image ? static_cast<unsigned>(seeded.next() % 8) : 0;
        in.start_image = (seeded.next() & 1U) != 0U;
        in.integer_dwt = seeded.next() % 4 != 0;
        for (unsigned &e : in.custom) {
            e = static_cast<unsigned>(seeded.next() % 4);
        }
        const std::size_t blocks = in.end_image ? 1 + seeded.next() % 6 : 16 + seeded.next() % 3;
        const unsigned density = static_cast<unsigned>(seeded.next() % 4);
        in.raw.assign(blocks, std::array<std::int16_t, 64>{});
        for (auto &block : in.raw) {
            for (std::int16_t &value : block) {
                const bool present = density == 0 || seeded.next() % (1U << density) == 0;
                value = present ? static_cast<std::int16_t>(seeded.next()) : std::int16_t{0};
            }
        }
        static_cast<void>(check_truncate(in));
    }
}

/// @param[in] input the bytes of a case of fuzz_truncate (the format of fuzz_segment).
/// @return the output of the case.
inline std::string truncate_output(std::span<const std::uint8_t> input) {
    const inputfmt::segment::Input in = inputfmt::segment::parse(input);
    if (in.every) {
        check_everything_truncate();
        return "all prefixes consistent\n";
    }
    return check_truncate(in);
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_OUTPUT_TRUNCATE_HPP
