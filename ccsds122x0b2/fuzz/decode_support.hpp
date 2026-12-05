// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the decoder harnesses (fuzz_decode, fuzz_truncate, fuzz_roundtrip) share: a decoding with
// its own memory, the interval of values that a decoded coefficient allows, a text description,
// and the lossless re-encoding of a decoded segment. Test code, not library code: the STL is used
// freely.
#ifndef CCSDS122X0B2_FUZZ_DECODE_SUPPORT_HPP
#define CCSDS122X0B2_FUZZ_DECODE_SUPPORT_HPP

#include <ccsds122x0b2/core/segment_decoder.hpp>
#include <ccsds122x0b2/core/segment_encoder.hpp>

#include "simple_bit_sink.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace testing122 {

/// A decoded segment with the memory that it needs.
struct Decoded {
    ccsds122::Status status = ccsds122::Status::Ok;
    bool too_large = false; ///< the declared number of blocks is above the limit given
    ccsds122::SegmentDecodeInfo info;
    std::vector<std::int32_t> coefficients; ///< 64 per block
    std::vector<std::uint8_t> unknown;      ///< 64 per block
};

/// Decodes a segment, with memory for the blocks that the header declares (up to a limit).
///
/// @param[in] bytes the bytes of the segment.
/// @param[in] data_bits the number of bits of them that exist.
/// @param[in] known the values of the parts that the header omits.
/// @param[in] max_blocks the largest declared number of blocks to decode.
/// @return the result.
inline Decoded decode(std::span<const std::uint8_t> bytes, std::uint64_t data_bits,
                      const ccsds122::KnownParts &known, std::uint32_t max_blocks) {
    Decoded d;
    const ccsds122::ArrayView<const std::uint8_t> in(bytes.data(), bytes.size());
    ccsds122::SegmentSetup setup;
    d.status = ccsds122::setup_segment(in, data_bits, known, setup);
    if (d.status != ccsds122::Status::Ok) {
        return d;
    }
    const std::uint32_t blocks = setup.part3.segment_blocks;
    if (blocks > max_blocks) {
        d.too_large = true;
        return d;
    }
    d.coefficients.assign(ccsds122::segment_buffer_size(blocks), 77);
    d.unknown.assign(ccsds122::segment_buffer_size(blocks), 99);
    std::vector<ccsds122::DecodeBlockState> work(blocks);
    const ccsds122::SegmentBuffer segment({d.coefficients.data(), d.coefficients.size()}, blocks);
    d.status = ccsds122::decode_segment(in, data_bits, known, segment,
                                        {d.unknown.data(), d.unknown.size()},
                                        {work.data(), work.size()}, d.info);
    return d;
}

/// The values that the true coefficient may have, given a decoded value and its unknown bits.
struct Interval {
    std::int64_t low = 0;
    std::int64_t high = 0;
};

/// @param[in] d a decoded segment with status Ok.
/// @param[in] block the block.
/// @param[in] index the coefficient, 0 to 63.
/// @return the interval: [v, v + 2^L - 1] for the DC coefficient and for a coefficient with a
/// positive value, the mirror for a negative one, and a symmetric one around 0 when the sign is
/// not known (value 0 and unknown bits).
inline Interval possible_values(const Decoded &d, std::size_t block, unsigned index) {
    const std::size_t at = block * 64 + index;
    const std::int64_t v = d.coefficients[at];
    const std::int64_t span = (std::int64_t{1} << d.unknown[at]) - 1;
    if (index == 0 || v > 0) {
        return {v, v + span};
    }
    return v < 0 ? Interval{v - span, v} : Interval{-span, span};
}

/// @param[in] d a decoded segment with status Ok.
/// @return the text that describes it: the end, and for up to 8 blocks the DC coefficient, the
/// AC coefficients that are not zero and the unknown bits of the AC coefficients.
inline std::string describe(const Decoded &d) {
    const ccsds122::SegmentDecodeInfo &info = d.info;
    const char *end =
        info.end == ccsds122::SegmentEnd::Complete
            ? "complete"
            : (info.end == ccsds122::SegmentEnd::ByteLimit ? "byte_limit" : "data_ended");
    const std::uint32_t blocks = info.setup.part3.segment_blocks;
    std::string text = "decoded S=" + std::to_string(blocks) +
                       " bitdepth_dc=" + std::to_string(info.bit_depth_dc) +
                       " bitdepth_ac=" + std::to_string(info.bit_depth_ac) + " end=" + end +
                       " end_bit=" + std::to_string(info.end_bit) +
                       " consumed=" + std::to_string(info.consumed_bytes) + "\n";
    for (std::uint32_t m = 0; m < blocks && m < 8; ++m) {
        text += "block " + std::to_string(m) + ": dc=" + std::to_string(d.coefficients[m * 64]) +
                " dc_unknown=" + std::to_string(d.unknown[m * 64]) + " ac_nonzero=";
        std::string nonzero;
        std::map<unsigned, unsigned> unknown_count;
        for (unsigned i = 1; i < 64; ++i) {
            const std::int32_t v = d.coefficients[m * 64 + i];
            if (v != 0) {
                nonzero +=
                    (nonzero.empty() ? "" : ",") + std::to_string(i) + "=" + std::to_string(v);
            }
            if (d.unknown[m * 64 + i] != 0) {
                ++unknown_count[d.unknown[m * 64 + i]];
            }
        }
        std::string counts;
        for (const auto &[bits, count] : unknown_count) {
            counts +=
                (counts.empty() ? "" : ",") + std::to_string(bits) + "x" + std::to_string(count);
        }
        text += (nonzero.empty() ? "none" : nonzero) +
                " ac_unknown=" + (counts.empty() ? "none" : counts) + "\n";
    }
    return text;
}

/// Checks that what is known about each coefficient of a decoded segment holds the structure of
/// the coefficients: multiples of 2^BitShift, bits below it known, 32 bits at most unknown.
///
/// @param[in] d a decoded segment with status Ok.
inline void check_structure(const Decoded &d) {
    const ccsds122::SubbandWeights weights = ccsds122::effective_weights(d.info.setup.part4);
    const auto shifts = ccsds122::block_bit_shifts(weights);
    const std::uint32_t blocks = d.info.setup.part3.segment_blocks;
    require(d.coefficients.size() == std::size_t{blocks} * 64 &&
            d.unknown.size() == d.coefficients.size());
    for (std::size_t m = 0; m < blocks; ++m) {
        for (unsigned i = 0; i < 64; ++i) {
            const std::uint8_t bits = d.unknown[m * 64 + i];
            require(bits <= 32 && (bits == 0 || bits > shifts[i]));
            const std::int64_t v = d.coefficients[m * 64 + i];
            require(v % (std::int64_t{1} << shifts[i]) == 0);
        }
    }
}

/// @param[in] setup the parameters in force for a decoded segment.
/// @return parameters that code the same blocks without any loss: no stops, a limit that cannot
/// be reached, no fill; Parts 2, 3 and 4 are written as in the original header.
inline ccsds122::SegmentParams lossless_params(const ccsds122::SegmentSetup &setup) {
    ccsds122::SegmentParams p;
    p.part1 = setup.header.part1;
    p.write_part2 = setup.header.has_part2;
    p.write_part3 = setup.header.has_part3;
    p.write_part4 = setup.header.has_part4;
    const std::uint32_t word = setup.part4.code_word_bytes;
    p.part2 = ccsds122::HeaderPart2{};
    p.part2.seg_byte_limit = ccsds122::kMaxSegByteLimit / word * word;
    p.part3 = setup.part3;
    p.part4 = setup.part4;
    return p;
}

/// @param[in] p parameters made by lossless_params.
/// @return the values that a decoder must be told for the parts that the header omits.
inline ccsds122::KnownParts known_of(const ccsds122::SegmentParams &p) {
    return ccsds122::KnownParts{.part2 = p.part2, .part3 = p.part3, .part4 = p.part4};
}

/// Codes the coefficients of a decoded segment again, with no loss.
///
/// @param[in] d a decoded segment with status Ok.
/// @param[out] result what the encoder says about the segment.
/// @return the bytes of the new segment, which decode to the same coefficients.
inline std::vector<std::uint8_t> reencode(const Decoded &d, ccsds122::SegmentResult &result) {
    const std::uint32_t blocks = d.info.setup.part3.segment_blocks;
    std::vector<std::int32_t> storage = d.coefficients;
    const ccsds122::SegmentBuffer segment({storage.data(), storage.size()}, blocks);
    std::vector<ccsds122::BlockHistory> history(blocks);
    SimpleBitSink sink;
    const ccsds122::Status status = ccsds122::encode_segment(
        lossless_params(d.info.setup), segment, {history.data(), history.size()}, sink, result);
    require(status == ccsds122::Status::Ok);
    return sink.bytes();
}

} // namespace testing122

#endif // CCSDS122X0B2_FUZZ_DECODE_SUPPORT_HPP
