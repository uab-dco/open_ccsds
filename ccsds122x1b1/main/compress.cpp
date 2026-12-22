// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The compressor tool: a raw cube file to the compressed image of CCSDS 122.1-B-1 (the spectral
// transform, then the 2D coder of 122.0-B-2 on every band). A thin layer over
// ccsds122x1b1/ccsds122x1.hpp (the work is in tool_cube.hpp). The command line is described in
// --help (kHelp below) and in ccsds122x1b1/doc/tools.md. The layout of the raw file and the way
// the parameters are chosen are not in the standard.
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
    R"(usage: ccsds122x1b1_compress --width NX --height NY --bands NZ --bit-depth N --transform T [options] INPUT OUTPUT

Compresses the raw cube INPUT into the compressed image of CCSDS 122.1-B-1 in OUTPUT. Defaults are
in brackets.

Files (neither is described by the standard)
  INPUT    NX * NY * NZ samples and nothing else, each in 1, 2 or 4 bytes (little or big endian),
           unsigned or, with --signed, two's complement, in the order --layout says.
  OUTPUT   the compressed image: the collections of 5.2.1, one after the other.
           The decompressor needs the same sizes and coding options (see --help of it).

Cube
  --width NX, --height NY   17 to 65536 columns, 17 or more lines (required)
  --bands NZ                1 to 65536 (required)
  --bit-depth N             1 to 16 bits per sample (required)
  --signed                  the samples are signed
  --layout bsq|bip|bil      order of the samples in INPUT [bsq]
  --sample-bytes B          1, 2 or 4 bytes per sample [1 up to 8 bits, 2 up to 16]
  --byte-order little|big   byte order of the samples [little]

Transform
  --transform T             identity, iwt, pot or aat (required)
  --upshift U, --downshift D   0 to 15, U - D at most 5 [0, 0]
  --transformed-bands NTZ   output bands of the AAT, 1 to NZ [NZ]
  --region-height F         POT and AAT: 1, 2, 4, 8, 16 or 32 (required for them)
  --omega W                 POT: 9 to 16 [9]
  --flip-mode bypass|stable POT [bypass]
  --psi P                   AAT: scaling factor, 0 to 31 [0]
  --aat-q FILE, --aat-v FILE   AAT: the matrices Q and the vectors V, text files of integers
                            (required for the AAT): for each group of regions, NTZ rows of NZ
                            elements of Q, and NZ elements of V, in the order of 4.6.3.2
  --aat-share S             AAT: regions 2^S in a row use the same Q and V, 0 to 31 [0]

Coding
  --blocks-per-segment S    S', 16 to 1048576 [the smallest whole number of block rows that is 16
                            or more: a multiple of ceil(NX / 8)]
  --segments-per-collection R   R, 1 to 65536 [the smallest that makes the whole cube one collection
                            and satisfies 5.2.2.3]
  --word-bytes W            the output word size in bytes, 1 to 8 [1]
  --float                   the 9/7 float DWT in the 2D coder, not the integer one
  --setup never|first|always   which collections carry the Setup Metadata [always]
  --user-data N             the User-Defined Data field of every header, 0 to 255 [0]
  --help                    this text

Every segment is coded without loss (no byte limit, no stop). The exit status is 0 on success, 1
when the compression fails and 2 for a wrong command line.
)";

[[nodiscard]] std::vector<OptionSpec> all_options() {
    std::vector<OptionSpec> specs(tool122x1::kCubeOptions.begin(), tool122x1::kCubeOptions.end());
    specs.insert(specs.end(), tool122x1::kEncoderOptions.begin(), tool122x1::kEncoderOptions.end());
    return specs;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(const tool122x1::CubeSetup &setup, const std::string &input_path,
                       const std::string &output_path) {
    std::vector<std::uint8_t> raw;
    if (!tool122x1::read_file(input_path, raw)) {
        return false;
    }
    const auto coded = tool122x1::compress_bytes(setup, raw);
    if (!coded) {
        // cppcheck-suppress knownConditionTrueFalse ; fail() is false on purpose: `return
        // fail(...)`
        return fail(tool122x1::join({input_path, ": ", coded.error()}));
    }
    return tool122x1::write_file(output_path, *coded);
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
    if (!tool122x1::read_cube_setup(line, setup, false) || !tool122x1::finish_setup(setup)) {
        return 2;
    }
    return run(setup, line.positional()[0], line.positional()[1]) ? 0 : 1;
}

COMMON_ANALYZER_IGNORE_END
