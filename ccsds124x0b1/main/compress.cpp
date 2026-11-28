// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The compressor tool: a file of input vectors to a file of CCSDS 124.0-B-1 output vectors. A
// thin layer over ccsds124x0b1/ccsds124.hpp. The command line is described in --help (kHelp
// below) and in ccsds124x0b1/doc/tools.md. The layouts of both files and the way the parameters
// are chosen are not in the standard.
//
// cppcheck reports that `return fail(...)` always returns false, which is what fail() is for.
// cppcheck-suppress-file knownConditionTrueFalse
// It also stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "schedule.hpp"
#include "tool_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tool124::CommandLine;
using tool124::fail;
using tool124::OptionSpec;
using tool124::read_number;

constexpr std::string_view kHelp =
    R"(usage: ccsds124x0b1_compress --length F [options] INPUT OUTPUT

Compresses the input vectors of INPUT, each of F bits, into the CCSDS 124.0-B-1 output vectors
of OUTPUT. Defaults are in brackets.

Files (neither layout is part of the standard)
  INPUT    the vectors one after another, each in ceil(F/8) octets: bit F-1 first, in the most
           significant bit of the first octet, and zero fill bits after bit 0. Nothing else.
  OUTPUT   the output vectors one after another, each followed by zero bits up to a whole octet.
           There are no lengths, markers or check data.

Options
  --length F                  the input vector length in bits, 1 to 65535 (required)
  --robustness R              minimum required effective robustness level, 0 to 7, the same
                              for every vector [0]
  --new-mask-period N         the new mask flag is 1 at t = N, 2N, ... [0: never]
  --send-mask-period N        the send mask flag is 1 at t = N, 2N, ... [0: no such period]
  --uncompressed-period N     the uncompressed flag is 1 at t = N, 2N, ... [0: no such period]
  --initial-mask FILE         the initial mask, one vector laid out as in INPUT [all zeros]
  --help                      this text

t counts the input vectors from 0. For t <= R the send mask and uncompressed flags are 1, as the
standard requires, whatever their periods say.

The exit status is 0 on success, 1 when the compression fails and 2 for a wrong command line.
)";

constexpr std::array kOptions{OptionSpec{.name = "length", .has_value = true},
                              OptionSpec{.name = "robustness", .has_value = true},
                              OptionSpec{.name = "new-mask-period", .has_value = true},
                              OptionSpec{.name = "send-mask-period", .has_value = true},
                              OptionSpec{.name = "uncompressed-period", .has_value = true},
                              OptionSpec{.name = "initial-mask", .has_value = true}};

/// What the command line asks for.
struct Setup {
    std::uint32_t length = 0U; ///< F
    tool124::Schedule schedule;
    std::optional<std::string> initial_mask; ///< a file
};

[[nodiscard]] bool read_setup(const CommandLine &line, Setup &setup) {
    constexpr std::int64_t kAnyPeriod = std::numeric_limits<std::int64_t>::max();
    if (!line.value("length").has_value()) {
        return fail("option --length is required");
    }
    setup.initial_mask = line.value("initial-mask");
    return read_number(line, "length", ccsds124::kMinVectorLength, ccsds124::kMaxVectorLength,
                       setup.length) &&
           read_number(line, "robustness", 0, ccsds124::kMaxRobustness,
                       setup.schedule.robustness) &&
           read_number(line, "new-mask-period", 0, kAnyPeriod, setup.schedule.new_mask_period) &&
           read_number(line, "send-mask-period", 0, kAnyPeriod, setup.schedule.send_mask_period) &&
           read_number(line, "uncompressed-period", 0, kAnyPeriod,
                       setup.schedule.uncompressed_period);
}

/// Starts the compressor, with the initial mask of the file or all zeros.
[[nodiscard]] bool start(const Setup &setup, ccsds124::Compressor &compressor,
                         std::vector<std::uint32_t> &memory) {
    std::vector<std::uint8_t> mask(ccsds124::vector_bytes(setup.length), 0U);
    if (setup.initial_mask.has_value() && !tool124::read_file(*setup.initial_mask, mask)) {
        return false;
    }
    memory.resize(ccsds124::compressor_memory_words(setup.length));
    const auto started = compressor.init(setup.length, mask, memory);
    if (!started.has_value()) {
        return fail("initial mask: " + tool124::describe(started.error()));
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
[[nodiscard]] bool run(const Setup &setup, const std::string &input_path,
                       const std::string &output_path) {
    std::vector<std::uint8_t> input;
    ccsds124::Compressor compressor;
    std::vector<std::uint32_t> memory;
    if (!tool124::read_file(input_path, input) || !start(setup, compressor, memory)) {
        return false;
    }
    const std::size_t size = ccsds124::vector_bytes(setup.length);
    if (input.size() % size != 0U) {
        return fail(input_path + " is not a whole number of vectors of " + std::to_string(size) +
                    " octets");
    }
    std::vector<std::uint8_t> packet(ccsds124::max_packet_bytes(setup.length));
    std::vector<std::uint8_t> output;
    for (std::size_t t = 0; t < input.size() / size; ++t) {
        const auto made = compressor.compress(tool124::schedule_params(setup.schedule, t),
                                              std::span(input).subspan(t * size, size), packet);
        if (!made.has_value()) {
            return fail("input vector " + std::to_string(t) + ": " +
                        tool124::describe(made.error()));
        }
        output.insert(output.end(), packet.begin(),
                      packet.begin() + static_cast<std::ptrdiff_t>((*made).bytes));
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
    Setup setup;
    if (!read_setup(line, setup)) {
        return 2;
    }
    return run(setup, line.positional()[0], line.positional()[1]) ? 0 : 1;
}
