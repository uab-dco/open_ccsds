// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The decompressor tool: a CCSDS 121.0-B-3 file (section 7) to the file of samples. A thin layer
// over ccsds121x0b3/ccsds121.hpp. The command line is described in --help (kHelp below) and in
// ccsds121x0b3/doc/tools.md. The standard specifies the compressor, so the decompressor is derived
// from it, and how the samples are held in the output file is a choice of this tool.
//
// cppcheck reports that `return fail(...)` always returns false, which is what fail() is for.
// cppcheck-suppress-file knownConditionTrueFalse
// It also stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "tool_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tool121::CommandLine;
using tool121::fail;
using tool121::OptionSpec;

constexpr std::string_view kHelp =
    R"(usage: ccsds121x0b3_decompress [options] INPUT OUTPUT

Decompresses the CCSDS 121.0-B-3 file INPUT into the samples of OUTPUT, laid out as
ccsds121x0b3_compress reads them: ceil(N/8) octets for each sample, in the order of --byte-order.
Everything that the decompressor needs is in the 12-byte header of the file (resolution, block
size, reference sample interval, the sets of code options, the sense, the preprocessor, the number
of samples, the output word size).

INPUT must be exactly one file: the header, the coded data sets and the zero fill bits to the end of
the file. Octets after the file are refused (files that follow one another can be cut apart by
size, which each header gives to a library user, but this tool takes one file). The padding of the
last block is not part of the output. The format has no check data: damaged data may be reported,
or may give wrong samples without notice.

Options
  --byte-order O  big or little [little]
  --help          this text

The exit status is 0 on success, 1 when the decompression fails, and then no OUTPUT is written,
and 2 for a wrong command line.
)";

constexpr std::array kOptions{OptionSpec{.name = "byte-order", .has_value = true}};

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(ccsds121::ByteOrder order, const std::string &input_path,
                       const std::string &output_path) {
    std::vector<std::uint8_t> input;
    if (!tool121::read_file(input_path, input)) {
        return false;
    }
    const auto header = ccsds121::parse_file_header(input);
    if (!header.has_value()) {
        return fail(input_path + ": " + tool121::describe(header.error()));
    }
    if (header->sample_count > ccsds121::max_decodable_samples(input.size())) {
        return fail(input_path + ": the header asks for more samples than the file can hold");
    }
    std::vector<std::int64_t> samples(static_cast<std::size_t>(header->sample_count));
    const auto file = ccsds121::decompress_file(input, samples);
    if (!file.has_value()) {
        return fail(input_path + ": " + tool121::describe(file.error()));
    }
    if (file->bytes != input.size()) {
        return fail(input_path + ": octets after the end of the file");
    }
    std::vector<std::uint8_t> output(samples.size() *
                                     ccsds121::sample_bytes(header->params.resolution));
    ccsds121::write_samples(samples, header->params.resolution, order, output);
    return tool121::write_file(output_path, output);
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
    ccsds121::ByteOrder order = ccsds121::ByteOrder::Little;
    if (const auto text = line.value("byte-order"); text.has_value()) {
        if (*text == "big") {
            order = ccsds121::ByteOrder::Big;
        } else if (*text != "little") {
            static_cast<void>(fail("option --byte-order: '" + *text + "' is not big or little"));
            return 2;
        }
    }
    return run(order, line.positional()[0], line.positional()[1]) ? 0 : 1;
}
