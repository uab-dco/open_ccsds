// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The decompressor tool: the compressed image of CCSDS 122.1-B-1 to a raw cube file. A thin layer
// over ccsds122x1b1/ccsds122x1.hpp (the work is in tool_cube.hpp). The command line is described in
// --help (kHelp below) and in ccsds122x1b1/doc/tools.md. The standard specifies the compressor:
// this is derived from it.
//
// cppcheck stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <common/analyzer.hpp>

// GCC 14 -fanalyzer reports a use of an uninitialized value inside the concatenation of
// std::string (libstdc++), with no location in this code: a false positive.
COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-use-of-uninitialized-value")

#include "tool_cube.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tool122x1::CommandLine;
using tool122x1::fail;
using tool122x1::OptionSpec;

constexpr std::string_view kHelp =
    R"(usage: ccsds122x1b1_decompress --width NX --height NY --bands NZ --bit-depth N --transform T [options] INPUT OUTPUT

Decompresses the compressed image INPUT into the raw cube OUTPUT. The image does not carry the
parameters that the decoder is told (the Setup Metadata, when present, is checked against them), so
give the same cube and coding options as for ccsds122x1b1_compress: --width, --height, --bands,
--bit-depth, --signed, --transform, --transformed-bands, --upshift, --downshift,
--blocks-per-segment, --segments-per-collection, --word-bytes, --region-height, --float. What the
headers carry (Omega, the flips, Psi, Q and V, User-Defined Data) is read from them.

Files: as in ccsds122x1b1_compress, with the same --layout, --sample-bytes and --byte-order for
OUTPUT. For a lossy chain (--downshift above 0) the cube is the approximation of 3.2.2, clipped to
the bit depth. For the AAT, whose inverse the standard leaves to the user (4.6.3.4), OUTPUT is the
transformed cube (NX * NY * NTZ samples, signed, 25 bits for the integer DWT: --sample-bytes 4),
and the matrices, the vectors and Psi of every region go to the file --side-info.

  --side-info FILE          AAT: write Psi, V and Q of every region to FILE, as text
  --help                    this text

An image that is cut gives a degraded cube (the message "incomplete" or "not exact" on stderr), not
an error. The exit status is 0 on success, 1 when the decompression fails and 2 for a wrong command
line.
)";

[[nodiscard]] std::vector<OptionSpec> all_options() {
    std::vector<OptionSpec> specs(tool122x1::kCubeOptions.begin(), tool122x1::kCubeOptions.end());
    specs.insert(specs.end(), tool122x1::kDecoderOptions.begin(), tool122x1::kDecoderOptions.end());
    return specs;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(const tool122x1::CubeSetup &setup, const std::string &input_path,
                       const std::string &output_path) {
    std::vector<std::uint8_t> input;
    if (!tool122x1::read_file(input_path, input)) {
        return false;
    }
    const auto decoded = tool122x1::decompress_bytes(setup, input);
    if (!decoded) {
        // cppcheck-suppress knownConditionTrueFalse ; fail() is false on purpose: `return
        // fail(...)`
        return fail(tool122x1::join({input_path, ": ", decoded.error()}));
    }
    if (!decoded->summary.complete) {
        static_cast<void>(
            std::fprintf(stderr, "incomplete: %llu collections were read\n",
                         static_cast<unsigned long long>(decoded->summary.collections)));
    } else if (!decoded->summary.exact) {
        static_cast<void>(
            std::fprintf(stderr, "not exact: some bits of the coefficients are unknown\n"));
    }
    if (!setup.side_info_path.empty() && !decoded->side_info.empty()) {
        const std::span<const std::uint8_t> text(
            reinterpret_cast<const std::uint8_t *>(decoded->side_info.data()),
            decoded->side_info.size());
        if (!tool122x1::write_file(setup.side_info_path, text)) {
            return false;
        }
    }
    return tool122x1::write_file(output_path, decoded->raw);
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string_view> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    CommandLine line;
    if (!line.parse(arguments, all_options())) {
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
    tool122x1::CubeSetup setup;
    if (!tool122x1::read_cube_setup(line, setup, true)) {
        return 2;
    }
    return run(setup, line.positional()[0], line.positional()[1]) ? 0 : 1;
}

COMMON_ANALYZER_IGNORE_END
