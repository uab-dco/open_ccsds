// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
//
// The output that fuzz_adapters defines for an input, shared by the harness, the expected-output
// check and fuzz_tools_roundtrip: the library entry points compress_cube and decompress_cube
// (src/ccsds122x1.hpp) and the raw cubes (src/raw_cube.hpp) against the cube coder on the same
// cube. Input format: format_adapters.hpp.
//
// Properties:
//   - a raw cube is the samples in the order that the layout defines (a model that runs the loops
//     of each layout and writes the bytes of each sample one at a time); read_raw_cube gives the
//     cube back and write_raw_cube gives the raw cube back;
//   - compress_cube is encode_cube on the same samples: the same error, or the same summary and
//     the same bytes and collections; decompress_cube is decode_cube: the same error or summary,
//     cube and side information, and the raw cube is the model's of what decode_cube gives (for D
//     = 0 and a lossless 2D coder, the input cube);
//   - a raw cube that is one byte short or long, a sample outside the n bits, a sample array that
//     is one short, an output that is one byte short, a raw output that is one byte short, a
//     sample size that is not 1, 2 or 4 or too small for the bit depth, and parameters that the
//     standard does not allow are refused with the error that says which;
//   - a compressed image that is cut (in half, or to one byte) is decoded alike by the library and
//     the cube decoder.
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_ADAPTERS_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_ADAPTERS_HPP

#include <ccsds122x1b1/ccsds122x1.hpp>

#include "format_adapters.hpp"
#include "output_cube_coder.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {
namespace adapters {

namespace lib = ::ccsds122x1;
namespace cc = cubecoder;
using cc::CubeInput;

/// @param[in] volume a cube in band sequential order, `(z * NY + y) * NX + x`.
/// @param[in] shape its sizes.
/// @param[in] format a valid format.
/// @return the raw cube: the samples in the order of the loops of the layout (the slowest
/// coordinate first), each as the bytes of its two's complement over the bytes of the sample.
[[nodiscard]] inline std::vector<std::uint8_t> model_raw(const std::vector<std::int32_t> &volume,
                                                         const lib::CubeShape &shape,
                                                         const lib::RawFormat &format) {
    std::vector<std::array<std::uint32_t, 3>> order; // x, y, z of each sample of the file
    const auto add = [&order](std::uint32_t x, std::uint32_t y, std::uint32_t z) {
        order.push_back({x, y, z});
    };
    if (format.layout == lib::SampleLayout::Bsq) {
        for (std::uint32_t z = 0; z < shape.bands; ++z) {
            for (std::uint32_t y = 0; y < shape.height; ++y) {
                for (std::uint32_t x = 0; x < shape.width; ++x) {
                    add(x, y, z);
                }
            }
        }
    } else if (format.layout == lib::SampleLayout::Bip) {
        for (std::uint32_t y = 0; y < shape.height; ++y) {
            for (std::uint32_t x = 0; x < shape.width; ++x) {
                for (std::uint32_t z = 0; z < shape.bands; ++z) {
                    add(x, y, z);
                }
            }
        }
    } else {
        for (std::uint32_t y = 0; y < shape.height; ++y) {
            for (std::uint32_t z = 0; z < shape.bands; ++z) {
                for (std::uint32_t x = 0; x < shape.width; ++x) {
                    add(x, y, z);
                }
            }
        }
    }
    std::vector<std::uint8_t> out;
    for (const auto &[x, y, z] : order) {
        const std::int64_t value =
            volume[(((std::size_t{z} * shape.height) + y) * shape.width) + x];
        std::vector<std::uint8_t> octets;
        for (unsigned k = 0; k < format.sample_bytes; ++k) { // least significant byte first
            const std::int64_t shifted = value >> (8U * k);  // arithmetic: the sign extends
            octets.push_back(static_cast<std::uint8_t>(shifted & 0xFF));
        }
        if (format.big_endian) {
            std::reverse(octets.begin(), octets.end());
        }
        out.insert(out.end(), octets.begin(), octets.end());
    }
    return out;
}

/// @param[in] value a sample.
/// @param[in] depth n.
/// @param[in] is_signed whether the samples are signed.
/// @return whether it fits n bits.
[[nodiscard]] inline bool fits_depth(std::int64_t value, unsigned depth, bool is_signed) {
    const std::int64_t half = std::int64_t{1} << (depth - 1U);
    return is_signed ? (value >= -half && value < half) : (value >= 0 && value < 2 * half);
}

/// @param[in] a a result of a compression or decompression.
/// @param[in] b the other.
/// @return whether both are the same error, or both are values.
template <typename A, typename B> [[nodiscard]] inline bool same_outcome(const A &a, const B &b) {
    return a.has_value() == b.has_value() && (a.has_value() || a.error() == b.error());
}

/// @param[in] data the bytes of a case of fuzz_adapters.
/// @return the output of the case; the program ends when a property does not hold.
[[nodiscard]] inline std::string adapters_output(std::span<const std::uint8_t> data) {
    const inputfmt::adapters::Prefix prefix = inputfmt::adapters::parse_prefix(data);
    const std::vector<std::uint8_t> bytes = inputfmt::adapters::parse_rest(data);
    const CubeInput in = inputfmt::cube::parse(bytes);
    if (in.layout_only) {
        return "layout only: nothing to code here\n";
    }
    if (in.transform == 3U && !inputfmt::cube::aat_within_range(in)) {
        return "skipped: an output of the AAT would not fit the downshift\n";
    }
    require(lib::default_sample_bytes(1U) == 1U && lib::default_sample_bytes(8U) == 1U &&
            lib::default_sample_bytes(9U) == 2U && lib::default_sample_bytes(16U) == 2U &&
            lib::default_sample_bytes(17U) == 4U && lib::default_sample_bytes(25U) == 4U);
    constexpr std::array<unsigned, 4> kSizes = {1U, 2U, 4U, 3U};
    // The fourth is a value of the type that is not a layout: the format is refused.
    constexpr std::array<lib::SampleLayout, 4> kLayouts = {
        lib::SampleLayout::Bsq, lib::SampleLayout::Bip, lib::SampleLayout::Bil,
        static_cast<lib::SampleLayout>(3)};
    const lib::RawFormat format{.layout = kLayouts[prefix.layout],
                                .sample_bytes = kSizes[prefix.size_code],
                                .big_endian = prefix.big_endian};
    const unsigned options = bytes[23] & 31U;
    const cc::AatArrays aat = cc::aat_arrays(in);
    const lib::CubeCoding coding = cc::make_coding(in, options, aat);
    const std::string header = "layout " + std::to_string(prefix.layout) + " bytes " +
                               std::to_string(format.sample_bytes) +
                               (format.big_endian ? " big" : " little") + " transform " +
                               std::to_string(in.transform);
    // What is refused before any memory is looked at.
    const bool encoder_valid = lib::validate_coding(coding, false) == lib::Status::Ok;
    const bool decoder_valid = lib::validate_coding(coding, true) == lib::Status::Ok;
    if (!encoder_valid || !lib::is_valid_raw_format(format, in.depth)) {
        const auto refused = lib::compress_cube(coding, format, {}, lib::CubeMemory{}, {}, {});
        require(!refused && refused.error() == lib::Error::InvalidParameter);
    }
    if (!decoder_valid ||
        !lib::is_valid_raw_format(format, lib::decoded_sample_kind(coding).bit_depth)) {
        const auto refused =
            lib::decompress_cube(coding, format, {}, lib::CubeMemory{}, {}, lib::AatOutput{}, {});
        require(!refused && refused.error() == lib::Error::InvalidParameter);
    }
    if (!encoder_valid || !lib::is_valid_raw_format(format, in.depth)) {
        return header + " refused: parameters or format\n";
    }
    const std::vector<std::int32_t> volume = cc::int32_samples(in);
    for (const std::int32_t sample : volume) {
        if (!fits_depth(sample, in.depth, in.is_signed())) {
            return header + " skipped: samples outside the n bits\n";
        }
    }
    const lib::CubeShape shape{.width = static_cast<std::uint32_t>(in.width),
                               .height = static_cast<std::uint32_t>(in.lines),
                               .bands = static_cast<std::uint32_t>(in.bands)};
    const lib::SampleKind kind{.bit_depth = in.depth, .is_signed = in.is_signed()};
    const std::vector<std::uint8_t> raw = model_raw(volume, shape, format);
    require(raw.size() == lib::raw_cube_bytes(shape, format));
    // The raw layouts alone.
    std::vector<std::int32_t> read(volume.size(), 0);
    require(lib::read_raw_cube(raw, shape, kind, format, read).has_value() && read == volume);
    require(lib::read_raw_cube(raw, shape, kind, format,
                               std::span<std::int32_t>(read).first(read.size() - 1U))
                .error() == lib::Error::InsufficientMemory);
    std::vector<std::uint8_t> written(raw.size(), 0xA5U);
    lib::write_raw_cube(volume, shape, format, written);
    require(written == raw);
    // compress_cube is encode_cube.
    const std::size_t bound = lib::max_compressed_bytes(coding);
    cc::Arena arena(lib::cube_sizes(coding, false), bound);
    std::vector<std::int32_t> samples(lib::volume_samples(coding, false), 0);
    std::vector<std::uint8_t> out(bound, 0U);
    const auto done = lib::compress_cube(coding, format, raw, arena.memory(), samples, out);
    const cc::Encoded direct = cc::encode(coding, volume);
    require(same_outcome(done, direct.result));
    if (!done) {
        return header + " refused by both: error " +
               std::to_string(static_cast<int>(done.error())) + "\n";
    }
    require(done->bytes == direct.result->bytes &&
            done->collections == direct.result->collections &&
            done->staged_bytes == direct.result->staged_bytes);
    require(std::equal(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(done->bytes),
                       direct.bytes.begin(), direct.bytes.end()));
    // What compress_cube refuses.
    const unsigned flags = prefix.flags;
    const auto error_of = [&](std::span<const std::uint8_t> input, std::span<std::int32_t> volume_,
                              std::span<std::uint8_t> output) {
        const auto result =
            lib::compress_cube(coding, format, input, arena.memory(), volume_, output);
        require(!result);
        return result.error();
    };
    require(error_of({}, samples, out) == lib::Error::InvalidSamples);
    if ((flags & 1U) != 0U) {
        require(error_of(std::span<const std::uint8_t>(raw).first(raw.size() - 1U), samples, out) ==
                lib::Error::InvalidSamples);
    }
    if ((flags & 2U) != 0U) {
        std::vector<std::uint8_t> longer = raw;
        longer.push_back(0U);
        require(error_of(longer, samples, out) == lib::Error::InvalidSamples);
    }
    if ((flags & 4U) != 0U && in.depth < 8U * format.sample_bytes) {
        // The first sample of the file set to the first value above the n bits.
        std::vector<std::int32_t> changed = volume;
        changed[0] = static_cast<std::int32_t>(std::int64_t{1}
                                               << (in.is_signed() ? in.depth - 1U : in.depth));
        const std::vector<std::uint8_t> wrong = model_raw(changed, shape, format);
        require(error_of(wrong, samples, out) == lib::Error::InvalidSamples);
        if (in.is_signed()) { // and the first value below
            changed[0] = static_cast<std::int32_t>(-(std::int64_t{1} << (in.depth - 1U)) - 1);
            require(error_of(model_raw(changed, shape, format), samples, out) ==
                    lib::Error::InvalidSamples);
        }
    }
    if ((flags & 8U) != 0U) {
        require(error_of(raw, std::span<std::int32_t>(samples).first(samples.size() - 1U), out) ==
                lib::Error::InsufficientMemory);
    }
    if ((flags & 16U) != 0U) {
        require(error_of(raw, samples, std::span<std::uint8_t>(out).first(done->bytes - 1U)) ==
                lib::Error::OutputOverflow);
    }
    // decompress_cube is decode_cube.
    std::vector<std::uint8_t> stream(out.begin(),
                                     out.begin() + static_cast<std::ptrdiff_t>(done->bytes));
    if ((flags & 32U) != 0U) {
        stream.resize(stream.size() / 2U);
    }
    if ((flags & 128U) != 0U) {
        stream.resize(1U); // not even the first header
    }
    lib::RawFormat out_format = format;
    if (coding.cube.transform == lib::SpectralTransform::Aat && format.sample_bytes != 4U) {
        // The bands of T-down have 25 bits (or more): a sample of fewer bytes cannot hold them.
        const auto refused = lib::decompress_cube(coding, format, stream, arena.memory(), samples,
                                                  lib::AatOutput{}, out);
        require(!refused && refused.error() == lib::Error::InvalidParameter);
        out_format.sample_bytes = 4U;
    }
    const lib::CubeShape out_shape{
        .width = shape.width, .height = shape.height, .bands = coding.cube.transformed_bands};
    cc::Arena decoder_arena(lib::cube_sizes(coding, true), 0U);
    std::vector<std::int32_t> decoded(lib::volume_samples(coding, true), 0);
    const lib::AatOutputSizes sizes = lib::aat_output_sizes(coding);
    std::vector<std::int32_t> aat_q(sizes.q, 0);
    std::vector<std::int32_t> aat_v(sizes.v, 0);
    std::vector<std::uint8_t> aat_psi(sizes.psi, 0);
    const lib::AatOutput aat_out{.q = aat_q, .v = aat_v, .psi = aat_psi};
    std::vector<std::uint8_t> raw_out(lib::raw_cube_bytes(out_shape, out_format), 0U);
    const auto result = lib::decompress_cube(coding, out_format, stream, decoder_arena.memory(),
                                             decoded, aat_out, raw_out);
    const cc::Decoded expected = cc::decode(coding, stream);
    require(same_outcome(result, expected.result));
    if ((flags & 64U) != 0U) {
        require(lib::decompress_cube(coding, out_format, stream, decoder_arena.memory(), decoded,
                                     aat_out,
                                     std::span<std::uint8_t>(raw_out).first(raw_out.size() - 1U))
                    .error() == lib::Error::OutputOverflow);
    }
    if (!result) {
        return header + " decoder refuses: error " +
               std::to_string(static_cast<int>(result.error())) + "\n";
    }
    require(result->bytes == expected.result->bytes &&
            result->collections == expected.result->collections &&
            result->complete == expected.result->complete &&
            result->exact == expected.result->exact &&
            result->user_data == expected.result->user_data);
    require(decoded == expected.image && aat_q == expected.aat_q && aat_v == expected.aat_v &&
            aat_psi == expected.aat_psi);
    require(raw_out == model_raw(expected.image, out_shape, out_format));
    const bool exact_round_trip = coding.cube.transform != lib::SpectralTransform::Aat &&
                                  in.downshift == 0U && (options & 16U) == 0U && result->exact;
    if (exact_round_trip) {
        require(raw_out == raw);
    }
    return header + " collections " + std::to_string(done->collections) + " image " +
           std::to_string(done->bytes) + " bytes compared\n";
}

} // namespace adapters
} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_ADAPTERS_HPP
