// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the library layer: cases of fuzz_adapters (the bit streams and the layout of
// samples in octets) and fuzz_tools_roundtrip (what the tools do), built with their input formats.
// None has an expected output: the harnesses compare the library with models written one bit at a
// time. The octets of the layout cases are written here by a small function of this generator,
// which the harness checks against its own model.
//
// Usage: ccsds121x0b3_gen_library_samples <sample dir> <inventory file>
// for the repository: ccsds121x0b3/sample ccsds121x0b3/doc/vectors-library.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_adapters.hpp"
#include "../fuzz/format_tools_roundtrip.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using ccsds121::Params;
using ccsds121::PreprocessorMode;
using ccsds121::Sense;
using Mode = PreprocessorMode;
using Samples = std::vector<std::int64_t>;
using Bytes = std::vector<std::uint8_t>;

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): n, J and r, as everywhere
Params params_of(std::uint32_t n, std::uint32_t j, std::uint32_t r, Sense sense, Mode mode,
                 bool restricted = false) {
    Params p;
    p.resolution = n;
    p.block_size = j;
    p.reference_interval = r;
    p.sense = sense;
    p.preprocessor = mode;
    p.restricted = restricted;
    return p;
}

/// @param[in] bits 0 to 62.
/// @return 2^bits.
std::int64_t power_of_two(unsigned bits) {
    return static_cast<std::int64_t>(std::uint64_t{1} << bits);
}

/// @param[in] values samples of n bits in the range of the sense.
/// @param[in] n the resolution.
/// @param[in] big_endian the order of the octets.
/// @return the octets of the layout: ceil(n / 8) for each sample, two's complement.
Bytes octets_of(const Samples &values, std::uint32_t n, bool big_endian) {
    const std::size_t width = (n + 7U) / 8U;
    Bytes out;
    for (const std::int64_t x : values) {
        const auto pattern = static_cast<std::uint64_t>(x);
        for (std::size_t j = 0; j < width; ++j) {
            const std::size_t at = big_endian ? width - 1U - j : j;
            out.push_back(static_cast<std::uint8_t>(pattern >> (8U * at)));
        }
    }
    return out;
}

void add_adapter_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_adapters";
    // Writes of every width into buffers around a byte boundary, and the same bytes read.
    Bytes ops;
    for (unsigned count = 0; count <= 32U; ++count) {
        const std::uint64_t value = 0x9E3779B97F4A7C15ULL >> (count + 3U);
        ops.insert(ops.end(),
                   {static_cast<std::uint8_t>(count), static_cast<std::uint8_t>(value >> 24U),
                    static_cast<std::uint8_t>(value >> 16U), static_cast<std::uint8_t>(value >> 8U),
                    static_cast<std::uint8_t>(value)});
    }
    Bytes reads;
    for (unsigned count = 0; count <= 32U; ++count) {
        reads.push_back(static_cast<std::uint8_t>(count));
        reads.push_back(static_cast<std::uint8_t>(0x80U | count));
    }
    Bytes stream;
    for (unsigned i = 0; i < 160U; ++i) {
        stream.push_back(static_cast<std::uint8_t>(i * 37U + 11U));
    }
    for (const std::size_t capacity : {0U, 1U, 7U, 8U, 9U, 64U, 200U, 599U}) {
        const Bytes write_ops(ops.begin(), ops.begin() + static_cast<std::ptrdiff_t>(5U * 33U));
        cases.add(harness, "streams", "sink with a buffer of " + gen::num(capacity) + " bytes",
                  inputfmt::adapters::build(capacity, 8, false, false, write_ops, stream));
    }
    cases.add(harness, "streams", "source: every width, peeking and skipping, then past the end",
              inputfmt::adapters::build(10, 8, false, false, reads,
                                        Bytes(stream.begin(), stream.begin() + 100)));
    // The layout: in-range samples, then a sample outside the range, for each resolution.
    for (const std::uint32_t n : {1U, 2U, 7U, 8U, 9U, 12U, 16U, 17U, 24U, 31U, 32U}) {
        for (const bool is_signed : {false, true}) {
            for (const bool big : {false, true}) {
                const std::int64_t low = is_signed ? -(power_of_two(n - 1U)) : 0;
                const std::int64_t high =
                    is_signed ? (power_of_two(n - 1U)) - 1 : power_of_two(n) - 1;
                const Samples inside{low, low + 1, 0, high - 1, high, high / 2, low / 2, 1};
                const std::string what = "n = " + gen::num(n) +
                                         (is_signed ? ", signed" : ", unsigned") +
                                         (big ? ", big endian" : ", little endian");
                cases.add(
                    harness, "layout", what + ": the extremes, in range",
                    inputfmt::adapters::build(0, n, is_signed, big, {}, octets_of(inside, n, big)));
                // One sample above the range, and one below it: refused, unless that is the whole
                // range of the octets (n a multiple of 8 and signed, or n = 8 unsigned...).
                Samples outside = inside;
                outside[3] = high + 1;
                cases.add(harness, "layout", what + ": one sample above the range",
                          inputfmt::adapters::build(0, n, is_signed, big, {},
                                                    octets_of(outside, n, big)));
                outside[3] = low - 1;
                if (is_signed || n < 32U) {
                    cases.add(harness, "layout", what + ": one sample below the range",
                              inputfmt::adapters::build(0, n, is_signed, big, {},
                                                        octets_of(outside, n, big)));
                }
            }
        }
    }
}

void add_tool_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_tools_roundtrip";
    struct Row {
        std::uint32_t n, j, r;
        Sense sense;
        Mode mode;
        bool restricted;
        bool big;
        std::uint32_t word;
        std::size_t count;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows in the order of the struct
    const std::vector<Row> rows{
        {8, 16, 64, Sense::Unsigned, Mode::UnitDelay, false, false, 1, 300},
        {1, 8, 3, Sense::Unsigned, Mode::UnitDelay, false, true, 2, 100},
        {2, 8, 1, Sense::Unsigned, Mode::Absent, true, false, 3, 100},
        {4, 32, 2, Sense::Signed, Mode::Bypass, true, true, 4, 200},
        {9, 64, 300, Sense::Signed, Mode::UnitDelay, false, false, 5, 400},
        {12, 8, 70, Sense::Unsigned, Mode::UnitDelay, true, true, 6, 150},
        {16, 16, 1, Sense::Signed, Mode::UnitDelay, false, false, 7, 100},
        {17, 32, 5, Sense::Unsigned, Mode::Absent, false, true, 8, 100},
        {24, 8, 4096, Sense::Signed, Mode::Bypass, false, false, 1, 100},
        {32, 64, 4096, Sense::Signed, Mode::UnitDelay, false, true, 8, 130},
        {32, 8, 2, Sense::Unsigned, Mode::Absent, false, false, 3, 64},
        {5, 16, 64, Sense::Unsigned, Mode::UnitDelay, false, false, 1, 1},
    };
    // NOLINTEND(modernize-use-designated-initializers)
    std::uint64_t seed = 4242U;
    for (const Row &row : rows) {
        const Params p = params_of(row.n, row.j, row.r, row.sense, row.mode, row.restricted);
        const std::int64_t low = row.sense == Sense::Signed ? -(power_of_two(row.n - 1U)) : 0;
        const std::int64_t size = power_of_two(row.n);
        Samples x;
        for (std::size_t i = 0; i < row.count; ++i) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            const bool extreme = (seed >> 50U) % 7U == 0U;
            const std::int64_t at =
                extreme
                    ? ((seed >> 40U) % 2U == 0U ? 0 : size - 1)
                    : static_cast<std::int64_t>((seed >> 33U) % static_cast<std::uint64_t>(size));
            x.push_back(low + at);
        }
        cases.add(harness, "synthetic",
                  "n = " + gen::num(row.n) + ", J = " + gen::num(row.j) + ", " +
                      gen::num(row.count) + " samples, B = " + gen::num(row.word) +
                      (row.big ? ", big endian" : ", little endian"),
                  inputfmt::tools::serialize(row.big, row.word, p, x));
    }
}

} // namespace

int main(int argc, char **argv) {
    gen121::Cases cases;
    add_adapter_cases(cases);
    add_tool_cases(cases);
    const gen121::Module module{.title =
                                    "Vectors of the library layer: adapters, sample layout, tools",
                                .program = "ccsds121x0b3_gen_library_samples",
                                .harnesses = {"fuzz_adapters", "fuzz_tools_roundtrip"}};
    return gen121::run_generator_with_expected(module, cases, argc, argv);
}
