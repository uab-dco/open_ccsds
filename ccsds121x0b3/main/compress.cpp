// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The compressor tool: a file of samples to a CCSDS 121.0-B-3 file (section 7: the 12-byte header,
// the coded data sets and the fill). A thin layer over ccsds121x0b3/ccsds121.hpp. The command line
// is described in --help (kHelp below) and in ccsds121x0b3/doc/tools.md. How the samples are held
// in the input file (ceil(n/8) octets each, either byte order) and the defaults of the options are
// not in the standard.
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
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tool121::CommandLine;
using tool121::fail;
using tool121::OptionSpec;
using tool121::read_number;

constexpr std::string_view kHelp =
    R"(usage: ccsds121x0b3_compress --resolution N [options] INPUT OUTPUT

Compresses the samples of INPUT into the file format of CCSDS 121.0-B-3 (section 7) in OUTPUT.
Defaults are in brackets.

Files
  INPUT    the samples one after another, each in ceil(N/8) octets, in the byte order of
           --byte-order. An unsigned sample is its value; a signed sample is its two's complement
           in the whole octets. A value outside the range of N bits is refused. There must be
           at least one sample (the file header holds the number of samples minus one).
  OUTPUT   the 12-byte header, the coded data sets and zero fill bits up to a multiple of B octets
           (the size of the whole file is a multiple of B).

Options
  --resolution N         bits per sample, 1 to 32 (required)
  --block-size J         samples per block: 8, 16, 32 or 64 [16]
  --reference-interval R blocks per reference sample interval, 1 to 4096 [64]
  --sense S              unsigned or signed [unsigned]
  --preprocessor P       absent, bypass or unit-delay [unit-delay]; absent needs unsigned samples
  --restricted           use the Restricted set of code options [the Basic set]
  --word-size B          the Output Word Size in octets, 1 to 8 [1]
  --byte-order O         big or little [little]
  --help                 this text

The exit status is 0 on success, 1 when the compression fails, and then no OUTPUT is written, and 2
for a wrong command line.
)";

constexpr std::array kOptions{OptionSpec{.name = "resolution", .has_value = true},
                              OptionSpec{.name = "block-size", .has_value = true},
                              OptionSpec{.name = "reference-interval", .has_value = true},
                              OptionSpec{.name = "sense", .has_value = true},
                              OptionSpec{.name = "preprocessor", .has_value = true},
                              OptionSpec{.name = "restricted", .has_value = false},
                              OptionSpec{.name = "word-size", .has_value = true},
                              OptionSpec{.name = "byte-order", .has_value = true}};

/// What the command line asks for.
struct Setup {
    ccsds121::Params params;
    std::uint32_t word_size = 1U;
    ccsds121::ByteOrder order = ccsds121::ByteOrder::Little;
};

/// @param[in] line the command line.
/// @param[in] name the option.
/// @param[in] words the accepted words and the values they stand for.
/// @param[in,out] target the variable; kept when the option is not given.
/// @return whether the option is absent or one of the words.
template <typename T, std::size_t N>
[[nodiscard]] bool read_word(const CommandLine &line, const std::string &name,
                             const std::array<std::pair<std::string_view, T>, N> &words,
                             T &target) {
    const std::optional<std::string> text = line.value(name);
    if (!text.has_value()) {
        return true;
    }
    for (const auto &[word, value] : words) {
        if (*text == word) {
            target = value;
            return true;
        }
    }
    return fail("option --" + name + ": '" + *text + "' is not one of the accepted words");
}

[[nodiscard]] bool read_setup(const CommandLine &line, Setup &setup) {
    using ccsds121::PreprocessorMode;
    using ccsds121::Sense;
    if (!line.value("resolution").has_value()) {
        return fail("option --resolution is required");
    }
    setup.params.block_size = 16U;
    setup.params.reference_interval = 64U;
    constexpr std::array<std::pair<std::string_view, Sense>, 2> senses{
        {{"unsigned", Sense::Unsigned}, {"signed", Sense::Signed}}};
    constexpr std::array<std::pair<std::string_view, PreprocessorMode>, 3> modes{
        {{"absent", PreprocessorMode::Absent},
         {"bypass", PreprocessorMode::Bypass},
         {"unit-delay", PreprocessorMode::UnitDelay}}};
    constexpr std::array<std::pair<std::string_view, ccsds121::ByteOrder>, 2> orders{
        {{"big", ccsds121::ByteOrder::Big}, {"little", ccsds121::ByteOrder::Little}}};
    setup.params.restricted = line.value("restricted").has_value();
    if (!read_number(line, "resolution", ccsds121::kMinResolution, ccsds121::kMaxResolution,
                     setup.params.resolution) ||
        !read_number(line, "block-size", ccsds121::kMinBlockSize, ccsds121::kMaxBlockSize,
                     setup.params.block_size) ||
        !read_number(line, "reference-interval", ccsds121::kMinReferenceInterval,
                     ccsds121::kMaxReferenceInterval, setup.params.reference_interval) ||
        !read_number(line, "word-size", ccsds121::kMinWordSize, ccsds121::kMaxWordSize,
                     setup.word_size) ||
        !read_word(line, "sense", senses, setup.params.sense) ||
        !read_word(line, "preprocessor", modes, setup.params.preprocessor) ||
        !read_word(line, "byte-order", orders, setup.order)) {
        return false;
    }
    if (ccsds121::validate_params(setup.params) != ccsds121::Status::Ok) {
        return fail("the block size must be 8, 16, 32 or 64, and an absent preprocessor needs "
                    "unsigned samples");
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(const Setup &setup, const std::string &input_path,
                       const std::string &output_path) {
    std::vector<std::uint8_t> input;
    if (!tool121::read_file(input_path, input)) {
        return false;
    }
    const std::size_t width = ccsds121::sample_bytes(setup.params.resolution);
    if (input.size() % width != 0U || input.empty()) {
        return fail(input_path + " is not a whole number of samples of " + std::to_string(width) +
                    " octets, or it is empty");
    }
    std::vector<std::int64_t> samples(input.size() / width);
    const auto read = ccsds121::read_samples(input, setup.params.resolution, setup.params.sense,
                                             setup.order, samples);
    if (!read.has_value()) {
        return fail(input_path + ": " + tool121::describe(read.error()));
    }
    std::vector<std::uint8_t> output(
        ccsds121::max_file_bytes(setup.params, samples.size(), setup.word_size));
    const auto size = ccsds121::compress_file(setup.params, setup.word_size, samples, output);
    if (!size.has_value()) {
        return fail(tool121::describe(size.error()));
    }
    return tool121::write_file(output_path, std::span(output).first(*size));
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
    Setup setup;
    if (!read_setup(line, setup)) {
        return 2;
    }
    return run(setup, line.positional()[0], line.positional()[1]) ? 0 : 1;
}
