// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decode first. Arbitrary bytes are decompressed through the public interface; when
// that succeeds, the reconstructed image is compressed with the parameters taken from the
// compressed image and decompressed again. Input format: format_tools_decode.hpp. Images whose
// header declares more than the budgets below are not decoded.
//
// Properties:
//   - every input is either decompressed or refused with an error; nothing asserts;
//   - an accepted image can be compressed again with the parameters, the periodic error limit
//     values and, for the hybrid coder, the initial accumulator values that decompression gave;
//   - the header of the new compressed image is that of the input;
//   - sample-adaptive and hybrid coder: the new compressed image is the input, byte for byte
//     (their decoders accept only what their encoders write);
//   - block-adaptive coder, whose decoder accepts coded data sets that the encoder does not
//     choose (CCSDS 121.0-B-2, 3.6): the new compressed image decompresses to the same image
//     and the same limit values, and compressing that gives it again;
//   - the new compressed image is within the announced bound.
//
// @req 4 5.2 5.3 5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_tools_decode.hpp"
#include "header_support.hpp"
#include "predictor_case.hpp"
#include "tools_support.hpp"

#include <ccsds123x0b2/ccsds123.hpp>

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using ccsds123::EntropyCoderType;
using ccsds123::Error;
using testing123::require;
using testing123::tools::Buffers;
using testing123::tools::HeaderBuffers;

/// Budgets on what a header may declare, so that no input makes one execution huge.
constexpr std::uint64_t kMaxSamples = 1U << 15U;
constexpr std::uint32_t kMaxBands = 1U << 12U;
constexpr std::uint64_t kMaxTableElements = 1U << 14U;

/// Everything that decompression gave.
struct Decoded {
    ccsds123::Parameters parameters;
    std::vector<std::uint8_t> raw;
    std::vector<std::uint16_t> absolute;
    std::vector<std::uint16_t> relative;
    std::vector<std::uint64_t> accumulators; ///< hybrid: the initial values
};

/// Fills the side information that the header omits with valid values.
void fill_side_information(const ccsds123::Parameters &p, const ccsds123::SideInformation &need,
                           std::uint32_t seed, HeaderBuffers &buffers) {
    if (seed == 0U) {
        return;
    }
    const auto random = [seed](std::uint64_t z, std::uint64_t which, std::uint64_t count) {
        return testing123::hash_of(seed, z, which, 0U) % count;
    };
    const unsigned theta = p.predictor.representative_resolution;
    const unsigned depth = p.image.dynamic_range;
    for (std::size_t z = 0; z < buffers.bands.size(); ++z) {
        ccsds123::BandParams &band = buffers.bands[z];
        if (need.weight_init) {
            const auto half = static_cast<std::int64_t>(
                std::uint64_t{1} << (p.predictor.weight_init_resolution - 1U));
            const auto value = [&](std::uint64_t which) {
                return static_cast<std::int32_t>(
                    static_cast<std::int64_t>(
                        random(z, which, static_cast<std::uint64_t>(2 * half))) -
                    half);
            };
            for (unsigned i = 0; i < ccsds123::kDirectionalDifferences; ++i) {
                band.directional_weight_init[i] = value(i);
            }
            for (unsigned i = 0; i < ccsds123::kMaxPredictionBands; ++i) {
                band.central_weight_init[i] = value(3U + i);
            }
        }
        if (need.weight_exponent_offsets) {
            band.intra_band_offset =
                static_cast<std::int8_t>(static_cast<int>(random(z, 20, 12)) - 6);
            for (unsigned i = 0; i < ccsds123::kMaxPredictionBands; ++i) {
                band.inter_band_offset[i] =
                    static_cast<std::int8_t>(static_cast<int>(random(z, 21U + i, 12)) - 6);
            }
        }
        if (need.damping) {
            band.damping = static_cast<std::uint8_t>(random(z, 40, 1U << theta));
        }
        if (need.offsets && p.predictor.fidelity.method != ccsds123::FidelityMethod::Lossless) {
            band.offset = static_cast<std::uint8_t>(random(z, 41, 1U << theta));
        }
        if (need.accumulator_init) {
            buffers.accumulator_table[z] =
                static_cast<std::uint8_t>(random(z, 42, std::min(depth - 2U, 14U) + 1U));
        }
    }
}

/// Decompresses and requires success, for an image that this harness compressed.
[[nodiscard]] Decoded decompress_again(const std::vector<std::uint8_t> &compressed,
                                       const ccsds123::HeaderMemory &memory,
                                       const ccsds123::RawFormat &format) {
    Decoded result;
    require(ccsds123::read_parameters(compressed, memory, result.parameters).has_value());
    const auto sizes = ccsds123::decompression_sizes(result.parameters);
    require(sizes.has_value());
    Buffers buffers((*sizes).workspace);
    result.raw.resize(
        static_cast<std::size_t>(ccsds123::raw_image_size(result.parameters.image, format)));
    result.absolute.resize(static_cast<std::size_t>((*sizes).limits.absolute));
    result.relative.resize(static_cast<std::size_t>((*sizes).limits.relative));
    const auto parameters =
        ccsds123::decompress(compressed, memory, format, buffers.view(), result.raw,
                             {.absolute = result.absolute, .relative = result.relative});
    require(parameters.has_value());
    result.parameters = *parameters;
    result.accumulators = buffers.hybrid_accumulators;
    return result;
}

/// Compresses what decompression gave, with its parameters.
[[nodiscard]] std::vector<std::uint8_t> recompress(const Decoded &decoded,
                                                   const ccsds123::RawFormat &format) {
    ccsds123::Parameters parameters = decoded.parameters;
    parameters.encoding.hybrid.initial_accumulators = {decoded.accumulators.data(),
                                                       decoded.accumulators.size()};
    const auto sizes = ccsds123::compression_sizes(parameters);
    require(sizes.has_value());
    Buffers buffers((*sizes).workspace);
    std::vector<std::uint8_t> out(static_cast<std::size_t>((*sizes).compressed_bytes));
    const auto size =
        ccsds123::compress(parameters, decoded.raw, format, buffers.view(), out,
                           {.absolute = decoded.absolute, .relative = decoded.relative});
    require(size.has_value());
    out.resize(*size);
    return out;
}

/// @return the size in bytes of the header of an accepted compressed image.
[[nodiscard]] std::size_t header_size(const ccsds123::Parameters &p) {
    ccsds123::PackerSink counter({});
    ccsds123::write_header(p.image, p.predictor, p.encoding, p.header, counter);
    return static_cast<std::size_t>(counter.bit_count() / 8U);
}

/// The first decompression, of arbitrary bytes.
///
/// @return whether the input was accepted.
[[nodiscard]] bool decompress_input(const std::vector<std::uint8_t> &compressed,
                                    const ccsds123::HeaderMemory &memory,
                                    const ccsds123::RawFormat &format, Decoded &result) {
    const auto sizes = ccsds123::decompression_sizes(result.parameters);
    require(sizes.has_value()); // what read_parameters() accepts is valid
    Buffers buffers((*sizes).workspace);
    result.raw.resize(
        static_cast<std::size_t>(ccsds123::raw_image_size(result.parameters.image, format)));
    result.absolute.resize(static_cast<std::size_t>((*sizes).limits.absolute));
    result.relative.resize(static_cast<std::size_t>((*sizes).limits.relative));
    const auto parameters =
        ccsds123::decompress(compressed, memory, format, buffers.view(), result.raw,
                             {.absolute = result.absolute, .relative = result.relative});
    if (!parameters.has_value()) {
        require(parameters.error() == Error::InvalidCodedData ||
                parameters.error() == Error::TruncatedData);
        return false;
    }
    result.parameters = *parameters;
    result.accumulators = buffers.hybrid_accumulators;
    return true;
}

void run(const inputfmt::tools_decode::Input &input) {
    // an exactly sized copy, so that the sanitizers see any read outside it
    const std::vector<std::uint8_t> compressed(input.image.begin(), input.image.end());
    const auto sizes = ccsds123::read_sizes(compressed);
    if (!sizes.has_value()) {
        require(sizes.error() == Error::InvalidCodedData || sizes.error() == Error::TruncatedData);
        return;
    }
    const ccsds123::ImageParams &image = (*sizes).image;
    if (image.nz > kMaxBands || std::uint64_t{image.nx} * image.ny > kMaxSamples ||
        std::uint64_t{image.nx} * image.ny * image.nz > kMaxSamples ||
        (*sizes).supplementary_element_count > kMaxTableElements) {
        return;
    }
    HeaderBuffers buffers(*sizes, ccsds123::BandParams{}, 0U);
    // With every table declared as supplied, all zeros, which suit any header, the header says
    // which tables it omits.
    constexpr ccsds123::SideInformation kAll = {.weight_init = true,
                                                .weight_exponent_offsets = true,
                                                .damping = true,
                                                .offsets = true,
                                                .accumulator_init = true};
    const ccsds123::HeaderMemory memory = buffers.memory(kAll);
    Decoded first;
    const auto header = ccsds123::read_parameters(compressed, memory, first.parameters);
    if (!header.has_value()) {
        require(header.error() == Error::InvalidCodedData ||
                header.error() == Error::TruncatedData);
        return;
    }
    const ccsds123::Parameters &p = first.parameters;
    const ccsds123::SideInformation need =
        testing123::header::needed_side_information(p.image, p.predictor, p.encoding, p.header);
    fill_side_information(p, need, input.seed, buffers);

    ccsds123::RawFormat format;
    format.layout = static_cast<ccsds123::SampleLayout>((input.raw & 3U) % 3U);
    format.byte_order = (input.raw & 4U) != 0U ? common::ByteOrder::Little : common::ByteOrder::Big;
    format.bytes_per_sample = (input.raw & 8U) != 0U
                                  ? std::uint8_t{4}
                                  : ccsds123::smallest_sample_bytes(p.image.dynamic_range);
    require(ccsds123::read_parameters(compressed, memory, first.parameters).has_value());
    if (!decompress_input(compressed, memory, format, first)) {
        return;
    }

    const std::vector<std::uint8_t> again = recompress(first, format);
    const std::size_t header_bytes = header_size(first.parameters);
    require(again.size() >= header_bytes && compressed.size() >= header_bytes);
    require(std::equal(again.begin(), again.begin() + static_cast<std::ptrdiff_t>(header_bytes),
                       compressed.begin()));
    if (first.parameters.encoding.coder != EntropyCoderType::BlockAdaptive) {
        require(again == compressed);
        return;
    }
    const Decoded second = decompress_again(again, memory, format);
    require(second.raw == first.raw);
    require(second.absolute == first.absolute);
    require(second.relative == first.relative);
    require(recompress(second, format) == again);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    run(inputfmt::tools_decode::parse({data, size}));
    return 0;
}
