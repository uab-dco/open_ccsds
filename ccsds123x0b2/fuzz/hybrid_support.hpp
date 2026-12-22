// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shared by the harnesses and the case generator of the hybrid coder: the library parameters that
// an input stands for, its entropy coder input sequence, and its encoding with the library. Test
// code, not library code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_HYBRID_SUPPORT_HPP
#define CCSDS123X0B2_FUZZ_HYBRID_SUPPORT_HPP

#include <ccsds123x0b2/core/hybrid_encoder.hpp>
#include <ccsds123x0b2/core/pipeline.hpp>
#include <ccsds123x0b2/core/sequence.hpp>

#include "format_hybrid_sequence.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <vector>

namespace hybrid_test {

using testing123::require;

/// The parameters of one input. The initial accumulator values live in a vector of the caller of
/// encoding(), so that the view in the encoding parameters stays valid.
struct Setup {
    ccsds123::ImageParams image;
    ccsds123::PredictorParams predictor;
    ccsds123::EncodingParams encoding;
    ccsds123::SequenceParams sequence;
};

/// @param[in] v the parameter values of an input.
/// @return the library parameters; encoding.hybrid.initial_accumulators is empty.
[[nodiscard]] inline Setup make_setup(const inputfmt::hybrid_sequence::Values &v) {
    Setup setup;
    setup.image.nx = v.nx;
    setup.image.ny = v.ny;
    setup.image.nz = v.nz;
    setup.image.dynamic_range = static_cast<std::uint8_t>(v.dynamic_range);
    ccsds123::FidelityParams &fidelity = setup.predictor.fidelity;
    if (v.periodic) {
        fidelity.method = !v.relative   ? ccsds123::FidelityMethod::AbsoluteOnly
                          : !v.absolute ? ccsds123::FidelityMethod::RelativeOnly
                                        : ccsds123::FidelityMethod::AbsoluteAndRelative;
        fidelity.periodic_update = true;
        fidelity.update_period_exponent = static_cast<std::uint8_t>(v.period);
    }
    const auto assignment = [](bool dependent) {
        return dependent ? ccsds123::ErrorLimitAssignment::BandDependent
                         : ccsds123::ErrorLimitAssignment::BandIndependent;
    };
    fidelity.absolute.bit_depth = static_cast<std::uint8_t>(v.absolute_bits);
    fidelity.absolute.assignment = assignment(v.absolute_band_dependent);
    fidelity.relative.bit_depth = static_cast<std::uint8_t>(v.relative_bits);
    fidelity.relative.assignment = assignment(v.relative_band_dependent);

    setup.encoding.order =
        v.bsq ? ccsds123::SampleOrder::BandSequential : ccsds123::SampleOrder::BandInterleaved;
    setup.encoding.interleaving_depth = v.depth;
    setup.encoding.output_word_size = static_cast<std::uint8_t>(v.word);
    setup.encoding.coder = ccsds123::EntropyCoderType::Hybrid;
    setup.encoding.hybrid.unary_length_limit = static_cast<std::uint8_t>(v.umax);
    setup.encoding.hybrid.rescaling_counter_size = static_cast<std::uint8_t>(v.gamma_star);
    setup.encoding.hybrid.initial_count_exponent = static_cast<std::uint8_t>(v.gamma0);

    require(ccsds123::validate_image_params(setup.image) == ccsds123::Status::Ok);
    require(ccsds123::validate_encoding_params(setup.image, setup.predictor, setup.encoding) ==
            ccsds123::Status::Ok);
    setup.sequence = ccsds123::make_sequence_params(setup.image, setup.predictor, setup.encoding);
    return setup;
}

/// @param[in] setup the parameters.
/// @param[in] mode how the values are chosen, see format_hybrid_sequence.hpp.
/// @param[in] seed the seed of modes 2 and 3.
/// @return the initial accumulator value of each band.
[[nodiscard]] inline std::vector<std::uint64_t>
make_initial_accumulators(const Setup &setup, std::uint8_t mode, std::uint64_t seed) {
    const std::uint64_t limit = std::uint64_t{1} << (unsigned{setup.image.dynamic_range} +
                                                     setup.encoding.hybrid.initial_count_exponent);
    std::vector<std::uint64_t> values(setup.image.nz, 0U);
    for (std::size_t z = 0; z < values.size(); ++z) {
        if (mode % 4U == 1U) {
            values[z] = limit - 1U;
        } else if (mode % 4U == 2U) {
            values[z] = seed % limit;
        } else if (mode % 4U == 3U) {
            values[z] = ((seed + z * 0x9E3779B97F4A7C15U) >> 7U) % limit;
        }
    }
    return values;
}

/// @param[in] setup the parameters.
/// @param[in] records the records of the input.
/// @return the entropy coder input sequence, one symbol per slot, in order.
[[nodiscard]] inline std::vector<ccsds123::Symbol>
make_symbols(const Setup &setup, const std::vector<inputfmt::hybrid_sequence::Record> &records) {
    std::vector<ccsds123::Symbol> symbols;
    inputfmt::hybrid_sequence::ValueSource source(records);
    ccsds123::SequenceCursor cursor(setup.sequence);
    do {
        const ccsds123::Slot &slot = cursor.slot();
        unsigned width = setup.image.dynamic_range;
        if (slot.kind == ccsds123::SlotKind::AbsoluteErrorLimit) {
            width = setup.predictor.fidelity.absolute.bit_depth;
        } else if (slot.kind == ccsds123::SlotKind::RelativeErrorLimit) {
            width = setup.predictor.fidelity.relative.bit_depth;
        }
        symbols.push_back(ccsds123::Symbol{.slot = slot, .value = source.next(width)});
    } while (cursor.advance());
    return symbols;
}

/// Encodes a whole body with the library, fill bits included. After every mapped index it checks
/// the statistics: the counter against its closed form, which the decoder uses, and the
/// accumulator against the bound on which the decoder relies.
///
/// @param[in] setup the parameters.
/// @param[in] initial the initial accumulator values.
/// @param[in] symbols the entropy coder input sequence.
/// @param[in,out] sink an empty sink; receives the body.
/// @return the length of the body in bits without the fill bits.
inline std::uint64_t encode_body(const Setup &setup, const std::vector<std::uint64_t> &initial,
                                 const std::vector<ccsds123::Symbol> &symbols,
                                 testing123::SimpleBitSink &sink) {
    ccsds123::EncodingParams encoding = setup.encoding;
    encoding.hybrid.initial_accumulators =
        ccsds123::ArrayView<const std::uint64_t>(initial.data(), initial.size());
    std::vector<ccsds123::HybridEncoderState> states(setup.image.nz);
    ccsds123::HybridEncoder encoder;
    require(encoder.init(setup.image, setup.predictor.fidelity, encoding,
                         ccsds123::ArrayView<ccsds123::HybridEncoderState>(
                             states.data(), states.size())) == ccsds123::Status::Ok);
    const auto params = ccsds123::internal::make_hybrid_coder_params(
        setup.image, setup.predictor.fidelity, encoding);
    for (const ccsds123::Symbol &symbol : symbols) {
        encoder.encode(symbol, sink);
        if (symbol.slot.kind == ccsds123::SlotKind::MappedIndex) {
            const ccsds123::HybridEncoderState &state = states[symbol.slot.at.z];
            const std::uint64_t t =
                ccsds123::internal::sample_index(symbol.slot.at, setup.image.nx);
            require(state.counter == ccsds123::internal::counter_at(params, t));
            require(state.accumulator <
                    ccsds123::internal::accumulator_bound(params, state.counter));
        }
    }
    encoder.finish(sink);
    const std::uint64_t length = sink.bit_count();
    ccsds123::append_fill_bits(sink, encoding.output_word_size);
    require(sink.bit_count() % (8U * encoding.output_word_size) == 0U);
    require(sink.bit_count() - length < std::uint64_t{8} * encoding.output_word_size);
    return length;
}

} // namespace hybrid_test

#endif // CCSDS123X0B2_FUZZ_HYBRID_SUPPORT_HPP
