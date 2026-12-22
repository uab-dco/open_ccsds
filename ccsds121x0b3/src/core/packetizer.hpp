// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_PACKETIZER_HPP
#define CCSDS121X0B3_CORE_PACKETIZER_HPP

// Hardware-ready core (C++17). The Source Packet Data Field of 5.3: a packet holds l coded data
// sets (CDSes, figure 5-5) and the first one has the reference sample (5.3.2.1 b). The primary
// header, the secondary header and the fill bits up to a byte boundary are not here (the first two
// belong to the Space Packet Protocol, the third to the library, which knows bytes).
//
// The interpretation of the standard that this module implements: a packet
// is an independent coded unit. The coder starts afresh at its first sample, so the first sample is
// a reference sample (when the preprocessor has them) and the reference sample interval and the
// segments of the zero-block option are counted from there. A packet ends after its l-th CDS; the
// next packet starts at the next block. The input is the same for every packet: samples to the end
// of the whole input, and the decoder is told how many are left.

#include <ccsds121x0b3/core/array_view.hpp>
#include <ccsds121x0b3/core/block_decoder.hpp>
#include <ccsds121x0b3/core/block_encoder.hpp>
#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/limits.hpp>
#include <ccsds121x0b3/core/params.hpp>
#include <ccsds121x0b3/core/predictor.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds121 {

/// @req 5.3.2.1 Codes one packet: the CDSes of the blocks from the start of the samples until the
/// packet has cds_per_packet CDSes or the input ends. A run of all-zeros blocks is one CDS, which
/// is complete when the run ends; the block that ends it starts the next packet. The last block
/// of the whole input is padded (2.2, padding_sample).
///
/// A run that the end of the packet cuts is written with its count and not as ROS, because it does
/// not reach the end of its segment (BlockEncoder::end_unit).
///
/// @tparam Sink a bit sink (stream_interface.hpp).
/// @param[in] params valid parameters.
/// @param[in] cds_per_packet l, 1 to 4096.
/// @param[in] samples the samples of the rest of the input, at least one.
/// @param[in,out] sink receives the CDSes of the packet; the caller adds the fill bits.
/// @return the number of samples that the packet covers: a whole number of blocks, or all that are
///         left.
template <typename Sink>
[[nodiscard]] std::uint64_t encode_packet(const Params &params, std::uint32_t cds_per_packet,
                                          ArrayView<const std::int64_t> samples,
                                          Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
    internal::assert_precondition(validate_params(params) == Status::Ok);
    internal::assert_in_range(cds_per_packet, 1, 4096);
    internal::assert_precondition(samples.size() != 0U);
    const std::uint64_t size = samples.size();
    const std::uint64_t blocks = (size + params.block_size - 1U) / params.block_size;
    const std::int64_t padding = padding_sample(params.preprocessor, samples[size - 1U]);
    BlockEncoder encoder;
    encoder.init(params);
    std::array<std::int64_t, kMaxBlockSize> block{};
    const ArrayView<const std::int64_t> view(block.data(), params.block_size);
    std::uint64_t done = 0U;
    while (done < blocks && encoder.cds_count() < cds_per_packet) {
        for (std::uint32_t i = 0; i < params.block_size; ++i) {
            const std::uint64_t at = done * params.block_size + i;
            block[i] = at < size ? samples[at] : padding;
        }
        // The CDS in progress is the last of the packet, and the block does not continue it.
        if (encoder.cds_count() + 1U == cds_per_packet && encoder.run_pending() &&
            !encoder.next_block_is_zero(view)) {
            break;
        }
        for (std::uint32_t i = 0; i < params.block_size; ++i) {
            encoder.push_sample(sink, block[i]);
        }
        done += 1U;
    }
    if (done == blocks) {
        encoder.finish(sink);
    } else {
        encoder.end_unit(sink);
    }
    const std::uint64_t covered = done * params.block_size;
    return covered < size ? covered : size;
}

/// @req 5.3.2.1 5.3.2.2 G120 5.4 Decodes one packet: l CDSes, or fewer when the samples that are
/// left end first. The decoder is told the number of samples of the rest of the input, as a priori
/// information (5.3.2.2 f).
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in] params valid parameters.
/// @param[in] cds_per_packet l, 1 to 4096.
/// @param[in] samples_left the samples of the rest of the input, at least one.
/// @param[in,out] source the packet, at its first bit; the fill bits that follow the last CDS are
///                not read.
/// @param[out] out room for at least samples_left samples; receives the samples of the packet.
/// @param[out] produced the number of samples of the packet; also set when a refusal comes
///             after some of them.
/// @return Status::Ok, Status::TruncatedData or Status::InvalidCodedData as BlockDecoder.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): l and then the samples that are left
template <typename Source>
[[nodiscard]] Status decode_packet(const Params &params, std::uint32_t cds_per_packet,
                                   std::uint64_t samples_left, Source &source,
                                   ArrayView<std::int64_t> out, std::uint64_t &produced) noexcept {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    static_assert(is_bit_source<Source>::value, "Source must be a bit source");
    internal::assert_precondition(validate_params(params) == Status::Ok);
    internal::assert_in_range(cds_per_packet, 1, 4096);
    internal::assert_precondition(samples_left != 0U);
    internal::assert_at_most(samples_left, out.size());
    BlockDecoder decoder;
    // Without reference samples nothing in a packet says where its segments are.
    decoder.init(params, samples_left, uses_reference_samples(params.preprocessor));
    produced = 0U;
    while (decoder.samples_left() != 0U &&
           (decoder.cds_count() < cds_per_packet || decoder.in_block())) {
        std::int64_t sample = 0;
        const Status status = decoder.next_sample(source, sample);
        if (status != Status::Ok) {
            return status;
        }
        out[produced] = sample;
        produced += 1U;
    }
    return Status::Ok;
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_PACKETIZER_HPP
