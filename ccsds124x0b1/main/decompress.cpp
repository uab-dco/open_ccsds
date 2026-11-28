// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The decompressor tool: a file of CCSDS 124.0-B-1 output vectors to the file of input vectors.
// A thin layer over ccsds124x0b1/framing.hpp. The command line is described in --help (kHelp
// below) and in ccsds124x0b1/doc/tools.md. The standard specifies the compressor, so the
// decompressor is derived from it, and the layouts of both files are choices of the tools.
//
// cppcheck reports that `return fail(...)` always returns false, which is what fail() is for.
// cppcheck-suppress-file knownConditionTrueFalse
// It also stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "tool_support.hpp"

#include <ccsds124x0b1/framing.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tool124::CommandLine;
using tool124::fail;
using tool124::OptionSpec;

constexpr std::string_view kHelp =
    R"(usage: ccsds124x0b1_decompress [options] INPUT OUTPUT

Decompresses the CCSDS 124.0-B-1 output vectors of INPUT into the input vectors of OUTPUT, laid
out as ccsds124x0b1_compress reads them.

INPUT must be a whole compressed stream as ccsds124x0b1_compress writes it: from the first
output vector on, one after another, each followed by zero bits up to a whole octet, with
nothing lost. It has no lengths: only the decompressor finds where an output vector ends. So a
stream with a missing or damaged part cannot be followed, and one that was cut between two
output vectors cannot be told from a shorter one. The format has no check data: damaged data may
be reported, or may give wrong vectors without notice.

Options
  --length F    the input vector length in bits, 1 to 65535 [read from the stream]; a stream of
                another length is refused
  --help        this text

The exit status is 0 on success, 1 when the decompression fails, and then no OUTPUT is written,
and 2 for a wrong command line.
)";

constexpr std::array kOptions{OptionSpec{.name = "length", .has_value = true}};

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(std::uint32_t length, const std::string &input_path,
                       const std::string &output_path) {
    std::vector<std::uint8_t> input;
    if (!tool124::read_file(input_path, input)) {
        return false;
    }
    std::vector<std::uint32_t> memory(
        ccsds124::decompressor_memory_words(length != 0U ? length : ccsds124::kMaxVectorLength));
    ccsds124::Decompressor decompressor;
    const auto started = decompressor.init(memory, length);
    if (!started.has_value()) {
        return fail(tool124::describe(started.error()));
    }
    std::vector<std::uint8_t> vector(decompressor.output_bytes());
    std::vector<std::uint8_t> output;
    ccsds124::FramedReader reader(input);
    for (std::size_t t = 0; !reader.at_end(); ++t) {
        const std::size_t at = reader.position();
        const auto result = reader.next(decompressor, vector);
        if (!result.has_value()) {
            return fail("output vector " + std::to_string(t) + ", at octet " + std::to_string(at) +
                        ": " + tool124::describe(result.error()));
        }
        const auto size =
            static_cast<std::ptrdiff_t>(ccsds124::vector_bytes(decompressor.vector_length()));
        output.insert(output.end(), vector.begin(), vector.begin() + size);
    }
    return tool124::write_file(output_path, output);
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string_view> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    CommandLine line;
    if (!line.parse(arguments, kOptions)) {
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
    std::uint32_t length = 0U;
    if (!tool124::read_number(line, "length", ccsds124::kMinVectorLength,
                              ccsds124::kMaxVectorLength, length)) {
        return 2;
    }
    return run(length, line.positional()[0], line.positional()[1]) ? 0 : 1;
}
