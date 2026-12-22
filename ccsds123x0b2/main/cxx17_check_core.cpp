// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes every core
// header, instantiates the templates, and is compiled with -std=c++17 -Wpedantic and warnings as
// errors (see ../CMakeLists.txt). Each module of the core has its own main/cxx17_check_*.cpp.
// Running it does a minimal pass through the pipeline.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/config.hpp>
#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/entropy_interface.hpp>
#include <ccsds123x0b2/core/fifo.hpp>
#include <ccsds123x0b2/core/header_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/integer_math.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/neighborhood.hpp>
#include <ccsds123x0b2/core/pipeline.hpp>
#include <ccsds123x0b2/core/predictor.hpp>
#include <ccsds123x0b2/core/predictor_math.hpp>
#include <ccsds123x0b2/core/predictor_memory.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/sample_values.hpp>
#include <ccsds123x0b2/core/sequence.hpp>
#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

using ccsds123::Position;
using ccsds123::Sample;
using ccsds123::SampleValues;
using ccsds123::Slot;
using ccsds123::SlotKind;
using ccsds123::Status;
using ccsds123::Symbol;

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

struct CountingSink {
    std::uint64_t bits = 0;
    void write_bits(std::uint32_t /*value*/, unsigned count) noexcept { bits += count; }
    [[nodiscard]] std::uint64_t bit_count() const noexcept { return bits; }
};

struct ZeroSource {
    [[nodiscard]] static std::uint32_t peek_bits(unsigned /*count*/) noexcept { return 0U; }
    void skip_bits(unsigned /*count*/) noexcept {}
    [[nodiscard]] static bool overrun() noexcept { return false; }
    [[nodiscard]] static std::uint32_t peek_bits_backward(unsigned /*count*/) noexcept {
        return 0U;
    }
    void skip_bits_backward(unsigned /*count*/) noexcept {}
};

struct ByteEncoder {
    template <typename Sink> void encode(const Symbol &symbol, Sink &sink) noexcept {
        sink.write_bits(symbol.value & 0xFFU, 8U);
    }
    template <typename Sink> void finish(Sink &sink) noexcept { sink.write_bits(1U, 1U); }
};

struct ByteDecoder {
    template <typename Source>
    Status decode(const Slot & /*slot*/, Source &source, std::uint32_t &value) noexcept {
        value = source.peek_bits(8U);
        source.skip_bits(8U);
        return Status::Ok;
    }
    template <typename Source> Status finish(Source & /*source*/) noexcept { return Status::Ok; }
};

struct ByteBackwardDecoder {
    template <typename Source> Status begin(Source & /*source*/) noexcept { return Status::Ok; }
    template <typename Source>
    Status decode_previous(const Slot & /*slot*/, Source &source, std::uint32_t &value) noexcept {
        value = source.peek_bits_backward(8U);
        source.skip_bits_backward(8U);
        return Status::Ok;
    }
    template <typename Source> Status finish(Source & /*source*/) noexcept { return Status::Ok; }
};

struct ConstantImage {
    [[nodiscard]] static Sample read(const Position & /*at*/) noexcept { return 7; }
    void write(const Position & /*at*/, Sample /*value*/) noexcept {}
};

struct NoLimits {
    [[nodiscard]] static std::uint32_t read(const Slot & /*slot*/) noexcept { return 0U; }
};

/// @return whether a pass through every pipeline function succeeds.
bool run_pipeline() {
    const std::array<ccsds123::BandParams, 2> bands = {};
    ccsds123::ImageParams image;
    image.nx = 3U;
    image.ny = 2U;
    image.nz = 2U;
    ccsds123::PredictorParams predictor_params;
    predictor_params.bands = ccsds123::ArrayView<const ccsds123::BandParams>(bands.data(), 2U);
    const ccsds123::EncodingParams encoding;
    const ccsds123::HeaderParams header;
    if (ccsds123::validate_image_params(image) != Status::Ok ||
        ccsds123::validate_predictor_params(image, predictor_params) != Status::Ok ||
        ccsds123::validate_encoding_params(image, predictor_params, encoding) != Status::Ok ||
        ccsds123::validate_header_params(image, predictor_params, encoding, header) != Status::Ok ||
        !ccsds123::config_supports<ccsds123::AllFeatures>(predictor_params)) {
        return false;
    }
    ccsds123::SequenceCursor cursor(
        ccsds123::make_sequence_params(image, predictor_params, encoding));
    EchoPredictor predictor;
    const ConstantImage input;
    ConstantImage output;
    const NoLimits limits;
    ByteEncoder encoder;
    ByteDecoder decoder;
    ByteBackwardDecoder backward_decoder;
    CountingSink sink;
    ZeroSource source;
    std::array<std::uint32_t, 12> values = {};
    const ccsds123::ArrayView<std::uint32_t> buffer(values.data(), values.size());
    const ccsds123::ArrayView<const std::uint32_t> decoded(values.data(), values.size());
    if (ccsds123::compress_body(predictor, cursor, input, limits, encoder, sink) != Status::Ok ||
        ccsds123::decompress_body(predictor, cursor, decoder, source, output) != Status::Ok ||
        ccsds123::decode_body_backward(cursor, backward_decoder, source, buffer) != Status::Ok ||
        ccsds123::reconstruct_body(predictor, cursor, decoded, output) != Status::Ok) {
        return false;
    }
    ccsds123::append_fill_bits(sink, 8U);
    const ccsds123::PredictorMemoryLayout layout = ccsds123::make_predictor_memory_layout(
        image, predictor_params.prediction_bands, encoding.order);
    return sink.bit_count() % 64U == 0U &&
           ccsds123::window_size(layout.representatives, layout.nx) > 0U;
}

/// A build with every optional feature of the predictor left out.
struct SmallestFeatures {
    static constexpr unsigned kMaxPredictionBands = 0U;
    static constexpr bool kFullPredictionMode = false;
    static constexpr bool kNearLossless = false;
};

/// Compresses and decompresses a 2 x 3 x 2 image with the predictor of one build configuration.
///
/// @return whether the reconstruction is the image.
template <typename Config> bool run_predictor(const ccsds123::PredictorParams &params) {
    ccsds123::ImageParams image;
    image.nx = 3U;
    image.ny = 2U;
    image.nz = 2U;
    std::array<Sample, 12> representatives = {};
    std::array<Sample, 12> differences = {};
    std::array<ccsds123::WeightVector, 2> weights = {};
    std::array<ccsds123::ErrorLimitPair, 2> limits = {};
    ccsds123::PredictorMemory memory;
    memory.representatives = {representatives.data(), representatives.size()};
    memory.central_differences = {differences.data(), differences.size()};
    memory.weights = {weights.data(), weights.size()};
    memory.error_limits = {limits.data(), limits.size()};
    ccsds123::Predictor<Config> compressor;
    ccsds123::Predictor<Config> decompressor;
    std::array<std::uint32_t, 12> mapped = {};
    if (compressor.init(image, params, ccsds123::SampleOrder::BandInterleaved, memory) !=
        Status::Ok) {
        return false;
    }
    for (std::uint32_t i = 0; i < 12U; ++i) {
        const Position at{i % 2U, i / 6U, (i / 2U) % 3U};
        SampleValues values;
        if (compressor.compress(at, Sample{i} * 3, values) != Status::Ok) {
            return false;
        }
        mapped[i] = values.mapped_index;
    }
    if (decompressor.init(image, params, ccsds123::SampleOrder::BandInterleaved, memory) !=
        Status::Ok) {
        return false;
    }
    for (std::uint32_t i = 0; i < 12U; ++i) {
        const Position at{i % 2U, i / 6U, (i / 2U) % 3U};
        SampleValues values;
        if (decompressor.decompress(at, mapped[i], values) != Status::Ok ||
            values.reconstructed != Sample{i} * 3) {
            return false;
        }
    }
    return true;
}

bool run_predictors() {
    const std::array<ccsds123::BandParams, 2> bands = {};
    ccsds123::PredictorParams params;
    params.bands = ccsds123::ArrayView<const ccsds123::BandParams>(bands.data(), 2U);
    if (!run_predictor<SmallestFeatures>(params)) {
        return false;
    }
    params.prediction_bands = 3U;
    params.mode = ccsds123::PredictionMode::Full;
    params.local_sum_type = ccsds123::LocalSumType::WideNeighbor;
    return run_predictor<ccsds123::AllFeatures>(params);
}

} // namespace

int main() { return run_pipeline() && run_predictors() ? 0 : 1; }
