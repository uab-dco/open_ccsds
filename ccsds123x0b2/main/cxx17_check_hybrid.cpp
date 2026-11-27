// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hybrid coder module compiles as strict C++17: this program includes its core
// headers, instantiates the templates through the pipeline, and is compiled with -std=c++17
// -Wpedantic and warnings as errors (see ../CMakeLists.txt). Running it sends one small
// sequence through the encoder and back through the decoder.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/hybrid_annex_b.hpp>
#include <ccsds123x0b2/core/hybrid_decoder.hpp>
#include <ccsds123x0b2/core/hybrid_encoder.hpp>
#include <ccsds123x0b2/core/hybrid_statistics.hpp>
#include <ccsds123x0b2/core/hybrid_tables.hpp>
#include <ccsds123x0b2/core/pipeline.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

using ccsds123::Position;
using ccsds123::Sample;
using ccsds123::SampleValues;
using ccsds123::SlotKind;
using ccsds123::Status;

constexpr std::uint32_t kWidth = 40U;
constexpr std::size_t kCapacity = 256U; ///< bytes of the compressed body

/// The smallest bit sink and backward source that serve this check.
struct ByteStream {
    std::array<std::uint8_t, kCapacity> bytes = {};
    std::uint64_t size = 0;    ///< bits written
    std::uint64_t at = 0;      ///< bits before the reading position
    bool overflowed = false;   ///< more bits written than fit
    bool read_too_far = false; ///< the position moved past the start

    void write_bits(std::uint32_t value, unsigned count) noexcept {
        for (unsigned i = 0; i < count; ++i) {
            if (size >= 8U * kCapacity) {
                overflowed = true;
                return;
            }
            if (((value >> (count - 1U - i)) & 1U) != 0U) {
                bytes[static_cast<std::size_t>(size / 8U)] |=
                    static_cast<std::uint8_t>(0x80U >> (size % 8U));
            }
            ++size;
        }
    }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return size; }
    [[nodiscard]] std::uint32_t peek_bits_backward(unsigned count) const noexcept {
        std::uint64_t value = 0;
        for (unsigned i = 0; i < count && i < at; ++i) {
            const std::uint64_t bit = at - 1U - i;
            const unsigned byte = bytes[static_cast<std::size_t>(bit / 8U)];
            value |= std::uint64_t{(byte >> (7U - bit % 8U)) & 1U} << i;
        }
        return static_cast<std::uint32_t>(value);
    }
    void skip_bits_backward(unsigned count) noexcept {
        read_too_far = read_too_far || count > at;
        at = count > at ? 0U : at - count;
    }
    [[nodiscard]] bool overrun() const noexcept { return read_too_far; }
};

/// Stands in for the predictor: the mapped index is the sample.
struct EchoPredictor {
    static Status compress(const Position & /*at*/, Sample sample, SampleValues &values) noexcept {
        values.mapped_index = static_cast<std::uint32_t>(sample);
        return Status::Ok;
    }
    static Status decompress(const Position & /*at*/, std::uint32_t mapped_index,
                             SampleValues &values) noexcept {
        values.reconstructed = static_cast<Sample>(mapped_index);
        return Status::Ok;
    }
    static Status set_error_limit(SlotKind /*kind*/, std::uint32_t /*z*/,
                                  std::uint32_t /*value*/) noexcept {
        return Status::Ok;
    }
};

struct Ramp {
    [[nodiscard]] static Sample read(const Position &at) noexcept {
        const std::uint32_t base = at.x % 7U == 0U ? 40U : at.x % 3U;
        return Sample{base} + Sample{at.z};
    }
};

struct Comparison {
    bool equal = true;
    void write(const Position &at, Sample value) noexcept {
        equal = equal && value == Ramp::read(at);
    }
};

struct NoLimits {
    [[nodiscard]] static std::uint32_t read(const ccsds123::Slot & /*slot*/) noexcept { return 0U; }
};

/// @return whether the sequence comes back from its compressed form.
bool run_round_trip() {
    ccsds123::ImageParams image;
    image.nx = kWidth;
    image.ny = 2U;
    image.nz = 2U;
    const std::array<std::uint64_t, 2> initial = {0U, 1000U};
    ccsds123::EncodingParams encoding;
    encoding.coder = ccsds123::EntropyCoderType::Hybrid;
    encoding.hybrid.initial_accumulators =
        ccsds123::ArrayView<const std::uint64_t>(initial.data(), initial.size());
    const ccsds123::PredictorParams predictor_params;

    std::array<ccsds123::HybridEncoderState, 2> states = {};
    std::array<std::uint64_t, 2> accumulators = {};
    ccsds123::HybridEncoder encoder;
    ccsds123::HybridDecoder decoder;
    if (encoder.init(image, predictor_params.fidelity, encoding,
                     ccsds123::ArrayView<ccsds123::HybridEncoderState>(states.data(), 2U)) !=
            Status::Ok ||
        decoder.init(image, predictor_params.fidelity, encoding,
                     ccsds123::ArrayView<std::uint64_t>(accumulators.data(), 2U)) != Status::Ok) {
        return false;
    }
    ccsds123::SequenceCursor cursor(
        ccsds123::make_sequence_params(image, predictor_params, encoding));
    EchoPredictor predictor;
    const Ramp input;
    const NoLimits limits;
    ByteStream stream;
    if (ccsds123::compress_body(predictor, cursor, input, limits, encoder, stream) != Status::Ok) {
        return false;
    }
    ccsds123::append_fill_bits(stream, encoding.output_word_size);
    stream.at = stream.size;
    std::array<std::uint32_t, std::size_t{4} * kWidth> values = {};
    Comparison output;
    return !stream.overflowed &&
           ccsds123::decode_body_backward(
               cursor, decoder, stream,
               ccsds123::ArrayView<std::uint32_t>(values.data(), values.size())) == Status::Ok &&
           ccsds123::reconstruct_body(
               predictor, cursor,
               ccsds123::ArrayView<const std::uint32_t>(values.data(), values.size()),
               output) == Status::Ok &&
           output.equal && stream.at == 0U && accumulators == initial;
}

} // namespace

int main() { return run_round_trip() ? 0 : 1; }
