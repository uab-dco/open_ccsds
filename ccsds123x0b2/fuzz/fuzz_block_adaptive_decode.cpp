// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decoding of arbitrary coded data, decode first. Input format:
// format_block_adaptive.hpp.
//
// Properties:
//   - the decoder only returns a status: every sample fits in n bits, an error is final, Ok never
//     comes with an overrun (block_adaptive_checks.hpp), and the status is Ok, InvalidCodedData
//     or TruncatedData;
//   - the adapter of the core gives the same samples and the corresponding status;
//   - when decoding succeeds, encoding the samples again gives coded data that is not longer
//     than what the decoder consumed (the encoder joins the runs of zero blocks that the input
//     may have split or counted) and that decodes to the same samples, consuming all of it.
//
// @req 5.4.3.4
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/block_adaptive_coder.hpp>
#include <devtool/fuzz.hpp>

#include "block_adaptive_checks.hpp"
#include "format_block_adaptive.hpp"

#include <vector>

namespace {

using namespace testing_block_adaptive;

/// @return the status of the core that corresponds to one of the coder.
ccsds123::Status core_status(ba::Status status) {
    switch (status) {
    case ba::Status::Ok:
        return ccsds123::Status::Ok;
    case ba::Status::InvalidParameter:
        return ccsds123::Status::InvalidEncodingParameter;
    case ba::Status::InvalidCodedData:
        return ccsds123::Status::InvalidCodedData;
    case ba::Status::TruncatedData:
        return ccsds123::Status::TruncatedData;
    }
    return ccsds123::Status::Ok;
}

/// Decodes through the adapter and compares with the coder.
void check_adapter(const format_block_adaptive::DecodeCase &input, const Decoded &expected) {
    const ba::Params &params = input.header.params;
    ccsds123::ImageParams image;
    image.dynamic_range = params.resolution;
    ccsds123::EncodingParams encoding;
    encoding.block_adaptive.block_size = params.block_size;
    encoding.block_adaptive.reference_sample_interval = params.reference_sample_interval;
    encoding.block_adaptive.restricted_code_options = params.restricted_code_options;
    ccsds123::BlockAdaptiveDecoder decoder;
    if (decoder.init(image, encoding, input.sample_count) != ccsds123::Status::Ok) {
        require(params.restricted_code_options && params.resolution > 4);
        return;
    }
    testing123::SimpleBitSource source(input.stream);
    ccsds123::Status status = ccsds123::Status::Ok;
    std::size_t count = 0;
    while (status == ccsds123::Status::Ok && count < input.sample_count) {
        std::uint32_t value = 0;
        status = decoder.decode(ccsds123::Slot{}, source, value);
        if (status == ccsds123::Status::Ok) {
            require(count < expected.samples.size() && value == expected.samples[count]);
            ++count;
        }
    }
    if (status == ccsds123::Status::Ok) {
        status = decoder.finish(source);
    }
    require(count == expected.samples.size());
    require(status == core_status(expected.status));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const format_block_adaptive::DecodeCase input =
        format_block_adaptive::parse_decode(std::span<const std::uint8_t>(data, size));
    const ba::Params &params = input.header.params;
    if (ba::validate_params(params) != ba::Status::Ok) {
        return 0; // invalid parameters are the matter of the round-trip harness
    }
    const Decoded first = decode(params, input.sample_count, input.stream);
    require(first.status != ba::Status::InvalidParameter);
    check_adapter(input, first);
    if (first.status != ba::Status::Ok) {
        return 0;
    }
    require(first.samples.size() == input.sample_count);
    const testing123::SimpleBitSink sink = encode(params, first.samples);
    require(sink.bit_count() <= static_cast<std::uint64_t>(first.consumed));
    const Decoded second = decode(params, first.samples.size(), sink.bytes());
    require(second.status == ba::Status::Ok);
    require(second.samples == first.samples);
    require(static_cast<std::uint64_t>(second.consumed) == sink.bit_count());
    return 0;
}
