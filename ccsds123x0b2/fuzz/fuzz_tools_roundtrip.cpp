// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: end to end through the public interface of the library, for arbitrary valid
// parameters, images, header options and all three entropy coders. Input format:
// format_tools_roundtrip.hpp; the case is built by tools_case.hpp.
//
// Properties:
//   - compression succeeds within the announced bound and gives a multiple of B bytes;
//   - the compressed image is the one that the core writes with the simple bit streams (the
//     library's streams and wiring add and lose nothing);
//   - the header is read back; exactly the omitted tables in use are asked for as side
//     information; the decompressor gets only those, with garbage in everything else;
//   - decompression gives the reconstruction of the predictor alone: the input exactly when
//     lossless, else within the error limits; the periodic limit values and the hybrid initial
//     accumulators come back;
//   - compressing the reconstructed image with the parameters read from the compressed image
//     gives the same bytes;
//   - an image cut short is refused (by the forward coders as truncated), appended bytes and a
//     fill bit that is not zero are refused;
//   - a short output, too small working memory, a wrong raw size or format, wrong tables of
//     limits and samples out of range are refused with their errors.
// The last two groups are skipped for the images of extreme sizes.
//
// @req 4 5.2 5.3 5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "header_support.hpp"
#include "predictor_checks.hpp"
#include "simple_bit_stream.hpp"
#include "tools_case.hpp"
#include "tools_support.hpp"

#include <ccsds123x0b2/ccsds123.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using ccsds123::EntropyCoderType;
using ccsds123::Error;
using testing123::require;
using testing123::tools::Buffers;
using testing123::tools::HeaderBuffers;
using testing123::tools::ToolsCase;

/// The periodic error limit values of a case in the form the core pipeline takes.
struct CaseLimits {
    const testing123::PredictorCase &test;

    [[nodiscard]] std::uint32_t read(const ccsds123::Slot &slot) const {
        return test.periodic_limit(slot.kind, testing123::period_of(test, slot), slot.at.z);
    }
};

/// The samples of a case as an image source of the core pipeline.
struct CaseImage {
    const testing123::PredictorCase &test;
    const std::vector<ccsds123::Sample> &samples;

    [[nodiscard]] ccsds123::Sample read(const ccsds123::Position &at) const {
        return samples[test.index_of(at)];
    }
};

/// The compressed image as the core writes it with the simple sink.
struct Reference {
    std::vector<std::uint8_t> bytes;
    std::uint64_t header_bits = 0;
    std::uint64_t used_bits = 0; ///< header and body, without the fill bits
};

template <typename Encoder>
void reference_body(const ToolsCase &test, const std::vector<ccsds123::Sample> &samples,
                    Encoder &encoder, testing123::SimpleBitSink &sink) {
    const testing123::PredictorCase &predictor_case = test.predictor();
    testing123::CoreMemory memory(predictor_case);
    ccsds123::Predictor<> predictor;
    require(predictor.init(predictor_case.image, predictor_case.params,
                           predictor_case.encoding.order, memory.view()) == ccsds123::Status::Ok);
    ccsds123::SequenceCursor cursor(ccsds123::make_sequence_params(
        test.parameters.image, test.parameters.predictor, test.parameters.encoding));
    const CaseImage image{.test = predictor_case, .samples = samples};
    const CaseLimits limits{.test = predictor_case};
    require(ccsds123::compress_body(predictor, cursor, image, limits, encoder, sink) ==
            ccsds123::Status::Ok);
}

[[nodiscard]] Reference reference_image(const ToolsCase &test,
                                        const std::vector<ccsds123::Sample> &samples) {
    const ccsds123::Parameters &p = test.parameters;
    testing123::SimpleBitSink sink;
    Reference result;
    ccsds123::write_header(p.image, p.predictor, p.encoding, p.header, sink);
    result.header_bits = sink.bit_count();
    if (p.encoding.coder == EntropyCoderType::SampleAdaptive) {
        std::vector<ccsds123::SampleAdaptiveBandState> state(
            ccsds123::sample_adaptive_state_count(p.image, p.encoding.order));
        ccsds123::SampleAdaptiveEncoder encoder;
        require(encoder.init(p.image, p.predictor.fidelity, p.encoding,
                             {state.data(), state.size()}) == ccsds123::Status::Ok);
        reference_body(test, samples, encoder, sink);
    } else if (p.encoding.coder == EntropyCoderType::Hybrid) {
        std::vector<ccsds123::HybridEncoderState> state(p.image.nz);
        ccsds123::HybridEncoder encoder;
        require(encoder.init(p.image, p.predictor.fidelity, p.encoding,
                             {state.data(), state.size()}) == ccsds123::Status::Ok);
        reference_body(test, samples, encoder, sink);
    } else {
        ccsds123::BlockAdaptiveEncoder encoder;
        require(encoder.init(p.image, p.encoding) == ccsds123::Status::Ok);
        reference_body(test, samples, encoder, sink);
    }
    result.used_bits = sink.bit_count();
    ccsds123::append_fill_bits(sink, p.encoding.output_word_size);
    result.bytes = sink.bytes();
    return result;
}

/// @return the compressed image.
[[nodiscard]] std::vector<std::uint8_t> compress_case(const ccsds123::Parameters &parameters,
                                                      const std::vector<std::uint8_t> &raw,
                                                      const ccsds123::RawFormat &format,
                                                      const ccsds123::PeriodicLimits &limits) {
    const auto sizes = ccsds123::compression_sizes(parameters);
    require(sizes.has_value());
    Buffers buffers((*sizes).workspace);
    std::vector<std::uint8_t> out(static_cast<std::size_t>((*sizes).compressed_bytes), 0xA5);
    const auto size = ccsds123::compress(parameters, raw, format, buffers.view(), out, limits);
    require(size.has_value());
    require(*size <= out.size());
    require(*size % parameters.encoding.output_word_size == 0U);
    out.resize(*size);
    return out;
}

/// The memory of the header with the side information of a case: the omitted tables in use, and
/// markers in everything else.
struct Supplied {
    HeaderBuffers buffers;
    ccsds123::SideInformation side;
};

[[nodiscard]] Supplied supply(const ToolsCase &test, const std::vector<std::uint8_t> &compressed) {
    const auto sizes = ccsds123::read_sizes(compressed);
    require(sizes.has_value());
    require((*sizes).image.nz == test.parameters.image.nz);
    Supplied result{.buffers = HeaderBuffers(*sizes, testing123::header::marker_band(), 0xA5),
                    .side = testing123::header::needed_side_information(
                        test.parameters.image, test.parameters.predictor, test.parameters.encoding,
                        test.parameters.header)};
    for (std::size_t z = 0; z < result.buffers.bands.size(); ++z) {
        const ccsds123::BandParams &from = test.predictor().bands[z];
        ccsds123::BandParams &to = result.buffers.bands[z];
        if (result.side.weight_init) {
            to.directional_weight_init = from.directional_weight_init;
            to.central_weight_init = from.central_weight_init;
        }
        if (result.side.weight_exponent_offsets) {
            to.intra_band_offset = from.intra_band_offset;
            to.inter_band_offset = from.inter_band_offset;
        }
        if (result.side.damping) {
            to.damping = from.damping;
        }
        if (result.side.offsets) {
            to.offset = from.offset;
        }
        if (result.side.accumulator_init) {
            result.buffers.accumulator_table[z] = test.accumulator_table[z];
        }
    }
    return result;
}

/// read_parameters() asks for exactly the tables that the header omits and the image needs.
void check_side_information(const ToolsCase &test, const std::vector<std::uint8_t> &compressed) {
    Supplied given = supply(test, compressed);
    const bool any = std::ranges::any_of(testing123::header::kSideKinds,
                                         [&](auto kind) { return given.side.*kind; });
    ccsds123::Parameters parameters;
    const auto none = ccsds123::read_parameters(compressed, given.buffers.memory({}), parameters);
    require(none.has_value() == !any);
    if (any) {
        require(none.error() == Error::MissingSideInformation);
        require(parameters.predictor.prediction_bands ==
                test.parameters.predictor.prediction_bands);
    }
    for (const auto kind : testing123::header::kSideKinds) {
        if (given.side.*kind) {
            ccsds123::SideInformation less = given.side;
            less.*kind = false;
            Supplied again = supply(test, compressed);
            const auto status =
                ccsds123::read_parameters(compressed, again.buffers.memory(less), parameters);
            require(!status.has_value() && status.error() == Error::MissingSideInformation);
        }
    }
}

/// What decompression gave.
struct Output {
    std::vector<std::uint8_t> raw;
    std::vector<std::uint16_t> absolute;
    std::vector<std::uint16_t> relative;
};

/// Decompresses, checks what comes back, and compresses the result again.
[[nodiscard]] Output check_decompression(const ToolsCase &test,
                                         const std::vector<std::uint8_t> &compressed) {
    Supplied given = supply(test, compressed);
    const ccsds123::HeaderMemory memory = given.buffers.memory(given.side);
    ccsds123::Parameters parameters;
    require(ccsds123::read_parameters(compressed, memory, parameters).has_value());
    testing123::header::require_same_image(parameters.image, test.parameters.image);
    require(parameters.header.user_defined_data == test.parameters.header.user_defined_data);
    require(parameters.header.supplementary_tables.size() ==
            test.parameters.header.supplementary_tables.size());
    const auto sizes = ccsds123::decompression_sizes(parameters);
    require(sizes.has_value());
    require((*sizes).limits.absolute == test.absolute_limits.size());
    require((*sizes).limits.relative == test.relative_limits.size());

    Buffers buffers((*sizes).workspace);
    Output output;
    output.raw.assign(
        static_cast<std::size_t>(ccsds123::raw_image_size(parameters.image, test.format)), 0xA5);
    output.absolute.assign(test.absolute_limits.size(), 0xA5A5);
    output.relative.assign(test.relative_limits.size(), 0xA5A5);
    const auto result =
        ccsds123::decompress(compressed, memory, test.format, buffers.view(), output.raw,
                             {.absolute = output.absolute, .relative = output.relative});
    require(result.has_value());
    require(output.absolute == test.absolute_limits);
    require(output.relative == test.relative_limits);

    // compression with the parameters taken from the compressed image
    ccsds123::Parameters again = *result;
    std::vector<std::uint64_t> accumulators;
    if (again.encoding.coder == EntropyCoderType::Hybrid) {
        require(buffers.hybrid_accumulators == test.initial_accumulators);
        accumulators = buffers.hybrid_accumulators;
        again.encoding.hybrid.initial_accumulators = {accumulators.data(), accumulators.size()};
    }
    require(compress_case(again, output.raw, test.format,
                          {.absolute = output.absolute, .relative = output.relative}) ==
            compressed);
    return output;
}

/// The reconstruction is that of the predictor, within the error limits of the input.
void check_fidelity(const ToolsCase &test, const std::vector<ccsds123::Sample> &samples,
                    const std::vector<std::uint8_t> &reconstructed) {
    const testing123::PredictorCase &predictor = test.predictor();
    const testing123::CoreRun run =
        testing123::compress_with_core<ccsds123::AllFeatures>(predictor, samples);
    std::vector<ccsds123::Sample> expected(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        expected[i] = run.values[i].reconstructed;
    }
    require(reconstructed == test.raw_image(expected));
    const ccsds123::ImageParams &image = predictor.image;
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        for (std::uint32_t y = 0; y < image.ny; ++y) {
            for (std::uint32_t x = 0; x < image.nx; ++x) {
                const ccsds123::Position at{.z = z, .y = y, .x = x};
                const std::size_t i = predictor.index_of(at);
                const ccsds123::Sample error = expected[i] - samples[i];
                require((error < 0 ? -error : error) <= testing123::allowed_error(predictor, at));
            }
        }
    }
}

/// @return the result of decompressing some bytes with the side information of the case.
[[nodiscard]] bool decompresses(const ToolsCase &test, const std::vector<std::uint8_t> &bytes,
                                Error &error) {
    const auto header_sizes = ccsds123::read_sizes(bytes);
    if (!header_sizes.has_value()) {
        error = header_sizes.error();
        return false;
    }
    Supplied given = supply(test, bytes);
    const ccsds123::HeaderMemory memory = given.buffers.memory(given.side);
    ccsds123::Parameters parameters;
    const auto header = ccsds123::read_parameters(bytes, memory, parameters);
    if (!header.has_value()) {
        error = header.error();
        return false;
    }
    const auto sizes = ccsds123::decompression_sizes(parameters);
    require(sizes.has_value());
    Buffers buffers((*sizes).workspace);
    std::vector<std::uint8_t> raw(
        static_cast<std::size_t>(ccsds123::raw_image_size(parameters.image, test.format)));
    const auto result = ccsds123::decompress(bytes, memory, test.format, buffers.view(), raw);
    if (!result.has_value()) {
        error = result.error();
        return false;
    }
    return true;
}

/// Bytes cut off, bytes appended and fill bits that are not zero.
void check_damaged_ends(const ToolsCase &test, const Reference &reference) {
    const std::vector<std::uint8_t> &good = reference.bytes;
    const bool hybrid = test.parameters.encoding.coder == EntropyCoderType::Hybrid;
    const std::size_t word = test.parameters.encoding.output_word_size;
    const std::size_t header_bytes = reference.header_bits / 8U;
    const std::array<std::size_t, 4> lengths = {
        good.size() - 1U, good.size() - word, header_bytes,
        header_bytes + static_cast<std::size_t>(test.random(20) % (good.size() - header_bytes))};
    for (const std::size_t length : lengths) {
        const std::vector<std::uint8_t> cut(good.begin(),
                                            good.begin() + static_cast<std::ptrdiff_t>(length));
        Error error = Error::InvalidImageParameter;
        // The hybrid coder is read from its end: a cut image is arbitrary data to it, which it
        // refuses except by a rare chance.
        const bool accepted = decompresses(test, cut, error);
        if (!hybrid) {
            require(!accepted && error == Error::TruncatedData);
        }
    }
    {
        // a cut inside the header is seen by read_sizes() or by read_parameters()
        const std::vector<std::uint8_t> cut(
            good.begin(),
            good.begin() + static_cast<std::ptrdiff_t>(test.random(21) % header_bytes));
        Error error = Error::InvalidImageParameter;
        require(!decompresses(test, cut, error) && error == Error::TruncatedData);
    }
    if (hybrid) {
        // a whole output word between the header and the body
        std::vector<std::uint8_t> padded = good;
        padded.insert(padded.begin() + static_cast<std::ptrdiff_t>(header_bytes), word, 0U);
        Error error = Error::TruncatedData;
        require(!decompresses(test, padded, error) && error == Error::InvalidCodedData);
    }
    for (const std::size_t extra : {std::size_t{1}, word}) {
        std::vector<std::uint8_t> longer = good;
        longer.insert(longer.end(), extra, 0U);
        Error error = Error::TruncatedData;
        require(!decompresses(test, longer, error) && error == Error::InvalidCodedData);
    }
    if (reference.used_bits < 8U * good.size() && !hybrid) {
        std::vector<std::uint8_t> filled = good;
        filled.back() = static_cast<std::uint8_t>(filled.back() | 1U);
        Error error = Error::TruncatedData;
        require(!decompresses(test, filled, error) && error == Error::InvalidCodedData);
    }
}

/// Everything that compress() refuses.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input, then output
void check_compression_refusals(const ToolsCase &test, const std::vector<std::uint8_t> &raw,
                                const std::vector<std::uint8_t> &compressed) {
    const ccsds123::Parameters &p = test.parameters;
    const auto sizes = ccsds123::compression_sizes(p);
    require(sizes.has_value());
    require(compressed.size() <= (*sizes).compressed_bytes);
    require((*sizes).limits.absolute == test.absolute_limits.size());
    require((*sizes).limits.relative == test.relative_limits.size());
    Buffers buffers((*sizes).workspace);
    const auto status = [&](const std::vector<std::uint8_t> &input,
                            const ccsds123::RawFormat &format, const ccsds123::Workspace &space,
                            std::size_t room, const ccsds123::PeriodicLimits &limits) {
        std::vector<std::uint8_t> out(room);
        const auto result = ccsds123::compress(p, input, format, space, out, limits);
        require(!result.has_value());
        return result.error();
    };
    const std::size_t room = compressed.size();
    require(status(raw, test.format, buffers.view(), room - 1U, test.limits()) ==
            Error::OutputOverflow);
    require(status(raw, test.format, buffers.view(),
                   static_cast<std::size_t>(test.random(22) % room),
                   test.limits()) == Error::OutputOverflow);
    std::vector<std::uint8_t> wrong = raw;
    wrong.push_back(0U);
    require(status(wrong, test.format, buffers.view(), room, test.limits()) ==
            Error::InvalidRawImage);
    ccsds123::RawFormat bad = test.format;
    bad.bytes_per_sample = 3U;
    require(status(raw, bad, buffers.view(), room, test.limits()) == Error::InvalidRawImage);

    // each array of the workspace, one element short
    const auto short_by_one = [&](auto member) {
        ccsds123::Workspace space = buffers.view();
        if (!(space.*member).empty()) {
            space.*member = (space.*member).first((space.*member).size() - 1U);
            require(status(raw, test.format, space, room, test.limits()) ==
                    Error::InsufficientMemory);
        }
    };
    short_by_one(&ccsds123::Workspace::representatives);
    short_by_one(&ccsds123::Workspace::central_differences);
    short_by_one(&ccsds123::Workspace::weights);
    short_by_one(&ccsds123::Workspace::error_limits);
    short_by_one(&ccsds123::Workspace::sample_adaptive_states);
    short_by_one(&ccsds123::Workspace::hybrid_encoder_states);

    std::vector<std::uint16_t> more = test.absolute_limits;
    more.push_back(0U);
    require(status(raw, test.format, buffers.view(), room,
                   {.absolute = more, .relative = test.relative_limits}) ==
            Error::InvalidErrorLimit);
    std::vector<std::uint16_t> more_relative = test.relative_limits;
    more_relative.push_back(0U);
    require(status(raw, test.format, buffers.view(), room,
                   {.absolute = test.absolute_limits, .relative = more_relative}) ==
            Error::InvalidErrorLimit);
    const ccsds123::FidelityParams &fidelity = p.predictor.fidelity;
    if (!test.absolute_limits.empty() && fidelity.absolute.bit_depth < 16U) {
        std::vector<std::uint16_t> large = test.absolute_limits;
        large[test.random(23) % large.size()] =
            static_cast<std::uint16_t>(1U << fidelity.absolute.bit_depth);
        require(status(raw, test.format, buffers.view(), room,
                       {.absolute = large, .relative = test.relative_limits}) ==
                Error::InvalidErrorLimit);
    }

    // a sample outside the dynamic range, where the container can hold one
    if (8U * test.format.bytes_per_sample > p.image.dynamic_range) {
        std::vector<ccsds123::Sample> samples = test.predictor().samples();
        const ccsds123::SampleRange range = ccsds123::sample_range(p.image);
        const std::size_t at = test.random(24) % samples.size();
        samples[at] = range.upper + 1;
        require(status(test.raw_image(samples), test.format, buffers.view(), room, test.limits()) ==
                Error::InvalidSample);
    }
}

/// Invalid parameters and raw formats, through every function of the interface that takes them.
void check_parameter_refusals(const ToolsCase &test, const std::vector<std::uint8_t> &raw) {
    const auto refused = [&](const ccsds123::Parameters &p, Error expected) {
        const auto sizes = ccsds123::compression_sizes(p);
        require(!sizes.has_value() && sizes.error() == expected);
        const auto result = ccsds123::compress(p, raw, test.format, {}, {});
        require(!result.has_value() && result.error() == expected);
    };
    // those that decompression needs too
    const auto refused_both = [&](const ccsds123::Parameters &p, Error expected) {
        refused(p, expected);
        const auto sizes = ccsds123::decompression_sizes(p);
        require(!sizes.has_value() && sizes.error() == expected);
    };
    ccsds123::Parameters p = test.parameters;
    p.image.nx = 0U;
    refused_both(p, Error::InvalidImageParameter);
    p = test.parameters;
    p.predictor.weight_resolution = 3U;
    refused_both(p, Error::InvalidPredictorParameter);
    p = test.parameters;
    p.encoding.output_word_size = 9U;
    refused_both(p, Error::InvalidEncodingParameter);
    if (test.parameters.encoding.coder == EntropyCoderType::Hybrid) {
        // the initial accumulator values are needed by compression only
        p = test.parameters;
        p.encoding.hybrid.initial_accumulators = {test.initial_accumulators.data(),
                                                  test.initial_accumulators.size() - 1U};
        refused(p, Error::InvalidEncodingParameter);
        require(ccsds123::decompression_sizes(p).has_value());
    }

    std::vector<ccsds123::RawFormat> formats(4U, test.format);
    // The enumerations have a fixed underlying type, so these conversions are defined.
    // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
    formats[0].layout = static_cast<ccsds123::SampleLayout>(3);
    formats[1].byte_order = static_cast<common::ByteOrder>(2);
    // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
    formats[2].bytes_per_sample = 0U;
    // too few bits where a byte cannot hold D, else too many bytes
    formats[3].bytes_per_sample = test.parameters.image.dynamic_range > 8U ? 1U : 8U;
    for (const ccsds123::RawFormat &format : formats) {
        require(!ccsds123::is_valid_raw_format(test.parameters.image, format));
        const auto result = ccsds123::compress(test.parameters, raw, format, {}, {});
        require(!result.has_value() && result.error() == Error::InvalidRawImage);
    }
}

/// Everything that decompress() refuses about the memory of its caller.
void check_decompression_refusals(const ToolsCase &test,
                                  const std::vector<std::uint8_t> &compressed) {
    Supplied given = supply(test, compressed);
    const ccsds123::HeaderMemory memory = given.buffers.memory(given.side);
    ccsds123::Parameters parameters;
    require(ccsds123::read_parameters(compressed, memory, parameters).has_value());
    const auto sizes = ccsds123::decompression_sizes(parameters);
    require(sizes.has_value());
    Buffers buffers((*sizes).workspace);
    const auto size =
        static_cast<std::size_t>(ccsds123::raw_image_size(parameters.image, test.format));
    std::vector<std::uint8_t> raw(size + 1U);
    const std::span<std::uint8_t> exact = std::span(raw).first(size);
    const auto status = [&](const ccsds123::HeaderMemory &header_memory,
                            const ccsds123::Workspace &space, std::span<std::uint8_t> out,
                            const ccsds123::PeriodicLimitsOutput &limits) {
        const auto result =
            ccsds123::decompress(compressed, header_memory, test.format, space, out, limits);
        require(!result.has_value());
        return result.error();
    };
    require(status(memory, buffers.view(), raw, {}) == Error::InvalidRawImage);
    require(status(memory, buffers.view(), exact.first(size - 1U), {}) == Error::InvalidRawImage);
    const auto short_by_one = [&](auto member) {
        ccsds123::Workspace space = buffers.view();
        if (!(space.*member).empty()) {
            space.*member = (space.*member).first((space.*member).size() - 1U);
            require(status(memory, space, exact, {}) == Error::InsufficientMemory);
        }
    };
    short_by_one(&ccsds123::Workspace::representatives);
    short_by_one(&ccsds123::Workspace::central_differences);
    short_by_one(&ccsds123::Workspace::weights);
    short_by_one(&ccsds123::Workspace::error_limits);
    short_by_one(&ccsds123::Workspace::sample_adaptive_states);
    short_by_one(&ccsds123::Workspace::hybrid_accumulators);
    short_by_one(&ccsds123::Workspace::hybrid_values);
    std::vector<std::uint16_t> wrong(test.absolute_limits.size() + 1U);
    require(status(memory, buffers.view(), exact, {.absolute = wrong, .relative = {}}) ==
            Error::InvalidErrorLimit);
    std::vector<std::uint16_t> wrong_relative(test.relative_limits.size() + 1U);
    require(status(memory, buffers.view(), exact, {.absolute = {}, .relative = wrong_relative}) ==
            Error::InvalidErrorLimit);
    ccsds123::HeaderMemory small = memory;
    small.bands = {memory.bands.data(), memory.bands.size() - 1U};
    require(status(small, buffers.view(), exact, {}) == Error::InsufficientMemory);
    // decompress() reads the header itself
    const auto empty = ccsds123::decompress({}, memory, test.format, buffers.view(), exact);
    require(!empty.has_value() && empty.error() == Error::TruncatedData);
    ccsds123::RawFormat bad = test.format;
    bad.bytes_per_sample = 3U;
    const auto format = ccsds123::decompress(compressed, memory, bad, buffers.view(), exact);
    require(!format.has_value() && format.error() == Error::InvalidRawImage);
    // the tables of limit values are optional
    require(
        ccsds123::decompress(compressed, memory, test.format, buffers.view(), exact).has_value());
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const ToolsCase test(inputfmt::tools_roundtrip::parse({data, size}));
    const std::vector<ccsds123::Sample> samples = test.predictor().samples();
    const std::vector<std::uint8_t> raw = test.raw_image(samples);
    const std::vector<std::uint8_t> compressed =
        compress_case(test.parameters, raw, test.format, test.limits());
    const Reference reference = reference_image(test, samples);
    require(compressed == reference.bytes);
    const Output output = check_decompression(test, compressed);
    check_fidelity(test, samples, output.raw);
    if (samples.size() >= ccsds123::kMaxDimension) {
        return 0; // extreme sizes: the checks below do not depend on the size and would be slow
    }
    check_side_information(test, compressed);
    check_damaged_ends(test, reference);
    check_compression_refusals(test, raw, compressed);
    check_parameter_refusals(test, raw);
    check_decompression_refusals(test, compressed);
    return 0;
}
