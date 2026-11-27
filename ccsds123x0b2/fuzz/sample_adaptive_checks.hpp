// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The properties that the harnesses of the sample-adaptive coder check on a valid case: the round
// trip through the core, and the comparison with the reference model. Test code, not library
// code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_CHECKS_HPP
#define CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_CHECKS_HPP

#include <ccsds123x0b2/core/pipeline.hpp>
#include <ccsds123x0b2/core/sample_adaptive_coder.hpp>

#include "sample_adaptive_case.hpp"
#include "sample_adaptive_reference.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace testing123 {

/// State memory of exactly the required size, so that the sanitizers see any access past it,
/// filled with values that no band can have.
[[nodiscard]] inline std::vector<ccsds123::SampleAdaptiveBandState>
sa_garbage_state(std::size_t count) {
    ccsds123::SampleAdaptiveBandState garbage;
    garbage.accumulator = 0xA5A5A5A5A5A5A5A5ULL;
    garbage.counter = 0xA5A5A5A5U;
    return std::vector<ccsds123::SampleAdaptiveBandState>(count, garbage);
}

/// @return a view of a state memory.
[[nodiscard]] inline ccsds123::ArrayView<ccsds123::SampleAdaptiveBandState>
sa_view(std::vector<ccsds123::SampleAdaptiveBandState> &state) {
    return {state.data(), state.size()};
}

/// Initializes an encoder or a decoder with memory of exactly the required size, and checks that
/// one element less is refused.
///
/// @param[in,out] coder an encoder or a decoder.
/// @param[in] test the case.
/// @param[in] encoding the encoder parameters.
/// @param[in,out] state receives the memory, which must outlive the use of the coder.
template <typename Coder>
void sa_init(Coder &coder, const SampleAdaptiveCase &test, const ccsds123::EncodingParams &encoding,
             std::vector<ccsds123::SampleAdaptiveBandState> &state) {
    const std::size_t count = ccsds123::sample_adaptive_state_count(test.image, encoding.order);
    const bool sequential = encoding.order == ccsds123::SampleOrder::BandSequential;
    require(count == (sequential ? 1U : test.image.nz));
    state = sa_garbage_state(count - 1U);
    require(coder.init(test.image, test.fidelity, encoding, sa_view(state)) ==
            ccsds123::Status::InsufficientMemory);
    state = sa_garbage_state(count);
    require(coder.init(test.image, test.fidelity, encoding, sa_view(state)) ==
            ccsds123::Status::Ok);
}

/// @return the first `count` bits of a stream as characters '0' and '1'.
[[nodiscard]] inline String sa_bit_string(std::span<const std::uint8_t> bytes, std::uint64_t first,
                                          std::uint64_t count) {
    String out;
    out.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        out.push_back(stream_bit(bytes, static_cast<std::int64_t>(first + i)) != 0U ? '1' : '0');
    }
    return out;
}

/// The result of encoding the whole sequence of a case.
struct SaEncoded {
    std::vector<std::uint8_t> bytes;   ///< the body, the last byte padded with zeros
    std::uint64_t bits = 0;            ///< its length, without fill bits
    std::vector<std::uint64_t> start;  ///< per sample, band-major: where its codeword starts
    std::vector<std::uint64_t> length; ///< per sample, band-major: the length of its codeword
};

/// Encodes a case in the order given, symbol by symbol, and checks the length of what is written
/// for each: DA or DR bits for an error limit, D bits for the first mapped index of a band, and 1
/// to Umax + D bits for any other one.
[[nodiscard]] inline SaEncoded sa_encode(const SampleAdaptiveCase &test,
                                         const ccsds123::EncodingParams &encoding) {
    ccsds123::SampleAdaptiveEncoder encoder;
    std::vector<ccsds123::SampleAdaptiveBandState> state;
    sa_init(encoder, test, encoding, state);
    SaEncoded out;
    out.start.assign(test.samples(), 0U);
    out.length.assign(test.samples(), 0U);
    const unsigned longest =
        unsigned{encoding.sample_adaptive.unary_length_limit} + test.image.dynamic_range;
    SimpleBitSink sink;
    ccsds123::SequenceCursor cursor(test.sequence(encoding));
    do {
        ccsds123::Symbol symbol;
        symbol.slot = cursor.slot();
        symbol.value = test.value_of(symbol.slot);
        const std::uint64_t before = sink.bit_count();
        encoder.encode(symbol, sink);
        const std::uint64_t length = sink.bit_count() - before;
        if (symbol.slot.kind != ccsds123::SlotKind::MappedIndex) {
            require(length == test.limit_width(symbol.slot.kind));
            continue;
        }
        if (ccsds123::is_first_index_of_band(symbol.slot)) {
            require(length == test.image.dynamic_range);
        } else {
            require(length >= 1U && length <= longest);
        }
        out.start[test.offset_of(symbol.slot.at)] = before;
        out.length[test.offset_of(symbol.slot.at)] = length;
    } while (cursor.advance());
    const std::uint64_t body = sink.bit_count();
    encoder.finish(sink);
    require(sink.bit_count() == body); // nothing is pending
    out.bits = body;
    out.bytes = sink.bytes();
    return out;
}

/// Stands in for the predictor in the pipeline: the mapped index is the sample. It keeps the
/// error limit values that it is given.
struct SaEchoPredictor {
    std::vector<std::uint32_t> limits;
    static ccsds123::Status compress(const ccsds123::Position & /*at*/, ccsds123::Sample sample,
                                     ccsds123::SampleValues &values) {
        values.mapped_index = static_cast<std::uint32_t>(sample);
        return ccsds123::Status::Ok;
    }
    static ccsds123::Status decompress(const ccsds123::Position & /*at*/,
                                       std::uint32_t mapped_index, ccsds123::SampleValues &values) {
        values.reconstructed = static_cast<ccsds123::Sample>(mapped_index);
        return ccsds123::Status::Ok;
    }
    ccsds123::Status set_error_limit(ccsds123::SlotKind /*kind*/, std::uint32_t /*z*/,
                                     std::uint32_t value) {
        limits.push_back(value);
        return ccsds123::Status::Ok;
    }
};

/// The image and the error limits of a case, as the pipeline reads them.
struct SaSource {
    const SampleAdaptiveCase *test;
    [[nodiscard]] ccsds123::Sample read(const ccsds123::Position &at) const {
        return static_cast<ccsds123::Sample>(test->mapped_index(at));
    }
};

struct SaLimits {
    const SampleAdaptiveCase *test;
    [[nodiscard]] std::uint32_t read(const ccsds123::Slot &slot) const {
        return test->limit_value(slot);
    }
};

/// Receives the output of the pipeline.
struct SaImageSink {
    const SampleAdaptiveCase *test;
    std::vector<std::uint32_t> *samples;
    void write(const ccsds123::Position &at, ccsds123::Sample sample) const {
        (*samples)[test->offset_of(at)] = static_cast<std::uint32_t>(sample);
    }
};

/// Decodes the body symbol by symbol and checks every value and the number of bits taken.
inline void sa_check_decoding(const SampleAdaptiveCase &test, const SaEncoded &encoded) {
    ccsds123::SampleAdaptiveDecoder decoder;
    std::vector<ccsds123::SampleAdaptiveBandState> state;
    sa_init(decoder, test, test.encoding, state);
    SimpleBitSource source(encoded.bytes);
    ccsds123::SequenceCursor cursor(test.sequence(test.encoding));
    do {
        const ccsds123::Slot slot = cursor.slot();
        const std::int64_t before = source.position();
        std::uint32_t value = 0;
        require(decoder.decode(slot, source, value) == ccsds123::Status::Ok);
        require(!source.overrun());
        require(value == test.value_of(slot));
        if (slot.kind == ccsds123::SlotKind::MappedIndex) {
            const std::size_t at = test.offset_of(slot.at);
            require(static_cast<std::uint64_t>(before) == encoded.start[at]);
            require(static_cast<std::uint64_t>(source.position() - before) == encoded.length[at]);
        }
    } while (cursor.advance());
    // cppcheck-suppress knownConditionTrueFalse ; the interface lets a decoder fail here
    require(decoder.finish(source) == ccsds123::Status::Ok);
    require(static_cast<std::uint64_t>(source.position()) == encoded.bits);
}

/// Compression and decompression through the pipeline give the same body and the same values; a
/// body that is cut short is reported as truncated.
inline void sa_check_pipeline(const SampleAdaptiveCase &test, const SaEncoded &encoded,
                              std::uint64_t cut_choice) {
    ccsds123::SampleAdaptiveEncoder encoder;
    std::vector<ccsds123::SampleAdaptiveBandState> state;
    sa_init(encoder, test, test.encoding, state);
    ccsds123::SequenceCursor cursor(test.sequence(test.encoding));
    SaEchoPredictor compressor;
    SimpleBitSink sink;
    require(ccsds123::compress_body(compressor, cursor, SaSource{&test}, SaLimits{&test}, encoder,
                                    sink) == ccsds123::Status::Ok);
    require(sink.bit_count() == encoded.bits && sink.bytes() == encoded.bytes);
    // 5.4.3.2.4.4: zero fill bits up to the output word boundary
    ccsds123::append_fill_bits(sink, test.word_size);
    const std::uint64_t word = std::uint64_t{8} * test.word_size;
    require(sink.bit_count() % word == 0U && sink.bit_count() - encoded.bits < word);
    const std::vector<std::uint8_t> filled = sink.bytes();
    require(sa_bit_string(filled, encoded.bits, sink.bit_count() - encoded.bits).find('1') ==
            String::npos);

    ccsds123::SampleAdaptiveDecoder decoder;
    sa_init(decoder, test, test.encoding, state);
    std::vector<std::uint32_t> output(test.samples(), 0U);
    SaImageSink image{.test = &test, .samples = &output};
    SaEchoPredictor decompressor;
    SimpleBitSource source(filled);
    require(ccsds123::decompress_body(decompressor, cursor, decoder, source, image) ==
            ccsds123::Status::Ok);
    require(output == test.mapped());
    require(decompressor.limits == compressor.limits);

    const auto needed = static_cast<std::size_t>((encoded.bits + 7U) / 8U);
    const auto kept = static_cast<std::size_t>(cut_choice % needed);
    const std::vector<std::uint8_t> cut(encoded.bytes.begin(),
                                        encoded.bytes.begin() + static_cast<std::ptrdiff_t>(kept));
    sa_init(decoder, test, test.encoding, state);
    SimpleBitSource short_source(cut);
    SaEchoPredictor second;
    require(ccsds123::decompress_body(second, cursor, decoder, short_source, image) ==
            ccsds123::Status::TruncatedData);
}

/// The codeword of a mapped index does not depend on the sample order or on the interleaving
/// depth (5.4.3.2.3, and the overview 5.1).
inline void sa_check_order_independence(const SampleAdaptiveCase &test, const SaEncoded &encoded,
                                        std::uint64_t choice) {
    ccsds123::EncodingParams other = test.encoding;
    const std::uint32_t nz = test.image.nz;
    if (test.fidelity.periodic_update) {
        other.interleaving_depth = nz + 1U - test.encoding.interleaving_depth;
    } else if (test.encoding.order == ccsds123::SampleOrder::BandSequential) {
        other.order = ccsds123::SampleOrder::BandInterleaved;
        other.interleaving_depth = 1U + static_cast<std::uint32_t>(choice % nz);
    } else {
        other.order = ccsds123::SampleOrder::BandSequential;
    }
    const SaEncoded again = sa_encode(test, other);
    require(again.bits == encoded.bits);
    require(again.length == encoded.length);
    for (std::size_t i = 0; i < test.samples(); ++i) {
        for (std::uint64_t bit = 0; bit < encoded.length[i]; ++bit) {
            require(stream_bit(again.bytes, static_cast<std::int64_t>(again.start[i] + bit)) ==
                    stream_bit(encoded.bytes, static_cast<std::int64_t>(encoded.start[i] + bit)));
        }
    }
}

/// The round trip properties of a case.
///
/// @param[in] test the case.
/// @param[in] choice any number; it picks where to cut and the second order.
inline void sa_check_round_trip(const SampleAdaptiveCase &test, std::uint64_t choice) {
    const SaEncoded encoded = sa_encode(test, test.encoding);
    sa_check_decoding(test, encoded);
    sa_check_pipeline(test, encoded, choice);
    sa_check_order_independence(test, encoded, choice);
}

/// The statistics and code parameters of every band, computed with the calculations of the core,
/// equal those of the reference model at every t, and keep the bounds that the core relies on.
inline void sa_check_statistics(const SampleAdaptiveCase &test) {
    namespace core = ccsds123::internal;
    const reference123::sample_adaptive::Params p = test.reference_params();
    const std::uint64_t per_band = p.nx * p.ny;
    const std::uint64_t last_count = (std::uint64_t{1} << p.gamma_star) - 1U;
    for (std::uint32_t z = 0; z < test.image.nz; ++z) {
        reference123::sample_adaptive::Statistics expected(p.d, p.k_second[z], p.gamma0,
                                                           p.gamma_star);
        const unsigned k_prime = core::initial_code_parameter(p.k_second[z], p.d);
        require(k_prime == expected.k_prime());
        require(k_prime + 2U <= p.d);
        ccsds123::SampleAdaptiveBandState state = core::initial_statistics(k_prime, p.gamma0);
        // the note of 5.4.3.2.3.3
        require(core::code_parameter(state, p.d) == k_prime);
        for (std::uint64_t t = 1; t < per_band; ++t) {
            if (t > 1U) {
                const std::uint32_t previous =
                    test.mapped()[static_cast<std::size_t>(z * per_band + t - 1U)];
                expected.next(previous);
                core::update_statistics(state, previous, p.gamma_star);
            }
            require(state.accumulator == expected.sigma());
            require(state.counter == expected.gamma());
            require(core::code_parameter(state, p.d) == expected.k());
            require(state.counter >= 2U && state.counter <= last_count);
            require(state.accumulator <= std::uint64_t{test.largest()} * state.counter);
        }
    }
}

/// The encoder writes the same bits as the reference model.
inline void sa_check_against_reference(const SampleAdaptiveCase &test) {
    sa_check_statistics(test);
    const SaEncoded encoded = sa_encode(test, test.encoding);
    const auto delta = [&test](std::uint64_t z, std::uint64_t y, std::uint64_t x) {
        ccsds123::Position at;
        at.z = static_cast<std::uint32_t>(z);
        at.y = static_cast<std::uint32_t>(y);
        at.x = static_cast<std::uint32_t>(x);
        return std::uint64_t{test.mapped_index(at)};
    };
    const auto limit = [&test](bool absolute, std::uint64_t z, std::uint64_t y) {
        return std::uint64_t{test.limit_value(absolute, z, y)};
    };
    const String expected =
        reference123::sample_adaptive::body(test.reference_params(), delta, limit);
    require(expected.size() == encoded.bits);
    require(expected == sa_bit_string(encoded.bytes, 0U, encoded.bits));
}

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_SAMPLE_ADAPTIVE_CHECKS_HPP
