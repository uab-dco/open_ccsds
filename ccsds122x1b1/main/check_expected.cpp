// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Compares the output that each harness defines for an input with the expected output, byte for
// byte: every file sample/out/<harness>/<path> belongs to the input sample/in/<harness>/<path>.
// The replay driver of devtool only checks the properties of the harnesses. Registered as the
// test ccsds122x1b1_expected (../CMakeLists.txt). Tool code: the STL is used freely.
//
// Usage: ccsds122x1b1_check_expected <sample dir>
// Exit status 0 when at least one file was compared and all were equal.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/output_aat.hpp"
#include "../fuzz/output_adapters.hpp"
#include "../fuzz/output_cube_coder.hpp"
#include "../fuzz/output_header.hpp"
#include "../fuzz/output_iwt.hpp"
#include "../fuzz/output_pairwise.hpp"
#include "../fuzz/output_params.hpp"
#include "../fuzz/output_pot_region.hpp"
#include "../fuzz/output_reference_selftest.hpp"
#include "../fuzz/output_rounding.hpp"
#include "../fuzz/output_shift.hpp"
#include "../fuzz/output_side.hpp"
#include "../fuzz/output_wide.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Output = std::string (*)(std::span<const std::uint8_t>);

struct Harness {
    std::string_view name;
    Output output;
};

constexpr std::array kHarnesses{
    Harness{.name = "fuzz_params", .output = &testing122x1::params_output},
    Harness{.name = "fuzz_wide", .output = &testing122x1::wide_output},
    Harness{.name = "fuzz_rounding", .output = &testing122x1::rounding_output},
    Harness{.name = "fuzz_shift", .output = &testing122x1::shift_output},
    Harness{.name = "fuzz_iwt", .output = &testing122x1::iwt_output},
    Harness{.name = "fuzz_pot_weights", .output = &testing122x1::weights_output},
    Harness{.name = "fuzz_pairwise", .output = &testing122x1::pairwise_output},
    Harness{.name = "fuzz_pot_train", .output = &testing122x1::train_output},
    Harness{.name = "fuzz_pot_plan", .output = &testing122x1::plan_output},
    Harness{.name = "fuzz_pot_region", .output = &testing122x1::region_output},
    Harness{.name = "fuzz_aat", .output = &testing122x1::aat_output},
    Harness{.name = "fuzz_collection_plan", .output = &testing122x1::plan_collections_output},
    Harness{.name = "fuzz_collection_header", .output = &testing122x1::header_output},
    Harness{.name = "fuzz_side_pot", .output = &testing122x1::side_pot_output},
    Harness{.name = "fuzz_side_aat", .output = &testing122x1::side_aat_output},
    Harness{.name = "fuzz_reference_selftest", .output = &testing122x1::reference_selftest_output},
    Harness{.name = "fuzz_cube_roundtrip",
            .output = &testing122x1::cubecoder::cube_roundtrip_output},
    Harness{.name = "fuzz_cube_decode", .output = &testing122x1::cubecoder::decode_first_output},
    Harness{.name = "fuzz_cube_pot_roundtrip",
            .output = &testing122x1::cubecoder::cube_pot_roundtrip_output},
    Harness{.name = "fuzz_adapters", .output = &testing122x1::adapters::adapters_output}};

/// @param[in] path a file.
/// @return its content, or nothing when it cannot be read.
std::optional<std::string> read_file(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

/// Says where two different texts first differ.
///
/// @param[in] expected one text.
/// @param[in] got the other.
void report_difference(const std::string &expected, const std::string &got) {
    std::size_t at = 0;
    while (at < expected.size() && at < got.size() && expected[at] == got[at]) {
        ++at;
    }
    std::size_t line = 1;
    std::size_t column = 1;
    for (std::size_t i = 0; i < at; ++i) {
        column = expected[i] == '\n' ? 1 : column + 1;
        line += expected[i] == '\n' ? 1U : 0U;
    }
    static_cast<void>(std::fprintf(
        stderr, "  first difference at line %zu, column %zu (expected %zu bytes, got %zu)\n", line,
        column, expected.size(), got.size()));
}

struct Tally {
    std::size_t compared = 0; ///< files compared
    std::size_t failed = 0;   ///< files that differ or cannot be read
};

/// @param[in] samples the sample directory.
/// @param[in] harness a harness that has expected outputs.
/// @param[in,out] tally the counts, to which those of this harness are added.
void check_harness(const std::filesystem::path &samples, const Harness &harness, Tally &tally) {
    const std::filesystem::path outputs = samples / "out" / harness.name;
    if (!std::filesystem::is_directory(outputs)) {
        return;
    }
    for (const auto &entry : std::filesystem::recursive_directory_iterator(outputs)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const std::filesystem::path relative = std::filesystem::relative(entry.path(), outputs);
        const std::optional<std::string> expected = read_file(entry.path());
        const std::optional<std::string> input =
            read_file(samples / "in" / harness.name / relative);
        ++tally.compared;
        if (!expected || !input) {
            static_cast<void>(std::fprintf(stderr, "%s: %s: cannot read the output or its input\n",
                                           std::string(harness.name).c_str(),
                                           relative.string().c_str()));
            ++tally.failed;
            continue;
        }
        const std::vector<std::uint8_t> bytes(input->begin(), input->end());
        const std::string got = harness.output(bytes);
        if (got != *expected) {
            static_cast<void>(std::fprintf(stderr, "%s: %s: the output differs\n",
                                           std::string(harness.name).c_str(),
                                           relative.string().c_str()));
            report_difference(*expected, got);
            ++tally.failed;
        }
    }
}

/// @param[in] samples the sample directory.
/// @return whether every directory of sample/out belongs to a known harness.
bool all_harnesses_known(const std::filesystem::path &samples) {
    bool known = true;
    for (const auto &entry : std::filesystem::directory_iterator(samples / "out")) {
        const std::string name = entry.path().filename().string();
        bool found = false;
        for (const Harness &harness : kHarnesses) {
            found = found || harness.name == name;
        }
        if (!found) {
            static_cast<void>(
                std::fprintf(stderr, "no harness for the outputs in %s\n", name.c_str()));
            known = false;
        }
    }
    return known;
}

} // namespace

int main(int argc, char **argv) {
    // No exceptions here (-fno-exceptions): a file system error ends the program, which is a
    // failure of the test as it should be.
    if (argc != 2 || !std::filesystem::is_directory(std::filesystem::path(argv[1]) / "out")) {
        static_cast<void>(
            std::fprintf(stderr, "usage: ccsds122x1b1_check_expected <sample dir>\n"));
        return 1;
    }
    const std::filesystem::path samples(argv[1]);
    Tally tally;
    const bool known = all_harnesses_known(samples);
    for (const Harness &harness : kHarnesses) {
        check_harness(samples, harness, tally);
    }
    static_cast<void>(
        std::printf("compared %zu expected outputs, %zu failed\n", tally.compared, tally.failed));
    return known && tally.compared != 0 && tally.failed == 0 ? 0 : 1;
}
