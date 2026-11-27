// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the sample-adaptive entropy decoder on arbitrary data. Input format:
// format_sample_adaptive.hpp; the tail is the compressed body.
//
// Properties:
//   - the decoder never takes more than the longest codeword of a place (DA or DR bits, D bits,
//     or Umax + D bits) and always takes at least one bit, so the number of values is bounded by
//     the length of the data;
//   - a decoded value fits its width, and the bits taken are exactly the codeword that the
//     reference model writes for it: nothing else is accepted;
//   - coded data is refused only for a mapped index after the first of its band, with value 0,
//     and only when the encoder writes no codeword that matches those bits (checked against every
//     value when D <= 10);
//   - the encoder, given the decoded values, writes the bits that were decoded;
//   - decompress_body reports truncated data, invalid data or success accordingly.
//
// @req 5.4.3.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "sample_adaptive_checks.hpp"

#include <span>
#include <vector>

namespace {

using testing123::require;
using testing123::SampleAdaptiveCase;
using testing123::String;
namespace reference = reference123::sample_adaptive;

/// The statistics of the model for every band, to know the codewords that a place allows.
class ExpectedStatistics {
  public:
    explicit ExpectedStatistics(const reference::Params &params)
        : params_(params), seen_(static_cast<std::size_t>(params.nz), 0U),
          previous_(static_cast<std::size_t>(params.nz), 0U) {
        for (std::size_t z = 0; z < params.nz; ++z) {
            bands_.emplace_back(params.d, params.k_second[z], params.gamma0, params.gamma_star);
        }
    }

    /// @return k_z(t) at the next mapped index of band z, which is not its first.
    [[nodiscard]] unsigned parameter(std::size_t z) {
        if (seen_[z] > 1U) {
            bands_[z].next(previous_[z]);
        }
        return bands_[z].k();
    }

    /// Records that the next mapped index of band z is `value`.
    void push(std::size_t z, std::uint32_t value) {
        previous_[z] = value;
        ++seen_[z];
    }

  private:
    reference::Params params_;
    std::vector<reference::Statistics> bands_;
    std::vector<std::uint64_t> seen_;
    std::vector<std::uint32_t> previous_;
};

/// Checks that a refused codeword is one that the encoder never writes there.
void check_refusal(const reference::Params &p, unsigned k, std::span<const std::uint8_t> data,
                   std::uint64_t at) {
    const String next = testing123::sa_bit_string(data, at, std::uint64_t{p.u_max} + p.d);
    if (p.d <= 10U) {
        for (std::uint64_t j = 0; j < (std::uint64_t{1} << p.d); ++j) {
            require(!next.starts_with(reference::codeword(j, k, p.u_max, p.d)));
        }
        return;
    }
    // Too many values to try. The only value that the bits could stand for:
    const std::size_t first_one = next.find('1');
    std::uint64_t j = 0;
    if (first_one < p.u_max) {
        for (std::size_t i = 0; i < k; ++i) {
            j = 2U * j + (next[first_one + 1U + i] == '1' ? 1U : 0U);
        }
        j += static_cast<std::uint64_t>(first_one) << k;
        require(j >= (std::uint64_t{1} << p.d));
        return;
    }
    for (std::size_t i = 0; i < p.d; ++i) {
        j = 2U * j + (next[p.u_max + i] == '1' ? 1U : 0U);
    }
    require(!next.starts_with(reference::codeword(j, k, p.u_max, p.d)));
}

/// What a decoding of the whole sequence gave.
struct Decoded {
    std::vector<ccsds123::Symbol> symbols; ///< the values decoded from bits of the data
    std::uint64_t bits = 0;                ///< the bits that these symbols took
    ccsds123::Status status = ccsds123::Status::Ok;
};

Decoded decode_and_check(const SampleAdaptiveCase &test, std::span<const std::uint8_t> data) {
    const reference::Params p = test.reference_params();
    ExpectedStatistics expected(p);
    ccsds123::SampleAdaptiveDecoder decoder;
    std::vector<ccsds123::SampleAdaptiveBandState> state;
    testing123::sa_init(decoder, test, test.encoding, state);
    testing123::SimpleBitSource source(data);
    ccsds123::SequenceCursor cursor(test.sequence(test.encoding));
    Decoded out;
    do {
        const ccsds123::Slot slot = cursor.slot();
        const bool mapped = slot.kind == ccsds123::SlotKind::MappedIndex;
        const bool first = ccsds123::is_first_index_of_band(slot);
        const unsigned width = mapped ? p.d : test.limit_width(slot.kind);
        const unsigned longest = mapped && !first ? p.u_max + p.d : width;
        const std::int64_t before = source.position();
        std::uint32_t value = 0xFFFFFFFFU;
        const ccsds123::Status status = decoder.decode(slot, source, value);
        const std::int64_t taken = source.position() - before;
        require(taken >= 1 && taken <= static_cast<std::int64_t>(longest));
        require(mapped && !first ? true : taken == static_cast<std::int64_t>(width));
        const unsigned k = mapped && !first ? expected.parameter(slot.at.z) : 0U;
        if (status != ccsds123::Status::Ok) {
            require(status == ccsds123::Status::InvalidCodedData);
            require(mapped && !first && value == 0U);
            check_refusal(p, k, data, static_cast<std::uint64_t>(before));
        }
        if (source.overrun()) {
            out.status = ccsds123::Status::TruncatedData;
            return out;
        }
        if (status != ccsds123::Status::Ok) {
            out.status = status;
            return out;
        }
        require(value <= ccsds123::max_unsigned_of_width(width));
        const String bits = testing123::sa_bit_string(data, static_cast<std::uint64_t>(before),
                                                      static_cast<std::uint64_t>(taken));
        require(bits == (mapped && !first ? reference::codeword(value, k, p.u_max, p.d)
                                          : reference::binary(value, width)));
        if (mapped) {
            expected.push(slot.at.z, value);
        }
        ccsds123::Symbol symbol;
        symbol.slot = slot;
        symbol.value = value;
        out.symbols.push_back(symbol);
        out.bits = static_cast<std::uint64_t>(source.position());
    } while (cursor.advance());
    // cppcheck-suppress knownConditionTrueFalse ; the interface lets a decoder fail here
    require(decoder.finish(source) == ccsds123::Status::Ok);
    return out;
}

void check_recompression(const SampleAdaptiveCase &test, std::span<const std::uint8_t> data,
                         const Decoded &decoded) {
    ccsds123::SampleAdaptiveEncoder encoder;
    std::vector<ccsds123::SampleAdaptiveBandState> state;
    testing123::sa_init(encoder, test, test.encoding, state);
    testing123::SimpleBitSink sink;
    for (const ccsds123::Symbol &symbol : decoded.symbols) {
        encoder.encode(symbol, sink);
    }
    require(sink.bit_count() == decoded.bits);
    require(testing123::sa_bit_string(sink.bytes(), 0U, decoded.bits) ==
            testing123::sa_bit_string(data, 0U, decoded.bits));
}

void check_pipeline(const SampleAdaptiveCase &test, std::span<const std::uint8_t> data,
                    const Decoded &decoded) {
    ccsds123::SampleAdaptiveDecoder decoder;
    std::vector<ccsds123::SampleAdaptiveBandState> state;
    testing123::sa_init(decoder, test, test.encoding, state);
    testing123::SimpleBitSource source(data);
    ccsds123::SequenceCursor cursor(test.sequence(test.encoding));
    std::vector<std::uint32_t> output(test.samples(), 0U);
    testing123::SaImageSink image{.test = &test, .samples = &output};
    testing123::SaEchoPredictor predictor;
    require(ccsds123::decompress_body(predictor, cursor, decoder, source, image) == decoded.status);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const auto in = inputfmt::sample_adaptive::parse({data, size});
    const SampleAdaptiveCase test(in, testing123::sa_dimensions_of(in.header), false);
    const std::vector<std::uint8_t> &body = in.data;
    const Decoded decoded = decode_and_check(test, body);
    check_recompression(test, body, decoded);
    check_pipeline(test, body, decoded);
    return 0;
}
