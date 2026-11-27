// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the sample-adaptive coder compiles as strict C++17: this program includes its
// header, instantiates the encoder and the decoder with minimal streams and through the
// pipeline, and is compiled with -std=c++17 -Wpedantic and warnings as errors (see
// ../CMakeLists.txt). Running it checks one small round trip and the bits of a hand-computed
// body.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/pipeline.hpp>
#include <ccsds123x0b2/core/sample_adaptive_coder.hpp>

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

constexpr std::size_t kStreamBits = 256;

struct ArraySink {
    std::array<bool, kStreamBits> bits = {};
    std::size_t count = 0;
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the sink of entropy_interface.hpp
    void write_bits(std::uint32_t value, unsigned width) noexcept {
        for (unsigned i = width; i > 0U && count < kStreamBits; --i) {
            bits[count] = ((value >> (i - 1U)) & 1U) != 0U;
            ++count;
        }
    }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return count; }
};

struct ArraySource {
    const ArraySink *stream = nullptr;
    std::size_t position = 0;
    [[nodiscard]] std::uint32_t peek_bits(unsigned width) const noexcept {
        std::uint32_t value = 0;
        for (unsigned i = 0; i < width; ++i) {
            const std::size_t at = position + i;
            value = (value << 1U) | (at < stream->count && stream->bits[at] ? 1U : 0U);
        }
        return value;
    }
    void skip_bits(unsigned width) noexcept { position += width; }
    [[nodiscard]] bool overrun() const noexcept { return position > stream->count; }
};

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

/// A 3 x 1 x 1 image with the mapped indices 5, 1 and 200.
struct Row {
    std::array<Sample, 3> samples = {5, 1, 200};
    [[nodiscard]] Sample read(const Position &at) const noexcept { return samples[at.x]; }
    void write(const Position &at, Sample value) noexcept { samples[at.x] = value; }
};

struct NoLimits {
    [[nodiscard]] static std::uint32_t read(const ccsds123::Slot & /*slot*/) noexcept { return 0U; }
};

/// With D = 8, Umax = 8, gamma0 = 1 and K = 0: delta(0) = 5 uncoded. At t = 1, Gamma = 2 and
/// Sigma = floor(143 * 2 / 128) = 2, so 2 Gamma = 4 > 2 + floor(98 / 128) and k = 0: the value 1
/// is "01". At t = 2, Gamma = 3 and Sigma = 3, 6 > 3 + floor(147 / 128) = 4, so k = 0 again, and
/// 200 needs the escape: 8 zeros and 200 in 8 bits.
///
/// @return whether the encoder writes these bits and the decoder reads them back.
bool run() {
    ccsds123::ImageParams image;
    image.nx = 3U;
    image.dynamic_range = 8U;
    const ccsds123::PredictorParams predictor_params;
    ccsds123::EncodingParams encoding;
    encoding.sample_adaptive.unary_length_limit = 8U;
    std::array<ccsds123::SampleAdaptiveBandState, 1> state = {};
    const ccsds123::ArrayView<ccsds123::SampleAdaptiveBandState> memory(state.data(), state.size());
    ccsds123::SampleAdaptiveEncoder encoder;
    ccsds123::SampleAdaptiveDecoder decoder;
    if (ccsds123::sample_adaptive_state_count(image, encoding.order) != 1U ||
        encoder.init(image, predictor_params.fidelity, encoding, memory) != Status::Ok) {
        return false;
    }
    ccsds123::SequenceCursor cursor(
        ccsds123::make_sequence_params(image, predictor_params, encoding));
    EchoPredictor predictor;
    const Row input;
    const NoLimits limits;
    ArraySink sink;
    if (ccsds123::compress_body(predictor, cursor, input, limits, encoder, sink) != Status::Ok) {
        return false;
    }
    // 00000101 | 01 | 00000000 11001000
    const std::array<std::uint8_t, 4> expected = {0x05U, 0x40U, 0x32U, 0x00U};
    ArraySource source;
    source.stream = &sink;
    if (sink.count != 26U) {
        return false;
    }
    for (const std::uint8_t byte : expected) {
        if (source.peek_bits(8U) != byte) {
            return false;
        }
        source.skip_bits(8U);
    }
    source.position = 0U;
    Row output;
    output.samples = {};
    return decoder.init(image, predictor_params.fidelity, encoding, memory) == Status::Ok &&
           ccsds123::decompress_body(predictor, cursor, decoder, source, output) == Status::Ok &&
           output.samples == input.samples && source.position == sink.count;
}

} // namespace

int main() { return run() ? 0 : 1; }
