// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: what the compressor and decompressor tools do, without the files: the command line of a
// cube is built from an input of format_cube.hpp, read by the code of the tools
// (main/tool_cube.hpp), the raw cube is made by a model of the layouts, compressed and decompressed
// through the tool functions, and compared with the library on the same cube. Input format:
// format_adapters.hpp (the prefix of this harness has its own flags).
//
// Properties:
//   - the tool accepts the options exactly when the library accepts the parameters and the sample
//     size; what it reads is the coding that the input stands for (every parameter, the layout,
//     the byte order, the default sample size);
//   - the compressed image of the tool is the library's, and the decompressor of the tool, given
//     the options without those of the headers, gives the raw cube of the library's decoding (the
//     input, for D = 0 and a lossless 2D coder), the same summary, and for the AAT the side
//     information as text;
//   - an option that does not exist, a width of 16, a missing --bands and an option given twice
//     are refused; a compressed image that is cut is decoded as the library decodes it.
//
// @req 3.2, 4, 5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
// cppcheck-suppress-file useStlAlgorithm
// (test code: a plain loop that reads like the text is kept instead of an STL algorithm)
#include <devtool/fuzz.hpp>

#include "../main/tool_cube.hpp"
#include "output_adapters.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace lib = ::ccsds122x1;
namespace ad = testing122x1::adapters;
namespace cc = testing122x1::cubecoder;
using testing122x1::require;

constexpr std::array<std::string_view, 3> kLayoutNames = {"bsq", "bip", "bil"};
constexpr std::array<std::string_view, 4> kTransformNames = {"identity", "iwt", "pot", "aat"};
constexpr std::array<unsigned, 4> kSizes = {1U, 2U, 4U, 3U};

using Arguments = std::vector<std::string>;

/// @param[in,out] args the arguments.
/// @param[in] name an option, without the dashes.
/// @param[in] value its value.
void add(Arguments &args, const std::string &name, std::uint64_t value) {
    args.push_back("--" + name);
    args.push_back(std::to_string(value));
}

/// @param[in] args arguments.
/// @param[in] specs the options of a tool.
/// @param[out] line the parsed command line.
/// @return whether the tool code accepts the command line (a message goes to stderr when not).
bool parse_line(const Arguments &args, std::span<const tool122x1::OptionSpec> specs,
                tool122x1::CommandLine &line) {
    const std::vector<std::string_view> views(args.begin(), args.end());
    return line.parse(views, specs);
}

/// @param[in] a parameters.
/// @param[in] b parameters.
/// @return whether every field is equal.
bool same_params(const lib::CubeParams &a, const lib::CubeParams &b) {
    return a.width == b.width && a.height == b.height && a.bands == b.bands &&
           a.transformed_bands == b.transformed_bands && a.bit_depth == b.bit_depth &&
           a.is_signed == b.is_signed && a.upshift == b.upshift && a.downshift == b.downshift &&
           a.transform == b.transform && a.blocks_per_segment == b.blocks_per_segment &&
           a.segments_per_collection == b.segments_per_collection && a.word_size == b.word_size &&
           a.region_height == b.region_height;
}

/// @param[in] coding a valid AAT coding for the decoder.
/// @param[in] decoded what the library decoded.
/// @return the side information as text, written independently of the tool.
std::string expected_side_info(const lib::CubeCoding &coding, const cc::Decoded &decoded) {
    const lib::CubeParams &p = coding.cube;
    std::string text;
    for (std::size_t r = 0; r < decoded.aat_psi.size(); ++r) {
        text += "region " + std::to_string(r) + " psi " + std::to_string(decoded.aat_psi[r]) + "\n";
        text += "v";
        for (std::size_t z = 0; z < p.bands; ++z) {
            text += " " + std::to_string(decoded.aat_v[(r * p.bands) + z]);
        }
        text += "\n";
        for (std::size_t k = 0; k < p.transformed_bands; ++k) {
            text += "q";
            for (std::size_t z = 0; z < p.bands; ++z) {
                text += " " + std::to_string(
                                  decoded.aat_q[(((r * p.transformed_bands) + k) * p.bands) + z]);
            }
            text += "\n";
        }
    }
    return text;
}

} // namespace

// The harness is one long list of properties, each next to what it checks.
// NOLINTNEXTLINE(readability-function-size)
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::adapters::Prefix prefix = inputfmt::adapters::parse_prefix(input);
    const std::vector<std::uint8_t> bytes = inputfmt::adapters::parse_rest(input);
    const cc::CubeInput in = inputfmt::cube::parse(bytes);
    if (in.layout_only || (in.transform == 3U && !inputfmt::cube::aat_within_range(in))) {
        return 0;
    }
    if (in.transform == 3U && in.psi > 31U) {
        return 0; // 32 is a Psi that the field cannot hold: the tool does not take it either
    }
    const unsigned options = bytes[23] & 16U; // the tools have the float DWT, not the other options
    const cc::AatArrays aat = cc::aat_arrays(in);
    const lib::CubeCoding want = cc::make_coding(in, options, aat);
    const lib::CubeParams &p = want.cube;
    const bool float_dwt = (options & 16U) != 0U;

    // The command line of the compressor.
    Arguments common;
    add(common, "width", p.width);
    add(common, "height", p.height);
    add(common, "bands", p.bands);
    add(common, "bit-depth", p.bit_depth);
    common.emplace_back("--transform");
    common.emplace_back(kTransformNames[in.transform]);
    add(common, "transformed-bands", p.transformed_bands);
    add(common, "upshift", p.upshift);
    add(common, "downshift", p.downshift);
    add(common, "blocks-per-segment", p.blocks_per_segment);
    add(common, "segments-per-collection", p.segments_per_collection);
    add(common, "word-bytes", p.word_size);
    add(common, "region-height", p.region_height);
    common.emplace_back("--layout");
    const bool layout_ok = prefix.layout < kLayoutNames.size();
    common.emplace_back(layout_ok ? kLayoutNames[prefix.layout] : "diagonal");
    common.emplace_back("--byte-order");
    common.emplace_back(prefix.big_endian ? "big" : "little");
    if (p.is_signed) {
        common.emplace_back("--signed");
    }
    if (float_dwt) {
        common.emplace_back("--float");
    }
    const bool explicit_size = (prefix.flags & 32U) != 0U || prefix.size_code == 3U;
    if (explicit_size) {
        add(common, "sample-bytes", kSizes[prefix.size_code]);
    }
    Arguments encoder = common;
    add(encoder, "omega", want.omega);
    encoder.emplace_back("--flip-mode");
    encoder.emplace_back(want.flip_mode == lib::FlipMode::Stable ? "stable" : "bypass");
    add(encoder, "psi", std::min(want.psi, 31U));
    add(encoder, "aat-share", want.aat.share);
    encoder.emplace_back("--setup");
    encoder.emplace_back(want.setup == lib::SetupMetadataPolicy::Never       ? "never"
                         : want.setup == lib::SetupMetadataPolicy::FirstOnly ? "first"
                                                                             : "always");
    add(encoder, "user-data", want.user_data);

    // Refusals of the command line.
    std::vector<tool122x1::OptionSpec> encoder_specs(tool122x1::kCubeOptions.begin(),
                                                     tool122x1::kCubeOptions.end());
    encoder_specs.insert(encoder_specs.end(), tool122x1::kEncoderOptions.begin(),
                         tool122x1::kEncoderOptions.end());
    std::vector<tool122x1::OptionSpec> decoder_specs(tool122x1::kCubeOptions.begin(),
                                                     tool122x1::kCubeOptions.end());
    decoder_specs.insert(decoder_specs.end(), tool122x1::kDecoderOptions.begin(),
                         tool122x1::kDecoderOptions.end());
    tool122x1::CommandLine refused;
    tool122x1::CubeSetup scratch;
    if ((prefix.flags & 1U) != 0U) {
        Arguments bad = encoder;
        bad.emplace_back("--unknown");
        require(!parse_line(bad, encoder_specs, refused));
        tool122x1::CommandLine other;
        require(!parse_line(encoder, decoder_specs, other)); // the options of the headers
    }
    if ((prefix.flags & 2U) != 0U) {
        Arguments bad = encoder;
        *(std::ranges::find(bad, "--width") + 1) = "16";
        tool122x1::CommandLine line;
        require(parse_line(bad, encoder_specs, line));
        require(!tool122x1::read_cube_setup(line, scratch, false));
    }
    if ((prefix.flags & 4U) != 0U) {
        Arguments bad;
        for (std::size_t i = 0; i < encoder.size(); ++i) {
            if (encoder[i] == "--bands") {
                ++i;
            } else {
                bad.push_back(encoder[i]);
            }
        }
        tool122x1::CommandLine line;
        require(parse_line(bad, encoder_specs, line));
        require(!tool122x1::read_cube_setup(line, scratch, false));
    }
    if ((prefix.flags & 8U) != 0U) {
        Arguments bad = encoder;
        add(bad, "width", p.width);
        require(!parse_line(bad, encoder_specs, refused));
    }

    // What the tool reads.
    tool122x1::CommandLine line;
    require(parse_line(encoder, encoder_specs, line));
    tool122x1::CubeSetup setup;
    const bool read = tool122x1::read_cube_setup(line, setup, false);
    const lib::SampleKind kind{.bit_depth = p.bit_depth, .is_signed = p.is_signed};
    const lib::RawFormat format{.layout = static_cast<lib::SampleLayout>(prefix.layout % 3U),
                                .sample_bytes = explicit_size
                                                    ? kSizes[prefix.size_code]
                                                    : lib::default_sample_bytes(kind.bit_depth),
                                .big_endian = prefix.big_endian};
    const bool decoder_valid = lib::validate_coding(want, true) == lib::Status::Ok;
    require(read ==
            (layout_ok && decoder_valid && lib::is_valid_raw_format(format, kind.bit_depth)));
    if (!read) {
        return 0;
    }
    require(same_params(setup.base.cube, p) && setup.base.band.integer_dwt == !float_dwt);
    require(setup.raw.layout == format.layout && setup.raw.sample_bytes == format.sample_bytes &&
            setup.raw.big_endian == format.big_endian);
    require(setup.base.setup == want.setup && setup.base.user_data == want.user_data);
    require(p.transform != lib::SpectralTransform::Pot ||
            (setup.base.omega == want.omega && setup.base.flip_mode == want.flip_mode));
    require(p.transform != lib::SpectralTransform::Aat ||
            (setup.base.psi == want.psi && setup.base.aat.share == want.aat.share));
    setup.aat_q = aat.q; // what finish_setup reads from the files
    setup.aat_v = aat.v;
    const bool encoder_valid = lib::validate_coding(setup.coding(), false) == lib::Status::Ok;
    require(encoder_valid == (lib::validate_coding(want, false) == lib::Status::Ok));
    if (!encoder_valid) {
        return 0;
    }

    // The cube, as the raw file of the tool.
    const std::vector<std::int32_t> volume = cc::int32_samples(in);
    for (const std::int32_t sample : volume) {
        if (!ad::fits_depth(sample, in.depth, in.is_signed())) {
            return 0;
        }
    }
    const lib::CubeShape shape{.width = p.width, .height = p.height, .bands = p.bands};
    const std::vector<std::uint8_t> raw = ad::model_raw(volume, shape, setup.raw);
    const auto compressed = tool122x1::compress_bytes(setup, raw);
    const cc::Encoded direct = cc::encode(setup.coding(), volume);
    require(compressed.has_value() == direct.result.has_value());
    if (!compressed) {
        return 0;
    }
    require(*compressed == direct.bytes);

    // The command line of the decompressor: the options of the headers are left out, the sample
    // size is the one that holds the decoded cube.
    Arguments decoder = common;
    if (p.transform == lib::SpectralTransform::Aat) {
        auto at = std::ranges::find(decoder, "--sample-bytes");
        if (at != decoder.end()) {
            *(at + 1) = "4";
        } // else the default for the transformed bands, checked below
    }
    tool122x1::CommandLine decoder_line;
    require(parse_line(decoder, decoder_specs, decoder_line));
    tool122x1::CubeSetup decoding;
    if (!tool122x1::read_cube_setup(decoder_line, decoding, true)) {
        require(explicit_size && prefix.size_code == 3U); // refused by the encoder too
        return 0;
    }
    require(same_params(decoding.base.cube, p));
    require(p.transform != lib::SpectralTransform::Aat || decoding.raw.sample_bytes == 4U);
    std::vector<std::uint8_t> stream = *compressed;
    if ((prefix.flags & 16U) != 0U) {
        stream.resize(stream.size() / 2U);
    }
    const auto decompressed = tool122x1::decompress_bytes(decoding, stream);
    const cc::Decoded expected = cc::decode(decoding.coding(), stream);
    require(decompressed.has_value() == expected.result.has_value());
    if (!decompressed) {
        return 0;
    }
    const lib::CubeShape out_shape{
        .width = p.width, .height = p.height, .bands = p.transformed_bands};
    require(decompressed->raw == ad::model_raw(expected.image, out_shape, decoding.raw));
    require(decompressed->summary.bytes == expected.result->bytes &&
            decompressed->summary.complete == expected.result->complete &&
            decompressed->summary.exact == expected.result->exact);
    require(decompressed->side_info.empty() == (p.transform != lib::SpectralTransform::Aat));
    if (p.transform == lib::SpectralTransform::Aat) {
        require(decompressed->side_info == expected_side_info(decoding.coding(), expected));
    } else if (p.downshift == 0U && !float_dwt && decompressed->summary.exact) {
        require(decompressed->raw == raw); // the tools are lossless for D = 0
    }
    return 0;
}
