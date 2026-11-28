// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: compression and decompression without losses. Input format: that of fuzz_encoder
// (format_encoder.hpp). The decoder is derived (the standard has none); what it must give is not
// in doubt without losses: the inputs of the compressor.
//
// Properties, for a decoder that is given F and for one that learns it (with memory for the
// largest F), each fed every output vector with a loss count of 0:
//   - every output vector is accepted and gives the mask of the compressor and the input vector;
//   - exactly its bits are consumed, and V_t is R_t to 15;
//   - the output vectors one after another in one stream, with nothing between them, are taken
//     apart again by the decoder alone;
//   - every proper beginning of an output vector (all of them for a short one, a choice for a
//     long one, within a bound of work per input) is refused as truncated, and the decoder state,
//     saved before and restored after, then decodes the whole one.
//
// @req 3.2 3.3 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/core/decoder.hpp>
#include <devtool/fuzz.hpp>

#include "decoder_run.hpp"
#include "output_decoder.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace format = inputfmt::encoder;
using ccsds124::Status;
using testing124::Decoded;
using testing124::DecoderRun;
using testing124::lost_count;
using testing124::require;
using testing124::Sent;

/// Work that the truncated beginnings of one input may cost, in bits.
constexpr std::size_t kTruncationBudget = std::size_t{1} << 19U;

/// What a lossless decompression must give for one output vector.
void check_decoded(const Decoded &d, const Sent &sent, const format::Cycle &cycle) {
    require(d.status == Status::Ok);
    require(d.result.mask_synchronized && d.result.vector_delivered);
    require(d.vector == inputfmt::vector_spec::to_text(cycle.input));
    require(d.mask == inputfmt::vector_spec::to_text(sent.mask));
    require(d.result.bits_consumed == sent.bits.size());
    require(d.result.effective_robustness >= cycle.params.robustness);
}

/// @param[in] length the bits of an output vector, at least 1.
/// @return the beginnings of it that are tried, each shorter than `length`.
std::vector<std::size_t> beginnings(std::size_t length) {
    constexpr std::size_t kEnds = 24;
    constexpr std::size_t kMiddle = 8;
    std::vector<std::size_t> tried;
    if (length <= 2 * kEnds) {
        for (std::size_t n = 0; n < length; ++n) {
            tried.push_back(n);
        }
        return tried;
    }
    for (std::size_t n = 0; n < kEnds; ++n) {
        tried.push_back(n);
        tried.push_back(length - 1 - n);
    }
    for (std::size_t i = 1; i < kMiddle; ++i) {
        tried.push_back(length * i / kMiddle);
    }
    return tried;
}

/// Feeds beginnings of an output vector to a synchronized decoder, and restores its state.
///
/// @param[in,out] decoder the decoder, before this output vector; left as it was.
/// @param[in] bits the whole output vector.
/// @param[in] length F.
/// @param[in,out] budget the work left.
void check_truncated(DecoderRun &decoder, std::string_view bits, std::uint32_t length,
                     std::size_t &budget) {
    const DecoderRun::State before = decoder.save();
    const testing124::Words kept = decoder.kept();
    for (const std::size_t n : beginnings(bits.size())) {
        const std::size_t cost = n + length;
        if (cost > budget) {
            return;
        }
        budget -= cost;
        const Decoded d = decoder.decode(bits.substr(0, n), lost_count(0));
        require(d.status == Status::TruncatedData);
        require(decoder.kept() == kept); // a refusal changes neither mask nor vector
        decoder.restore(before);
    }
}

void check_stream(const format::Input &in) {
    const std::vector<Sent> sent = testing124::compress_run(in);
    DecoderRun given(in.length, in.length);
    DecoderRun learning(0, format::kMaxLength);
    std::size_t budget = kTruncationBudget;
    std::string all;
    for (const Sent &o : sent) {
        const format::Cycle &cycle = in.cycles[o.cycle];
        check_truncated(given, o.bits, in.length, budget);
        check_decoded(given.decode(o.bits, lost_count(0)), o, cycle);
        check_decoded(learning.decode(o.bits, lost_count(0)), o, cycle);
        require(learning.decoder().vector_length() == in.length);
        all += o.bits;
    }
    // The same output vectors in one stream: the decoder finds where each one ends.
    const std::vector<std::uint8_t> bytes = testing124::pack_bits(all);
    testing124::SimpleBitSource source(bytes, all.size());
    DecoderRun joined(in.length, in.length);
    for (const Sent &o : sent) {
        check_decoded(joined.decode(source, lost_count(0)), o, in.cycles[o.cycle]);
    }
    require(source.bit_count() == all.size());
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    static_cast<void>(testing124::roundtrip_output(input));
    if (in.length_allowed()) {
        check_stream(in);
    }
    return 0;
}
