// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The compressor tool: a raw image file to the segments of CCSDS 122.0-B-2, one after the other. A
// thin layer over ccsds122x0b2/ccsds122.hpp. The command line is described in --help (kHelp
// below) and in ccsds122x0b2/doc/tools.md. The layout of the raw file and the way the parameters
// are chosen are not in the standard.
//
// cppcheck stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <common/analyzer.hpp>

// GCC 14 -fanalyzer reports a use of an uninitialized value inside the concatenation of
// std::string (libstdc++), with no location in this code: a false positive.
COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-use-of-uninitialized-value")

#include "frame_options.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tool122::CommandLine;
using tool122::fail;
using tool122::OptionSpec;
using tool122::read_number;

constexpr std::string_view kHelp =
    R"(usage: ccsds122x0b2_compress --width W --height H --bit-depth R [options] INPUT OUTPUT

Compresses the raw image INPUT into the segments of CCSDS 122.0-B-2 in OUTPUT. Defaults are in
brackets.

Files (neither layout is part of the standard)
  INPUT    W * H samples, row by row, each in 1, 2 or 4 bytes (little or big endian), unsigned or,
           with --signed, two's complement. Nothing else.
  OUTPUT   the coded segments one after the other: no header, no length, no check data. The
           decompressor needs the same --width, --height and --bit-depth.

Image
  --width W, --height H     17 to 1048576 columns, 17 or more rows (required)
  --bit-depth R             1 to 25 bits per pixel (27 or 28 with --float) (required)
  --signed                  the pixels are signed
  --float                   the 9/7 float DWT, not the integer one (not bit exact)
  --sample-bytes N          1, 2 or 4 bytes per sample in INPUT [1 up to 8 bits, 2 up to 16, else 4]
  --byte-order little|big   byte order of the samples [little]

Coding
  --segment-blocks S        blocks of 64 coefficients per segment, 16 to 1048576 [128]
  --word-bytes N            code word length in bytes, 1 to 8 [1]
  --heuristic-dc, --heuristic-ac
                            heuristic code option selection, DC or AC bit depths [optimum]
  --weights E0,...,E9       custom subband weights 2^E (each 0 to 3) of HH1 HL1 LH1 HH2 HL2 LH2
                            HH3 HL3 LH3 LL3 (integer DWT) [the standard weights]
  --repeat-header-parts     Parts 2 to 4 of the header in every segment [in the first; Part 3 also
                            in a last segment of fewer than S blocks]

Rate (default: lossless, no limit)
  --rate BYTES              every segment is cut or filled to BYTES, a multiple of the word length;
                            the last segment of an image whose height is not a multiple of 8 gets
                            its rows' share of BYTES, without Part 2
  --full-last-limit         with --rate: give that last segment the whole of BYTES too
  --bit-plane-stop P        stop after bit plane P (0 to 31) of every segment ...
  --stage-stop K            ... and stage K (1 to 4) of it [4]
  --help                    this text

The exit status is 0 on success, 1 when the compression fails and 2 for a wrong command line.
)";

constexpr std::array kOptions{
    OptionSpec{.name = "segment-blocks", .has_value = true},
    OptionSpec{.name = "word-bytes", .has_value = true},
    OptionSpec{.name = "heuristic-dc", .has_value = false},
    OptionSpec{.name = "heuristic-ac", .has_value = false},
    OptionSpec{.name = "weights", .has_value = true},
    OptionSpec{.name = "repeat-header-parts", .has_value = false},
    OptionSpec{.name = "rate", .has_value = true},
    OptionSpec{.name = "full-last-limit", .has_value = false},
    OptionSpec{.name = "bit-plane-stop", .has_value = true},
    OptionSpec{.name = "stage-stop", .has_value = true},
};

/// What the command line asks for.
struct Setup {
    tool122::ImageSetup image;
    ccsds122::FrameParams frame;
    ccsds122::UniformPolicy policy;
};

/// @param[in] text a comma separated list of ten exponents.
/// @param[out] weights the exponents.
/// @return whether it is such a list.
[[nodiscard]] bool read_weights(const std::string &text, ccsds122::SubbandWeights &weights) {
    std::size_t start = 0;
    for (std::size_t i = 0; i < weights.exponent.size(); ++i) {
        const std::size_t end = text.find(',', start);
        const std::string_view piece =
            std::string_view(text).substr(start, end == std::string::npos ? end : end - start);
        const auto value = tool122::parse_integer(piece, 0, ccsds122::kMaxWeightExponent);
        if (!value.has_value() || (i + 1 < weights.exponent.size() && end == std::string::npos) ||
            (i + 1 == weights.exponent.size() && end != std::string::npos)) {
            return false;
        }
        weights.exponent[i] = static_cast<std::uint8_t>(*value);
        start = end + 1;
    }
    return true;
}

[[nodiscard]] bool read_setup(const CommandLine &line, Setup &setup) {
    if (!tool122::read_image_setup(line, setup.image)) {
        return false;
    }
    ccsds122::FrameParams &frame = setup.frame;
    frame.image = setup.image.image;
    unsigned stop = 0;
    unsigned stage = 4;
    std::uint32_t rate = 0;
    if (!read_number(line, "segment-blocks", ccsds122::kMinSegmentBlocks,
                     ccsds122::kMaxSegmentBlocks, frame.segment_blocks) ||
        !read_number(line, "word-bytes", 1, ccsds122::kMaxCodeWordBytes, frame.code_word_bytes) ||
        !read_number(line, "rate", 1, ccsds122::kMaxSegByteLimit, rate) ||
        !read_number(line, "bit-plane-stop", 0, 31, stop) ||
        !read_number(line, "stage-stop", 1, 4, stage)) {
        return false;
    }
    frame.opt_dc_select = !line.value("heuristic-dc").has_value();
    frame.opt_ac_select = !line.value("heuristic-ac").has_value();
    if (const auto weights = line.value("weights")) {
        frame.custom_weights = true;
        if (!frame.image.integer_dwt || !read_weights(*weights, frame.weights)) {
            return fail("option --weights needs ten exponents 0 to 3 and the integer DWT");
        }
    }
    const unsigned word = frame.code_word_bytes;
    if (line.value("rate").has_value() &&
        (line.value("bit-plane-stop").has_value() || line.value("stage-stop").has_value())) {
        return fail("--rate and the stops cannot be given together");
    }
    setup.policy.policy = ccsds122::lossless_policy(word);
    if (line.value("rate").has_value()) {
        if (rate % word != 0U || rate < 24U) {
            return fail("option --rate must be a multiple of the word length, at least 24");
        }
        setup.policy.policy = ccsds122::fixed_rate_policy(word, rate);
    } else if (line.value("bit-plane-stop").has_value() || line.value("stage-stop").has_value()) {
        setup.policy.policy = ccsds122::quality_policy(word, stop, stage - 1U);
    }
    setup.frame.repeat_header_parts = line.value("repeat-header-parts").has_value();
    setup.frame.adjust_last_byte_limit = !line.value("full-last-limit").has_value();
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(const Setup &setup, const std::string &input_path,
                       const std::string &output_path) {
    std::vector<std::uint8_t> file;
    if (!tool122::read_file(input_path, file)) {
        return false;
    }
    const ccsds122::ImageParams &image = setup.frame.image;
    std::vector<std::int32_t> pixels(std::size_t{image.width} * image.height);
    const auto read = ccsds122::read_raw_samples(file, image, setup.image.raw, pixels);
    if (!read) {
        return fail(tool122::join({input_path, ": ", tool122::describe(read.error())}));
    }
    tool122::ToolMemory memory(ccsds122::workspace_sizes(image, setup.frame.segment_blocks));
    const std::uint64_t count = ccsds122::segment_count(ccsds122::image_geometry(image).block_count,
                                                        setup.frame.segment_blocks);
    std::vector<ccsds122::SegmentInfo> table(static_cast<std::size_t>(count));
    // The output cannot be larger than 4 bytes per coefficient plus the headers of every segment.
    std::vector<std::uint8_t> output(std::size_t{4} * pixels.size() + std::size_t{64} * 1024U +
                                     static_cast<std::size_t>(count) * std::size_t{64});
    const auto coded = ccsds122::compress_frame(setup.frame, pixels, setup.policy,
                                                memory.workspace(), output, table);
    if (!coded) {
        return fail(tool122::describe(coded.error()));
    }
    return tool122::write_file(output_path,
                               std::span<const std::uint8_t>(output).first(coded->bytes));
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string_view> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    CommandLine line;
    std::vector<OptionSpec> specs(tool122::kImageOptions.begin(), tool122::kImageOptions.end());
    specs.insert(specs.end(), kOptions.begin(), kOptions.end());
    if (!line.parse(arguments, specs)) {
        return 2;
    }
    if (line.help()) {
        static_cast<void>(std::fwrite(kHelp.data(), 1, kHelp.size(), stdout));
        return 0;
    }
    if (line.positional().size() != 2U) {
        static_cast<void>(fail("an input and an output file are required; see --help"));
        return 2;
    }
    Setup setup;
    if (!read_setup(line, setup)) {
        return 2;
    }
    return run(setup, line.positional()[0], line.positional()[1]) ? 0 : 1;
}

COMMON_ANALYZER_IGNORE_END
