// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the hybrid entropy decoder on arbitrary streams, decode first. Input format:
// format_hybrid_decoder.hpp. The sizes are limited by the format, so no input is large.
//
// Properties:
//   - decoding ends, with Status::Ok, Status::TruncatedData or Status::InvalidCodedData, without
//     any assert or other fault;
//   - an accepted stream is one that the encoder writes: every value fits its slot, the initial
//     accumulator values that the decoder found are in their range, and encoding the values with
//     them gives exactly the bits that the decoder read, apart from the number of fill bits,
//     which are zeros, fewer than 8 B. (The decoder sees the body alone and cannot check the size
//     of the whole compressed image.)
// Together with the round trip of fuzz_hybrid_roundtrip, this says that the decoder accepts
// what the encoder writes and nothing else, up to the fill bits and what precedes the body.
//
// @req 5.4.3.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/hybrid_decoder.hpp>
#include <devtool/fuzz.hpp>

#include "format_hybrid_decoder.hpp"
#include "hybrid_support.hpp"

#include <vector>

namespace {

using ccsds123::ArrayView;
using ccsds123::Status;
using testing123::require;

/// Checks that an accepted stream is the encoder's: see the top of the file.
void check_accepted(const hybrid_test::Setup &setup, const std::vector<std::uint8_t> &stream,
                    const std::vector<std::uint32_t> &values,
                    const std::vector<std::uint64_t> &initial, std::int64_t position) {
    ccsds123::HybridParams params = setup.encoding.hybrid;
    params.initial_accumulators = ArrayView<const std::uint64_t>(initial.data(), initial.size());
    require(ccsds123::validate_hybrid_initial_accumulators(setup.image, params) == Status::Ok);

    std::vector<ccsds123::Symbol> symbols;
    ccsds123::SequenceCursor cursor(setup.sequence);
    do {
        symbols.push_back(ccsds123::Symbol{
            .slot = cursor.slot(), .value = values[static_cast<std::size_t>(cursor.index())]});
    } while (cursor.advance());
    testing123::SimpleBitSink sink;
    // encode_body asserts, in the library, that every value fits its slot.
    const std::uint64_t length = hybrid_test::encode_body(setup, initial, symbols, sink);
    const std::vector<std::uint8_t> bytes = sink.bytes();

    require(position >= 0);
    const auto start = static_cast<std::uint64_t>(position);
    const std::uint64_t end = std::uint64_t{8} * stream.size();
    require(start + length <= end);
    require(end - start - length < std::uint64_t{8} * setup.encoding.output_word_size);
    for (std::uint64_t i = 0; i < end - start; ++i) {
        const std::uint32_t expected =
            i < length ? testing123::stream_bit(bytes, static_cast<std::int64_t>(i)) : 0U;
        require(testing123::stream_bit(stream, static_cast<std::int64_t>(start + i)) == expected);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::hybrid_decoder::parse({data, size});
    const hybrid_test::Setup setup =
        hybrid_test::make_setup(inputfmt::hybrid_sequence::values_of(in.params));

    ccsds123::SequenceCursor cursor(setup.sequence);
    std::vector<std::uint32_t> values(static_cast<std::size_t>(cursor.length()), 0U);
    std::vector<std::uint64_t> accumulators(setup.image.nz, ~std::uint64_t{0});
    ccsds123::HybridDecoder decoder;
    require(decoder.init(setup.image, setup.predictor.fidelity, setup.encoding,
                         ArrayView<std::uint64_t>(accumulators.data(), accumulators.size())) ==
            Status::Ok);
    testing123::SimpleBackwardBitSource source(in.stream);
    const Status status = ccsds123::decode_body_backward(
        cursor, decoder, source, ArrayView<std::uint32_t>(values.data(), values.size()));

    require((status == Status::TruncatedData) == source.overrun());
    if (status == Status::Ok) {
        check_accepted(setup, in.stream, values, accumulators, source.position());
    } else {
        require(status == Status::TruncatedData || status == Status::InvalidCodedData);
    }
    return 0;
}
