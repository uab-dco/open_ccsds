// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the hybrid entropy encoder against the simple model of hybrid_reference.hpp, which is
// written from the text of 5.4.3.3 on its own. Input format: format_hybrid_sequence.hpp.
//
// Properties: the library writes the same body as the model, bit by bit and of the same length,
// compressed image tail and fill bits included; and the closed form of the counter equals the
// counter that the model obtains step by step from equations (63) and (65), at every mapped
// index, and for any later index that lies a whole number of periods further.
//
// @req 5.4.3.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/hybrid_encoder.hpp>
#include <devtool/fuzz.hpp>

#include "format_hybrid_sequence.hpp"
#include "hybrid_reference.hpp"
#include "hybrid_support.hpp"

#include <vector>

namespace {

using testing123::require;

[[nodiscard]] reference_hybrid::Parameters
model_parameters(const inputfmt::hybrid_sequence::Values &v) {
    return reference_hybrid::Parameters{.nx = v.nx,
                                        .nz = v.nz,
                                        .d = v.dynamic_range,
                                        .da = v.absolute_bits,
                                        .dr = v.relative_bits,
                                        .umax = v.umax,
                                        .gamma_star = v.gamma_star,
                                        .gamma0 = v.gamma0};
}

/// The counter far from the start, where no harness can run step by step: it repeats with period
/// 2^(gamma* - 1) once t has reached 2^gamma* - 2^gamma0.
void check_far_counter(const hybrid_test::Setup &setup, std::uint64_t seed) {
    const auto params = ccsds123::internal::make_hybrid_coder_params(
        setup.image, setup.predictor.fidelity, setup.encoding);
    const unsigned star = setup.encoding.hybrid.rescaling_counter_size;
    const std::uint64_t half = std::uint64_t{1} << (star - 1U);
    const std::uint64_t start = (std::uint64_t{1} << star) -
                                (std::uint64_t{1} << setup.encoding.hybrid.initial_count_exponent);
    const std::uint64_t offset = seed % half;
    const std::uint64_t periods = (seed >> 11U) % (std::uint64_t{1} << 23U);
    require(ccsds123::internal::counter_at(params, start + offset + periods * half) ==
            half + offset);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::hybrid_sequence::parse({data, size});
    const auto values = inputfmt::hybrid_sequence::values_of(in.header.params);
    const hybrid_test::Setup setup = hybrid_test::make_setup(values);
    const std::vector<std::uint64_t> initial =
        hybrid_test::make_initial_accumulators(setup, in.header.mode, in.header.seed);
    const std::vector<ccsds123::Symbol> symbols = hybrid_test::make_symbols(setup, in.records);

    testing123::SimpleBitSink sink;
    static_cast<void>(hybrid_test::encode_body(setup, initial, symbols, sink));

    reference_hybrid::Encoder model(model_parameters(values), initial);
    const auto params = ccsds123::internal::make_hybrid_coder_params(
        setup.image, setup.predictor.fidelity, setup.encoding);
    for (const ccsds123::Symbol &symbol : symbols) {
        model.encode(symbol);
        if (symbol.slot.kind == ccsds123::SlotKind::MappedIndex) {
            require(model.counter(symbol.slot.at.z) ==
                    ccsds123::internal::counter_at(
                        params, ccsds123::internal::sample_index(symbol.slot.at, values.nx)));
        }
    }
    model.finish();
    model.fill(values.word);

    require(sink.bit_count() == model.bits.size());
    const std::vector<std::uint8_t> bytes = sink.bytes();
    for (std::size_t i = 0; i < model.bits.size(); ++i) {
        require((model.bits[i] == '1') ==
                (testing123::stream_bit(bytes, static_cast<std::int64_t>(i)) != 0U));
    }
    // The note of 5.4.3.3.5.1.4: with D = 2 every index is low-entropy.
    require(values.dynamic_range != 2U || model.high_entropy_count == 0U);
    check_far_counter(setup, in.header.seed);
    return 0;
}
