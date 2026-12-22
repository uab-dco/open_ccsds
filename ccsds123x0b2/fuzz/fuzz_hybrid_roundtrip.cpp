// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the hybrid entropy coder, encoder to decoder (5.4.3.3), over arbitrary parameters,
// processing orders, periodic error limits, initial accumulator values and sequences of values.
// Input format: format_hybrid_sequence.hpp.
//
// Properties:
//   - after every mapped index the encoder's counter equals the closed form that the decoder
//     uses, and its accumulator is below Gamma 2^(D + 2) (hybrid_support.hpp);
//   - the body with its fill bits is a multiple of 8 B bits;
//   - decoding it from its end gives back every element, consumes every bit and no more, and
//     leaves in the decoder's memory the initial accumulator values of the encoder;
//   - bytes in front of the body, as a header would be, are not read;
//   - without its first bytes, any number of them, the body decodes to Status::TruncatedData;
//   - init() refuses memory for fewer than NZ bands, fewer than NZ initial accumulator values
//     and a value of 2^(D + gamma0).
//
// @req 5.4.3.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/hybrid_decoder.hpp>
#include <ccsds123x0b2/core/hybrid_encoder.hpp>
#include <devtool/fuzz.hpp>

#include "format_hybrid_sequence.hpp"
#include "hybrid_support.hpp"

#include <algorithm>
#include <span>
#include <vector>

namespace {

using ccsds123::ArrayView;
using ccsds123::Status;
using testing123::require;

/// The refusals of the two init functions.
void check_init(const hybrid_test::Setup &setup, std::vector<std::uint64_t> initial) {
    const std::size_t nz = setup.image.nz;
    ccsds123::EncodingParams encoding = setup.encoding;
    std::vector<ccsds123::HybridEncoderState> states(nz);
    std::vector<std::uint64_t> accumulators(nz);
    ccsds123::HybridEncoder encoder;
    ccsds123::HybridDecoder decoder;
    const ArrayView<ccsds123::HybridEncoderState> all_states(states.data(), nz);
    const auto try_encoder = [&](std::size_t count) {
        encoding.hybrid.initial_accumulators =
            ArrayView<const std::uint64_t>(initial.data(), count);
        return encoder.init(setup.image, setup.predictor.fidelity, encoding, all_states);
    };
    require(try_encoder(nz) == Status::Ok);
    require(try_encoder(nz - 1U) == Status::InvalidEncodingParameter);
    require(encoder.init(setup.image, setup.predictor.fidelity, encoding,
                         ArrayView<ccsds123::HybridEncoderState>(states.data(), nz - 1U)) ==
            Status::InsufficientMemory);
    initial[nz - 1U] = std::uint64_t{1} << (unsigned{setup.image.dynamic_range} +
                                            encoding.hybrid.initial_count_exponent);
    require(try_encoder(nz) == Status::InvalidEncodingParameter);
    require(decoder.init(setup.image, setup.predictor.fidelity, setup.encoding,
                         ArrayView<std::uint64_t>(accumulators.data(), nz - 1U)) ==
            Status::InsufficientMemory);
}

/// Decodes a stream from its end.
///
/// @return the status; with Status::Ok, `values` holds one value per slot and `accumulators` the
///         initial accumulator values, and `position` the number of bits that were not read.
Status decode(const hybrid_test::Setup &setup, std::span<const std::uint8_t> stream,
              std::vector<std::uint32_t> &values, std::vector<std::uint64_t> &accumulators,
              std::int64_t &position) {
    ccsds123::SequenceCursor cursor(setup.sequence);
    values.assign(static_cast<std::size_t>(cursor.length()), 0xFFFFFFFFU);
    accumulators.assign(setup.image.nz, ~std::uint64_t{0});
    ccsds123::HybridDecoder decoder;
    require(decoder.init(setup.image, setup.predictor.fidelity, setup.encoding,
                         ArrayView<std::uint64_t>(accumulators.data(), accumulators.size())) ==
            Status::Ok);
    testing123::SimpleBackwardBitSource source(stream);
    const Status status = ccsds123::decode_body_backward(
        cursor, decoder, source, ArrayView<std::uint32_t>(values.data(), values.size()));
    position = source.position();
    require(status != Status::Ok || !source.overrun());
    return status;
}

void check_round_trip(const hybrid_test::Setup &setup, const std::vector<std::uint64_t> &initial,
                      const std::vector<ccsds123::Symbol> &symbols, std::uint64_t seed) {
    testing123::SimpleBitSink sink;
    static_cast<void>(hybrid_test::encode_body(setup, initial, symbols, sink));
    const std::vector<std::uint8_t> body = sink.bytes();
    require(body.size() * 8U == sink.bit_count()); // 8 B is a multiple of 8

    std::vector<std::uint32_t> values;
    std::vector<std::uint64_t> accumulators;
    std::int64_t position = -1;

    // With a few bytes in front, which stand for a header.
    const auto front = static_cast<std::size_t>(seed % 5U);
    std::vector<std::uint8_t> stream(front, 0xA5U);
    stream.insert(stream.end(), body.begin(), body.end());
    require(decode(setup, stream, values, accumulators, position) == Status::Ok);
    require(position == static_cast<std::int64_t>(8U * front));
    require(values.size() == symbols.size());
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        require(values[i] == symbols[i].value);
    }
    require(accumulators == initial);

    // Without its first bytes.
    const std::size_t missing = 1U + static_cast<std::size_t>((seed >> 8U) % body.size());
    const std::span<const std::uint8_t> rest = std::span(body).subspan(missing);
    require(decode(setup, rest, values, accumulators, position) == Status::TruncatedData);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::hybrid_sequence::parse({data, size});
    const hybrid_test::Setup setup =
        hybrid_test::make_setup(inputfmt::hybrid_sequence::values_of(in.header.params));
    const std::vector<std::uint64_t> initial =
        hybrid_test::make_initial_accumulators(setup, in.header.mode, in.header.seed);
    check_init(setup, initial);
    check_round_trip(setup, initial, hybrid_test::make_symbols(setup, in.records),
                     in.header.seed ^ (std::uint64_t{size} * 0x9E3779B97F4A7C15U));
    return 0;
}
