// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The properties of the predictor, shared by its harnesses. Each check takes a PredictorCase and
// aborts when its property does not hold. Test code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_PREDICTOR_CHECKS_HPP
#define CCSDS123X0B2_FUZZ_PREDICTOR_CHECKS_HPP

#include "predictor_case.hpp"
#include "predictor_reference.hpp"
#include "raw_coder.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <ccsds123x0b2/core/config.hpp>
#include <ccsds123x0b2/core/pipeline.hpp>
#include <ccsds123x0b2/core/predictor.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace testing123 {

using ccsds123::Position;
using ccsds123::Sample;
using ccsds123::SampleValues;
using ccsds123::Slot;
using ccsds123::SlotKind;
using ccsds123::Status;

/// Build configurations that leave features out.
struct LosslessOnly {
    static constexpr unsigned kMaxPredictionBands = 15U;
    static constexpr bool kFullPredictionMode = true;
    static constexpr bool kNearLossless = false;
};
struct ReducedOnly {
    static constexpr unsigned kMaxPredictionBands = 15U;
    static constexpr bool kFullPredictionMode = false;
    static constexpr bool kNearLossless = true;
};
struct FewBands {
    static constexpr unsigned kMaxPredictionBands = 3U;
    static constexpr bool kFullPredictionMode = true;
    static constexpr bool kNearLossless = true;
};
struct Smallest {
    static constexpr unsigned kMaxPredictionBands = 0U;
    static constexpr bool kFullPredictionMode = false;
    static constexpr bool kNearLossless = false;
};

/// Predictor memories of exactly the needed sizes, so that the address sanitizer sees any access
/// outside them, filled with a pattern, so that a read before a write changes the results.
struct CoreMemory {
    std::vector<Sample> representatives;
    std::vector<Sample> differences;
    std::vector<ccsds123::WeightVector> weights;
    std::vector<ccsds123::ErrorLimitPair> limits;

    explicit CoreMemory(const PredictorCase &test) {
        const ccsds123::PredictorMemoryLayout layout = ccsds123::make_predictor_memory_layout(
            test.image, test.params.prediction_bands, test.encoding.order);
        representatives.assign(ccsds123::window_size(layout.representatives, layout.nx),
                               0x2AAAAAAAAAAAAALL);
        differences.assign(ccsds123::window_size(layout.central_differences, layout.nx),
                           -0x1555555555555LL);
        ccsds123::WeightVector garbage;
        garbage.directional.fill(0x155555);
        garbage.central.fill(-0x0AAAAA);
        weights.assign(layout.weight_count, garbage);
        limits.assign(layout.error_limit_count,
                      ccsds123::ErrorLimitPair{.absolute = 0xAAAA, .relative = 0x5555});
    }

    [[nodiscard]] ccsds123::PredictorMemory view() {
        ccsds123::PredictorMemory memory;
        memory.representatives = {representatives.data(), representatives.size()};
        memory.central_differences = {differences.data(), differences.size()};
        memory.weights = {weights.data(), weights.size()};
        memory.error_limits = {limits.data(), limits.size()};
        return memory;
    }
};

/// @return the update period of a slot.
[[nodiscard]] inline std::uint32_t period_of(const PredictorCase &test, const Slot &slot) {
    return slot.at.y >> test.params.fidelity.update_period_exponent;
}

/// Loads a periodic error limit into a predictor, first trying a value that does not fit.
template <typename Config>
void load_limit(ccsds123::Predictor<Config> &predictor, const PredictorCase &test, const Slot &slot,
                std::uint32_t value) {
    const ccsds123::ErrorLimitParams &settings = slot.kind == SlotKind::AbsoluteErrorLimit
                                                     ? test.params.fidelity.absolute
                                                     : test.params.fidelity.relative;
    const std::uint32_t too_large = ccsds123::max_unsigned_of_width(settings.bit_depth) + 1U +
                                    static_cast<std::uint32_t>(test.random(slot.at.y) % 1000U);
    require(predictor.set_error_limit(slot.kind, slot.at.z, too_large) ==
            Status::InvalidErrorLimit);
    require(predictor.set_error_limit(slot.kind, slot.at.z, value) == Status::Ok);
}

/// What the core computed for an image.
struct CoreRun {
    std::vector<SampleValues> values; ///< indexed by PredictorCase::index_of()
    CoreMemory memory;                ///< the memories after the last sample

    explicit CoreRun(const PredictorCase &test) : values(test.sample_count()), memory(test) {}
};

/// Compresses the samples of a case with the core, in the order of the case. At one sample and at
/// a few others it first offers samples outside the dynamic range, which must be refused without
/// any effect.
template <typename Config>
[[nodiscard]] CoreRun compress_with_core(const PredictorCase &test,
                                         const std::vector<Sample> &input) {
    CoreRun run(test);
    ccsds123::Predictor<Config> predictor;
    require(predictor.init(test.image, test.params, test.encoding.order, run.memory.view()) ==
            Status::Ok);
    const ccsds123::SampleRange range = ccsds123::sample_range(test.image);
    require(test.sample_count() > 0U); // every dimension is at least 1
    const std::uint64_t probe = test.random(1) % test.sample_count();
    ccsds123::SequenceCursor cursor(test.sequence());
    do {
        const Slot slot = cursor.slot();
        if (slot.kind != SlotKind::MappedIndex) {
            load_limit(predictor, test, slot,
                       test.periodic_limit(slot.kind, period_of(test, slot), slot.at.z));
            continue;
        }
        const std::size_t index = test.index_of(slot.at);
        if (slot.at.y == 0U && slot.at.x == 0U) {
            // the first sample of a band has no neighbor
            const ccsds123::Neighborhood around =
                ccsds123::read_neighborhood(run.memory.view(), predictor.layout(), slot.at);
            require(around.west == 0 && around.north == 0 && around.north_west == 0 &&
                    around.north_east == 0 && around.previous_band_west == 0);
        }
        if (index == probe || index == 0U) {
            SampleValues ignored;
            for (const Sample outside :
                 {range.upper + 1, range.lower - 1, std::numeric_limits<Sample>::max(),
                  std::numeric_limits<Sample>::min()}) {
                require(predictor.compress(slot.at, outside, ignored) == Status::InvalidSample);
            }
        }
        require(predictor.compress(slot.at, input[index], run.values[index]) == Status::Ok);
    } while (cursor.advance());
    return run;
}

/// @return the mapped indices of a run, indexed like its values.
[[nodiscard]] inline std::vector<std::uint32_t> mapped_of(const CoreRun &run) {
    std::vector<std::uint32_t> mapped(run.values.size());
    std::transform(run.values.begin(), run.values.end(), mapped.begin(),
                   [](const SampleValues &v) { return v.mapped_index; });
    return mapped;
}

/// Requires that two runs of the core gave the same values for every sample.
inline void require_same_values(const SampleValues &a, const SampleValues &b) {
    require(a.mapped_index == b.mapped_index);
    require(a.quantizer_index == b.quantizer_index);
    require(a.reconstructed == b.reconstructed);
    require(a.representative == b.representative);
    require(a.prediction.local_sum == b.prediction.local_sum);
    require(a.prediction.predicted_central_difference == b.prediction.predicted_central_difference);
    require(a.prediction.high_resolution == b.prediction.high_resolution);
    require(a.prediction.double_resolution == b.prediction.double_resolution);
    require(a.prediction.predicted == b.prediction.predicted);
    require(a.prediction.max_error == b.prediction.max_error);
}

/// Requires that the core and the reference model agree on a sample.
inline void require_matches_reference(const SampleValues &core, const reference123::Values &model) {
    using reference123::wide;
    require(wide{core.prediction.local_sum} == model.sigma);
    require(wide{core.prediction.predicted_central_difference} == model.d_hat);
    require(wide{core.prediction.high_resolution} == model.s_breve);
    require(wide{core.prediction.double_resolution} == model.s_tilde);
    require(wide{core.prediction.predicted} == model.s_hat);
    require(wide{core.prediction.max_error} == model.m);
    require(wide{core.quantizer_index} == model.q);
    require(wide{core.reconstructed} == model.s_prime);
    require(wide{core.representative} == model.s_double_prime);
    require(wide{core.mapped_index} == model.delta);
}

/// Requires that the weights the core left in its memory are those of the reference model: the
/// last band in BSQ order, every band in BI order.
inline void require_same_weights(const PredictorCase &test, const CoreMemory &memory,
                                 const reference123::Model &model) {
    const bool sequential = test.encoding.order == ccsds123::SampleOrder::BandSequential;
    for (std::uint32_t z = sequential ? test.image.nz - 1U : 0U; z < test.image.nz; ++z) {
        const ccsds123::WeightVector &weights = memory.weights[sequential ? 0U : z];
        const unsigned previous = ccsds123::previous_bands(test.params.prediction_bands, z);
        std::vector<reference123::wide> flat;
        if (test.params.mode == ccsds123::PredictionMode::Full) {
            flat = {weights.directional[0], weights.directional[1], weights.directional[2]};
        } else {
            require(weights.directional[0] == 0 && weights.directional[1] == 0 &&
                    weights.directional[2] == 0);
        }
        for (unsigned i = 0; i < ccsds123::kMaxPredictionBands; ++i) {
            if (i < previous) {
                flat.push_back(weights.central[i]);
            } else {
                require(weights.central[i] == 0);
            }
        }
        require(flat == model.weights(z));
    }
}

/// Differential property: the core, compressing in the order of the case, computes for every
/// sample what the reference model computes in BSQ order. Returns the core run.
[[nodiscard]] inline CoreRun check_against_reference(const PredictorCase &test,
                                                     const std::vector<Sample> &input) {
    CoreRun run = compress_with_core<ccsds123::AllFeatures>(test, input);
    reference123::Model model(test);
    for (std::uint32_t z = 0; z < test.image.nz; ++z) {
        for (std::uint32_t y = 0; y < test.image.ny; ++y) {
            for (std::uint32_t x = 0; x < test.image.nx; ++x) {
                const std::size_t index = test.index_of({.z = z, .y = y, .x = x});
                require_matches_reference(run.values[index],
                                          model.compress({.z = z, .y = y, .x = x}, input[index]));
            }
        }
    }
    require_same_weights(test, run.memory, model);
    return run;
}

/// A build configuration either refuses the parameters or gives the results of the full build.
template <typename Config>
void check_configuration(const PredictorCase &test, const std::vector<Sample> &input,
                         const CoreRun &full) {
    if (!ccsds123::config_supports<Config>(test.params)) {
        CoreMemory memory(test);
        ccsds123::Predictor<Config> predictor;
        require(predictor.init(test.image, test.params, test.encoding.order, memory.view()) ==
                Status::UnsupportedByConfiguration);
        return;
    }
    const CoreRun run = compress_with_core<Config>(test, input);
    for (std::size_t i = 0; i < run.values.size(); ++i) {
        require_same_values(run.values[i], full.values[i]);
    }
}

/// init() refuses each memory that is one element too small.
inline void check_memory_sizes(const PredictorCase &test) {
    CoreMemory memory(test);
    for (unsigned which = 0; which < 4U; ++which) {
        ccsds123::PredictorMemory view = memory.view();
        if (which == 0U) {
            view.representatives = {memory.representatives.data(),
                                    memory.representatives.size() - 1U};
        } else if (which == 1U) {
            view.central_differences = {memory.differences.data(), memory.differences.size() - 1U};
        } else if (which == 2U) {
            view.weights = {memory.weights.data(), memory.weights.size() - 1U};
        } else {
            view.error_limits = {memory.limits.data(), memory.limits.size() - 1U};
        }
        ccsds123::Predictor<> predictor;
        require(predictor.init(test.image, test.params, test.encoding.order, view) ==
                Status::InsufficientMemory);
    }
}

// ---------------------------------------------------------------------------------------------
// Round trip through the pipeline.

struct CubeSource {
    const PredictorCase *test;
    const std::vector<Sample> *cube;
    [[nodiscard]] Sample read(const Position &at) const { return (*cube)[test->index_of(at)]; }
};

struct CubeSink {
    const PredictorCase *test;
    std::vector<Sample> cube;
    std::vector<std::uint8_t> writes;

    explicit CubeSink(const PredictorCase &c)
        : test(&c), cube(c.sample_count(), 0), writes(c.sample_count(), 0) {}

    void write(const Position &at, Sample value) {
        const std::size_t index = test->index_of(at);
        require(writes[index] == 0U); // every sample is written once
        writes[index] = 1U;
        cube[index] = value;
    }

    void require_complete() const {
        require(std::all_of(writes.begin(), writes.end(), [](std::uint8_t n) { return n == 1U; }));
    }
};

struct ScheduleSource {
    const PredictorCase *test;
    [[nodiscard]] std::uint32_t read(const Slot &slot) const {
        return test->periodic_limit(slot.kind, period_of(*test, slot), slot.at.z);
    }
};

[[nodiscard]] inline RawWidths raw_widths(const PredictorCase &test) {
    RawWidths widths;
    widths.mapped_index = test.image.dynamic_range;
    widths.absolute_limit = test.params.fidelity.absolute.bit_depth;
    widths.relative_limit = test.params.fidelity.relative.bit_depth;
    return widths;
}

/// The largest reconstruction error that the fidelity settings allow for sample `at`, computed
/// from the settings alone. For a relative limit this is a bound over every predicted value.
[[nodiscard]] inline std::int64_t allowed_error(const PredictorCase &test, const Position &at) {
    const ccsds123::FidelityParams &fidelity = test.params.fidelity;
    if (fidelity.method == ccsds123::FidelityMethod::Lossless || (at.y == 0U && at.x == 0U)) {
        return 0;
    }
    const auto limit = [&test, &fidelity, &at](SlotKind kind) -> std::int64_t {
        const bool absolute = kind == SlotKind::AbsoluteErrorLimit;
        const ccsds123::ErrorLimitParams &settings =
            absolute ? fidelity.absolute : fidelity.relative;
        const bool dependent = settings.assignment == ccsds123::ErrorLimitAssignment::BandDependent;
        if (fidelity.periodic_update) {
            return test.periodic_limit(kind, at.y >> fidelity.update_period_exponent,
                                       dependent ? at.z : 0U);
        }
        if (!dependent) {
            return settings.constant;
        }
        return absolute ? test.bands[at.z].absolute_error_limit
                        : test.bands[at.z].relative_error_limit;
    };
    std::int64_t allowed = std::numeric_limits<std::int64_t>::max();
    if (ccsds123::uses_absolute_limits(fidelity.method)) {
        allowed = limit(SlotKind::AbsoluteErrorLimit);
    }
    if (ccsds123::uses_relative_limits(fidelity.method)) {
        const ccsds123::SampleRange range = ccsds123::sample_range(test.image);
        const std::int64_t farthest = std::max(range.upper, -range.lower);
        // r < 2^16 and farthest < 2^32
        allowed = std::min(allowed, (limit(SlotKind::RelativeErrorLimit) * farthest) >>
                                        test.image.dynamic_range);
    }
    return allowed;
}

/// Round trip through the whole pipeline with the raw coder: the reconstruction respects the
/// fidelity settings, both decompression forms give the same image, a truncated body is
/// reported, and a buffer too small for the hybrid form is refused.
///
/// @return the compressed body, with its fill bits.
inline std::vector<std::uint8_t> check_round_trip(const PredictorCase &test,
                                                  const std::vector<Sample> &input) {
    const RawWidths widths = raw_widths(test);
    CoreMemory memory(test);
    ccsds123::Predictor<> predictor;
    ccsds123::SequenceCursor cursor(test.sequence());

    require(predictor.init(test.image, test.params, test.encoding.order, memory.view()) ==
            Status::Ok);
    SimpleBitSink sink;
    RawEncoder encoder(widths);
    require(ccsds123::compress_body(predictor, cursor, CubeSource{&test, &input},
                                    ScheduleSource{&test}, encoder, sink) == Status::Ok);
    const std::uint64_t body_bits = sink.bit_count();
    const unsigned word = 1U + static_cast<unsigned>(test.random(2) % 8U);
    ccsds123::append_fill_bits(sink, word);
    require(sink.bit_count() % (8U * word) == 0U && sink.bit_count() - body_bits < 8U * word);
    const std::uint64_t filled = sink.bit_count();
    ccsds123::append_fill_bits(sink, word); // already a whole number of words
    require(sink.bit_count() == filled);
    const std::vector<std::uint8_t> bytes = sink.bytes();

    require(predictor.init(test.image, test.params, test.encoding.order, memory.view()) ==
            Status::Ok);
    CubeSink forward(test);
    RawDecoder decoder(widths);
    SimpleBitSource source(bytes);
    require(ccsds123::decompress_body(predictor, cursor, decoder, source, forward) == Status::Ok);
    forward.require_complete();
    require(static_cast<std::uint64_t>(source.position()) == body_bits);
    for (std::uint32_t z = 0; z < test.image.nz; ++z) {
        for (std::uint32_t y = 0; y < test.image.ny; ++y) {
            for (std::uint32_t x = 0; x < test.image.nx; ++x) {
                const std::size_t i = test.index_of({.z = z, .y = y, .x = x});
                const std::int64_t error =
                    std::max(forward.cube[i] - input[i], input[i] - forward.cube[i]);
                require(error <= allowed_error(test, {.z = z, .y = y, .x = x}));
            }
        }
    }

    std::vector<std::uint32_t> buffer(static_cast<std::size_t>(cursor.length()));
    RawBackwardDecoder backward_decoder(widths);
    SimpleBackwardBitSource backward(bytes);
    require(ccsds123::decode_body_backward(cursor, backward_decoder, backward,
                                           {buffer.data(), buffer.size() - 1U}) ==
            Status::InsufficientMemory);
    require(ccsds123::decode_body_backward(cursor, backward_decoder, backward,
                                           {buffer.data(), buffer.size()}) == Status::Ok);
    require(backward.position() == 0);
    require(predictor.init(test.image, test.params, test.encoding.order, memory.view()) ==
            Status::Ok);
    CubeSink second(test);
    require(ccsds123::reconstruct_body(predictor, cursor, {buffer.data(), buffer.size()}, second) ==
            Status::Ok);
    second.require_complete();
    require(second.cube == forward.cube);

    // A body cut before its last element is reported as truncated.
    const std::size_t kept = static_cast<std::size_t>(test.random(3) % (body_bits / 8U + 1U));
    if (8U * kept < body_bits) {
        require(predictor.init(test.image, test.params, test.encoding.order, memory.view()) ==
                Status::Ok);
        CubeSink partial(test);
        SimpleBitSource cut(std::span<const std::uint8_t>(bytes.data(), kept));
        require(ccsds123::decompress_body(predictor, cursor, decoder, cut, partial) ==
                Status::TruncatedData);
    }
    return bytes;
}

// ---------------------------------------------------------------------------------------------
// The error paths of the pipeline.

/// What goes wrong in the decompression of a body.
enum class Fault {
    None,            ///< nothing
    DecoderError,    ///< the decoder reports invalid coded data at one sample
    ImpossibleIndex, ///< there it returns a mapped index that no sample has (D < 32 only)
    GreedyFinish     ///< finish() of the forward form reads past the end of the stream
};

/// A raw decoder, forward and backward, that can fail.
class FaultyDecoder {
  public:
    FaultyDecoder(const RawWidths &widths, std::size_t at, Fault fault, const PredictorCase &test)
        : forward_(widths), backward_(widths), at_(at), fault_(fault), test_(&test) {}

    template <typename Source>
    Status decode(const Slot &slot, Source &source, std::uint32_t &value) {
        const Status status = forward_.decode(slot, source, value);
        return spoil(slot, status, value);
    }
    template <typename Source> Status begin(Source &source) { return backward_.begin(source); }
    template <typename Source>
    Status decode_previous(const Slot &slot, Source &source, std::uint32_t &value) {
        const Status status = backward_.decode_previous(slot, source, value);
        return spoil(slot, status, value);
    }
    template <typename Source> Status finish(Source &source) {
        if constexpr (ccsds123::is_bit_source<Source>::value) { // the forward form
            if (fault_ == Fault::GreedyFinish) {
                for (unsigned i = 0; i < 8U; ++i) {
                    source.skip_bits(32U);
                }
            }
        }
        return Status::Ok;
    }

  private:
    RawDecoder forward_;
    RawBackwardDecoder backward_;
    std::size_t at_;
    Fault fault_;
    const PredictorCase *test_;

    Status spoil(const Slot &slot, Status status, std::uint32_t &value) const {
        if (fault_ == Fault::None || fault_ == Fault::GreedyFinish ||
            slot.kind != SlotKind::MappedIndex || test_->index_of(slot.at) != at_) {
            return status;
        }
        if (fault_ == Fault::DecoderError) {
            return Status::InvalidCodedData;
        }
        value = 1U << test_->image.dynamic_range; // no mapped index has more than D bits
        return status;
    }
};

/// A schedule that gives a value too large for its bit depth.
struct OversizedSchedule {
    [[nodiscard]] static std::uint32_t read(const Slot & /*slot*/) { return 0x10000U; }
};

/// Each part of the pipeline hands on the first error of the parts it connects.
inline void check_pipeline_errors(const PredictorCase &test, const std::vector<Sample> &input,
                                  const std::vector<std::uint8_t> &bytes) {
    const RawWidths widths = raw_widths(test);
    const std::size_t probe = test.random(4) % test.sample_count();
    CoreMemory memory(test);
    ccsds123::Predictor<> predictor;
    ccsds123::SequenceCursor cursor(test.sequence());
    const auto restart = [&predictor, &test, &memory]() {
        require(predictor.init(test.image, test.params, test.encoding.order, memory.view()) ==
                Status::Ok);
    };

    std::vector<Sample> spoiled = input;
    spoiled[probe] = ccsds123::sample_range(test.image).upper + 1;
    SimpleBitSink sink;
    RawEncoder encoder(widths);
    restart();
    require(ccsds123::compress_body(predictor, cursor, CubeSource{&test, &spoiled},
                                    ScheduleSource{&test}, encoder, sink) == Status::InvalidSample);
    if (test.params.fidelity.periodic_update) {
        restart();
        require(ccsds123::compress_body(predictor, cursor, CubeSource{&test, &input},
                                        OversizedSchedule{}, encoder,
                                        sink) == Status::InvalidErrorLimit);
    }

    std::vector<Fault> faults = {Fault::DecoderError};
    if (test.image.dynamic_range < 32U) {
        faults.push_back(Fault::ImpossibleIndex);
    }
    std::vector<std::uint32_t> buffer(static_cast<std::size_t>(cursor.length()));
    for (const Fault fault : faults) {
        FaultyDecoder faulty(widths, probe, fault, test);
        CubeSink image(test);
        SimpleBitSource source(bytes);
        restart();
        require(ccsds123::decompress_body(predictor, cursor, faulty, source, image) ==
                Status::InvalidCodedData);
        SimpleBackwardBitSource backward(bytes);
        const Status first_pass = ccsds123::decode_body_backward(cursor, faulty, backward,
                                                                 {buffer.data(), buffer.size()});
        if (fault == Fault::DecoderError) {
            require(first_pass == Status::InvalidCodedData);
        } else {
            require(first_pass == Status::Ok);
            CubeSink second(test);
            restart();
            require(ccsds123::reconstruct_body(predictor, cursor, {buffer.data(), buffer.size()},
                                               second) == Status::InvalidCodedData);
        }
    }

    // The forward form with the same decoder without a fault, then a finish() that reads past
    // the end, then a body of which nothing arrived.
    const auto forward = [&](Fault fault, std::size_t size) {
        FaultyDecoder decoder(widths, probe, fault, test);
        CubeSink image(test);
        SimpleBitSource source(std::span<const std::uint8_t>(bytes.data(), size));
        restart();
        return ccsds123::decompress_body(predictor, cursor, decoder, source, image);
    };
    require(forward(Fault::None, bytes.size()) == Status::Ok);
    require(forward(Fault::GreedyFinish, bytes.size()) == Status::TruncatedData);
    require(forward(Fault::None, 0U) == Status::TruncatedData);

    // The backward pass over the last bytes only runs out of data.
    const std::size_t body_bytes = bytes.size() / 2U;
    RawBackwardDecoder backward_decoder(widths);
    SimpleBackwardBitSource tail(
        std::span<const std::uint8_t>(bytes.data() + bytes.size() - body_bytes, body_bytes));
    // The pass has to go back to the first bit of the stream, which the cut removed.
    require(ccsds123::decode_body_backward(cursor, backward_decoder, tail,
                                           {buffer.data(), buffer.size()}) ==
            Status::TruncatedData);
}

// ---------------------------------------------------------------------------------------------
// Decompression of arbitrary mapped indices.

/// Decompresses arbitrary mapped indices next to the reference model, in the order of the case.
/// The core must refuse exactly those that no quantizer index maps to; such a value is then
/// replaced by 0, which is always valid, and decompression goes on. At the end, compressing the
/// reconstructed image must give back the mapped indices that were used.
inline void check_decompression(const PredictorCase &test) {
    std::vector<std::uint32_t> mapped = test.mapped_indices();
    CoreRun run(test);
    ccsds123::Predictor<> predictor;
    require(predictor.init(test.image, test.params, test.encoding.order, run.memory.view()) ==
            Status::Ok);
    reference123::Model model(test);
    std::vector<Sample> output(test.sample_count());
    ccsds123::SequenceCursor cursor(test.sequence());
    do {
        const Slot slot = cursor.slot();
        if (slot.kind != SlotKind::MappedIndex) {
            load_limit(predictor, test, slot,
                       test.periodic_limit(slot.kind, period_of(test, slot), slot.at.z));
            continue;
        }
        const std::size_t index = test.index_of(slot.at);
        SampleValues values;
        std::optional<reference123::Values> expected = model.decompress(slot.at, mapped[index]);
        const Status status = predictor.decompress(slot.at, mapped[index], values);
        require(status == (expected.has_value() ? Status::Ok : Status::InvalidCodedData));
        if (!expected.has_value()) {
            mapped[index] = 0U;
            expected = model.decompress(slot.at, 0);
            require(expected.has_value());
            require(predictor.decompress(slot.at, 0U, values) == Status::Ok);
        }
        require_matches_reference(values, *expected);
        run.values[index] = values;
        output[index] = values.reconstructed;
    } while (cursor.advance());
    require_same_weights(test, run.memory, model);

    const CoreRun again = compress_with_core<ccsds123::AllFeatures>(test, output);
    for (std::size_t i = 0; i < output.size(); ++i) {
        require(again.values[i].mapped_index == mapped[i]);
        require_same_values(again.values[i], run.values[i]);
    }
}

} // namespace testing123

#endif // CCSDS123X0B2_FUZZ_PREDICTOR_CHECKS_HPP
