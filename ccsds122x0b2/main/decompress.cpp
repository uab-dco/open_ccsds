// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The decompressor tool: the segments of CCSDS 122.0-B-2 to a raw image file. A thin layer over
// ccsds122x0b2/ccsds122.hpp. The command line is described in --help (kHelp below) and in
// ccsds122x0b2/doc/tools.md. The standard specifies the compressor: this is derived from it, and
// the reconstruction of coefficients of which only some bits are known is informative (G120.1
// 4.4).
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

constexpr std::string_view kHelp =
    R"(usage: ccsds122x0b2_decompress --width W --height H --bit-depth R [options] INPUT OUTPUT

Decompresses the segments of INPUT into the raw image OUTPUT. The image is not described by the
stream (the width of the first header is checked, the height is not there), so it is given again.

Files: as in ccsds122x0b2_compress. The decompressor gives what the segments hold: a stream that is
cut, or segments that are cut by a byte limit, give a degraded image (and the message
"incomplete" or "not exact" on stderr), not an error.

Image: --width, --height, --bit-depth, --signed, --float, --sample-bytes, --byte-order as in
ccsds122x0b2_compress (the width, depth, sign and kind of DWT in a header must agree).
--width and --height are those of the coded image. When the stream says TransposeImg 1, OUTPUT is
its transpose (--width rows of --height samples) and a message on stderr says so.

  --reconstruction informative|truncated
                            how coefficients with unknown bits are reconstructed; informative is
                            the baseline of CCSDS 120.1-G-3 4.4, which is not part of the standard
                            [informative]
  --help                    this text

The exit status is 0 on success, 1 when the decompression fails and 2 for a wrong command line.
)";

constexpr std::array kOptions{OptionSpec{.name = "reconstruction", .has_value = true}};

// NOLINTBEGIN(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(const tool122::ImageSetup &setup, ccsds122::Reconstruction mode,
                       const std::string &input_path, const std::string &output_path) {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    std::vector<std::uint8_t> input;
    if (!tool122::read_file(input_path, input)) {
        return false;
    }
    ccsds122::FrameParams frame;
    frame.image = setup.image;
    const std::uint64_t blocks = ccsds122::image_geometry(frame.image).block_count;
    // Room for the largest segment that the image can have; the segments say their own size.
    frame.segment_blocks = static_cast<std::uint32_t>(std::clamp<std::uint64_t>(
        blocks, ccsds122::kMinSegmentBlocks, ccsds122::kMaxSegmentBlocks));
    tool122::ToolMemory memory(ccsds122::workspace_sizes(frame.image, frame.segment_blocks));
    std::vector<std::int32_t> image(std::size_t{frame.image.width} * frame.image.height);
    const auto summary = ccsds122::decompress_frame(frame, ccsds122::lossless_policy(1), input,
                                                    mode, memory.workspace(), image);
    if (!summary) {
        return fail(tool122::describe(summary.error()));
    }
    if (!summary->complete) {
        static_cast<void>(std::fprintf(stderr, "incomplete: %llu of %llu blocks were decoded\n",
                                       static_cast<unsigned long long>(summary->blocks),
                                       static_cast<unsigned long long>(blocks)));
    } else if (!summary->exact) {
        static_cast<void>(
            std::fprintf(stderr, "not exact: some bits of the coefficients are unknown\n"));
    }
    if (summary->transposed) {
        static_cast<void>(std::fprintf(stderr, "transposed: the output is %u columns by %u rows\n",
                                       static_cast<unsigned>(frame.image.height),
                                       static_cast<unsigned>(frame.image.width)));
    }
    std::vector<std::uint8_t> file(ccsds122::raw_file_bytes(frame.image, setup.raw));
    const auto written = ccsds122::write_raw_samples(image, frame.image, setup.raw, file);
    if (!written) {
        return fail(tool122::describe(written.error()));
    }
    return tool122::write_file(output_path, file);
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
    tool122::ImageSetup setup;
    ccsds122::Reconstruction mode = ccsds122::Reconstruction::Informative;
    if (const auto name = line.value("reconstruction")) {
        if (*name != "informative" && *name != "truncated") {
            static_cast<void>(fail("option --reconstruction is informative or truncated"));
            return 2;
        }
        mode = *name == "truncated" ? ccsds122::Reconstruction::Truncated
                                    : ccsds122::Reconstruction::Informative;
    }
    if (!tool122::read_image_setup(line, setup)) {
        return 2;
    }
    return run(setup, mode, line.positional()[0], line.positional()[1]) ? 0 : 1;
}

COMMON_ANALYZER_IGNORE_END
