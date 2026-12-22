// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X0B2_CORE_SEGMENT_ENCODER_HPP
#define CCSDS122X0B2_CORE_SEGMENT_ENCODER_HPP

// Hardware-ready core (C++17). The coded segment (4.1, figure 4-2): the header (4.2), the initial
// coding of the DC coefficients (4.3), the AC bit depths (4.4) and the bit planes (4.5), with the
// ways to end it that 4.2.3 gives: the quality limit (DCStop, BitPlaneStop, StageStop), the byte
// limit (SegByteLimit, which counts the header) and the fill bits (UseFill, the word length).
// The coefficients are those of the weighted DWT (integer) or the rounded one (float).

#include <ccsds122x0b2/core/ac_depth_coder.hpp>
#include <ccsds122x0b2/core/bit_depths.hpp>
#include <ccsds122x0b2/core/bit_sink.hpp>
#include <ccsds122x0b2/core/bpe_encoder.hpp>
#include <ccsds122x0b2/core/dc_coder.hpp>
#include <ccsds122x0b2/core/header.hpp>
#include <ccsds122x0b2/core/segment_buffer.hpp>
#include <ccsds122x0b2/core/status.hpp>
#include <ccsds122x0b2/core/weights.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds122 {

/// A sink that passes on at most `limit_bits` bits and drops the rest, which is how SegByteLimit
/// cuts a segment (4.2.3.2.1: the segment is a prefix of what the unlimited coding gives).
///
/// @tparam Sink a bit sink.
template <class Sink> class LimitedSink {
  public:
    /// @param[in,out] inner receives the bits that fit.
    /// @param[in] limit_bits the most bits to pass on.
    LimitedSink(Sink &inner, std::uint64_t limit_bits) noexcept
        : inner_(inner), limit_(limit_bits) {}

    /// @param[in] value an unsigned integer below 2^count.
    /// @param[in] count 0 to 32.
    void write_bits(std::uint32_t value, unsigned count) noexcept {
        const std::uint64_t room = limit_ - written_;
        const unsigned accepted = count < room ? count : static_cast<unsigned>(room);
        if (accepted > 0U) {
            inner_.write_bits(value >> (count - accepted), accepted);
            written_ += accepted;
        }
        dropped_ = dropped_ || accepted < count;
    }

    /// @return the number of bits passed on.
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return written_; }

    /// @return whether no more bits are taken.
    [[nodiscard]] bool full() const noexcept { return written_ >= limit_; }

    /// @return whether any bit was dropped.
    [[nodiscard]] bool dropped() const noexcept { return dropped_; }

  private:
    Sink &inner_;
    std::uint64_t limit_;
    std::uint64_t written_ = 0U;
    bool dropped_ = false;
};

/// The parameters in force for one segment. The values of the parts that the header does not carry
/// are those known by other means (4.2.1.3), and must be valid all the same.
struct SegmentParams {
    HeaderPart1 part1; ///< flags, SegmentCount, PadRows; the bit depths are filled by the encoder
    bool write_part2 = false; ///< whether Part 2 is written
    bool write_part3 = false; ///< whether Part 3 is written
    bool write_part4 = false; ///< whether Part 4 is written
    HeaderPart2 part2;        ///< SegByteLimit, DCStop, BitPlaneStop, StageStop, UseFill
    HeaderPart3 part3; ///< OptDCSelect, OptACSelect; S is the number of blocks of the segment
    HeaderPart4 part4; ///< DWT type, depth, width, code word length, weights
};

/// What an encoded segment turned out to be.
struct SegmentResult {
    std::uint64_t coded_bits = 0U;  ///< bits of the header and the data, before fill bits
    std::uint64_t total_bytes = 0U; ///< bytes of the segment, fill bits included
    bool truncated = false;         ///< whether SegByteLimit cut the coding short
    unsigned bit_depth_dc = 1U;     ///< BitDepthDC of the segment
    unsigned bit_depth_ac = 0U;     ///< BitDepthAC of the segment
};

/// @req 3.9 The weights that a Part 4 stands for: none for the float DWT, else the custom ones or
/// the standard ones of table 3-4.
///
/// @param[in] part4 the image parameters.
/// @return the weights.
[[nodiscard]] constexpr SubbandWeights effective_weights(const HeaderPart4 &part4) noexcept {
    if (!part4.integer_dwt) {
        return unit_weights();
    }
    return part4.custom_weights ? part4.weights : standard_weights();
}

/// @req 4.2.3.2.2 to 4.2.3.2.4 Whether the data after the DC coefficients is coded: not when DCStop
/// is set and not when BitPlaneStop is above BitDepthAC - 1 (then the segment ends after the DC
/// data; the AC bit depths are not sent).
///
/// @param[in] part2 the limits in force.
/// @param[in] bit_depth_ac BitDepthAC of the segment.
/// @return whether the AC bit depths and the bit planes follow.
[[nodiscard]] constexpr bool ac_data_is_coded(const HeaderPart2 &part2,
                                              unsigned bit_depth_ac) noexcept {
    return !part2.dc_stop && part2.bit_plane_stop < bit_depth_ac;
}

/// @req 4.1, 4.2, 4.3, 4.4, 4.5 Codes a segment: the header, the DC coefficients, the AC bit depths
/// and the bit planes up to the quality limit, cut at SegByteLimit bytes, and then filled with zero
/// bits to SegByteLimit bytes when UseFill is set or else to a whole number of words of
/// CodeWordLength (4.2.3.2.5). The output is the prefix of the unlimited coding that SegByteLimit
/// allows. A SegByteLimit in force (the one of `params`, written or not) that is smaller than the
/// header is refused: the limit counts the header (4.2.3.2.1 a).
///
/// @tparam Sink a bit sink.
/// @param[in] params the parameters; the header they describe must be valid (validate_header with
/// all parts), including SegByteLimit a multiple of the code word length.
/// @param[in] segment the blocks.
/// @param[out] history one entry per block, memory for the bit plane coder.
/// @param[in,out] sink receives the bits of the segment.
/// @param[out] result what was done, when Ok.
/// @return Ok; InvalidParameter when the header is not valid or SegByteLimit is smaller than it;
/// InsufficientMemory when history has fewer entries than the segment has blocks.
template <class Sink>
[[nodiscard]] Status encode_segment(const SegmentParams &params, const SegmentBuffer &segment,
                                    ArrayView<BlockHistory> history, Sink &sink,
                                    SegmentResult &result) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink is not a bit sink");
    if (history.size() < segment.block_count()) {
        return Status::InsufficientMemory;
    }
    SegmentHeader header;
    header.part1 = params.part1;
    header.part1.bit_depth_dc = segment_bit_depth_dc(segment);
    header.part1.bit_depth_ac = segment_bit_depth_ac(segment);
    header.has_part2 = params.write_part2;
    header.has_part3 = params.write_part3;
    header.has_part4 = params.write_part4;
    header.part2 = params.part2;
    header.part3 = params.part3;
    header.part3.segment_blocks = segment.block_count();
    header.part4 = params.part4;
    SegmentHeader whole = header; // every part, to check the values in force too
    whole.has_part2 = true;
    whole.has_part3 = true;
    whole.has_part4 = true;
    if (validate_header(header) != Status::Ok || validate_header_fields(whole) != Status::Ok ||
        params.part2.seg_byte_limit < header_size(header)) { // it counts the header (4.2.3.2.1 a)
        return Status::InvalidParameter;
    }
    result = SegmentResult{};
    result.bit_depth_dc = header.part1.bit_depth_dc;
    result.bit_depth_ac = header.part1.bit_depth_ac;
    const std::uint64_t limit_bits = std::uint64_t{params.part2.seg_byte_limit} * 8U;
    LimitedSink<Sink> limited(sink, limit_bits);

    std::array<std::uint8_t, kMaxHeaderBytes> bytes{};
    std::size_t header_bytes = 0U;
    const Status written = write_segment_header(header, {bytes.data(), bytes.size()}, header_bytes);
    internal::assert_precondition(written == Status::Ok); // the header was validated above
    for (std::size_t i = 0U; i < header_bytes; ++i) {
        limited.write_bits(bytes[i], 8U);
    }
    const SubbandWeights weights = effective_weights(params.part4);
    const unsigned bit_shift_ll3 = bit_shift(weights, Subband::LL3);
    // With a limit that only holds the header (Part 2 omitted) the sink is full here and drops
    // everything that follows.
    encode_dc(segment, result.bit_depth_dc, result.bit_depth_ac, bit_shift_ll3,
              params.part3.opt_dc_select, limited);
    if (!limited.full() && ac_data_is_coded(params.part2, result.bit_depth_ac)) {
        encode_ac_depths(segment, result.bit_depth_ac, params.part3.opt_ac_select, limited);
        BitPlaneParams planes;
        planes.bit_depth_ac = result.bit_depth_ac;
        planes.dc_q = dc_quantization(result.bit_depth_dc, result.bit_depth_ac, bit_shift_ll3).q;
        planes.weights = weights;
        planes.stop_plane = params.part2.bit_plane_stop;
        planes.stop_stage = params.part2.stage_stop + 1U;
        const Status coded = encode_bit_planes(segment, planes, history, limited);
        internal::assert_precondition(coded == Status::Ok); // the history was checked above
    }
    result.coded_bits = limited.bit_count();
    result.truncated = limited.dropped();
    // Fill bits: zeros, to the byte limit or to the end of the word (4.2.3.2.5).
    const std::uint64_t word_bits = std::uint64_t{params.part4.code_word_bytes} * 8U;
    std::uint64_t target = result.coded_bits;
    if (!result.truncated) {
        target = params.part2.use_fill
                     ? limit_bits
                     : (result.coded_bits + word_bits - 1U) / word_bits * word_bits;
    }
    while (limited.bit_count() < target) {
        const std::uint64_t left = target - limited.bit_count();
        limited.write_bits(0U, left < 32U ? static_cast<unsigned>(left) : 32U);
    }
    result.total_bytes = (limited.bit_count() + 7U) / 8U;
    return Status::Ok;
}

} // namespace ccsds122

#endif // CCSDS122X0B2_CORE_SEGMENT_ENCODER_HPP
