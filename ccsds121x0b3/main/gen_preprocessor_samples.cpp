// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the preprocessor: the hand-made cases of fuzz_preprocessor, built with its
// input format. Every expected output is written out here as text, derived by hand from 4.2.3,
// 4.2.5, 4.2.6 and 4.4 and from the example of the Green Book (CCSDS 120.0-G-4, 3.3.3); none of it
// is computed by the code under test.
//
// Usage: ccsds121x0b3_gen_preprocessor_samples <sample dir> <inventory file>
// for the repository: ccsds121x0b3/sample ccsds121x0b3/doc/vectors-preprocessor.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_preprocessor.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

using ccsds121::Params;
using ccsds121::PreprocessorMode;
using ccsds121::Sense;
using Samples = std::vector<std::int64_t>;

/// @return parameters.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): n, J and r, as everywhere
Params params_of(std::uint32_t n, std::uint32_t j, std::uint32_t r, Sense sense,
                 PreprocessorMode mode) {
    Params p;
    p.resolution = n;
    p.block_size = j;
    p.reference_interval = r;
    p.sense = sense;
    p.preprocessor = mode;
    return p;
}

/// @param[in] value a number.
/// @return the output line "d <value>".
std::string d(std::int64_t value) { return "d " + std::to_string(value) + "\n"; }

/// @param[in] value a number.
/// @return the output line "ref <value>".
std::string ref(std::int64_t value) { return "ref " + std::to_string(value) + "\n"; }

/// @param[in] count how many times.
/// @param[in] line a line.
/// @return the line repeated.
std::string times(unsigned count, const std::string &line) {
    std::string out;
    for (unsigned i = 0; i < count; ++i) {
        out += line;
    }
    return out;
}

/// Adds a case of fuzz_preprocessor with its expected output.
struct Adder {
    gen121::Cases &cases;

    /// @param[in] folder subfolder of the cases.
    /// @param[in] what one line for the inventory.
    /// @param[in] p valid parameters.
    /// @param[in] x the samples.
    /// @param[in] out the expected output.
    void operator()(const std::string &folder, const std::string &what, const Params &p,
                    const Samples &x, const std::string &out) const {
        cases.add_worked("fuzz_preprocessor", folder, what, inputfmt::preprocessor::serialize(p, x),
                         out);
    }
};

using Mode = PreprocessorMode;

/// The example of the Green Book (3.3.3): n = 8 unsigned, the unit-delay predictor, one block of
/// eight samples whose first one is the reference sample. The deltas are the last column of the
/// table of the Green Book.
void add_green_book_cases(const Adder &add) {
    const Samples green{101, 101, 100, 101, 99, 101, 223, 100};
    add("green-book", "the example of the Green Book, unit delay",
        params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay), green,
        ref(101) + d(0) + d(1) + d(2) + d(3) + d(4) + d(223) + d(155));
    // With the bypass predictor the predicted value is 0, theta = 0 and every delta is x itself.
    add("green-book", "the same samples with the bypass predictor",
        params_of(8, 8, 1, Sense::Unsigned, Mode::Bypass), green,
        d(101) + d(101) + d(100) + d(101) + d(99) + d(101) + d(223) + d(100));
    add("green-book", "the same samples without a preprocessor",
        params_of(8, 8, 1, Sense::Unsigned, Mode::Absent), green,
        d(101) + d(101) + d(100) + d(101) + d(99) + d(101) + d(223) + d(100));
}

/// Reference samples: the first sample of the first block of every interval of r blocks.
void add_reference_cases(const Adder &add) {
    {
        Samples x(16, 10);
        x.insert(x.end(), 4, 12);
        add("references", "J = 8, r = 2: references at samples 0 and 16",
            params_of(8, 8, 2, Sense::Unsigned, Mode::UnitDelay), x,
            ref(10) + times(15, d(0)) + ref(12) + times(3, d(0)));
        add("references", "J = 8, r = 2, bypass: no reference samples",
            params_of(8, 8, 2, Sense::Unsigned, Mode::Bypass), x,
            times(16, d(10)) + times(4, d(12)));
    }
    {
        // r = 1: a reference at every block. x_i = i. After a reference sample x_0 = 0 the next
        // sample 1 has xhat = 0, theta = 0, error 1 > theta: delta = 1. Then xhat = 1, theta = 1,
        // error 1 <= theta: delta = 2, and so on with theta = xhat <= 254. The sample after the
        // reference sample 8 has xhat = 8, theta = 8: delta = 2 as well.
        Samples x;
        for (int i = 0; i < 17; ++i) {
            x.push_back(i);
        }
        add("references", "J = 8, r = 1: a reference at every block, a ramp",
            params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay), x,
            ref(0) + d(1) + times(6, d(2)) + ref(8) + times(7, d(2)) + ref(16));
    }
    {
        // Blocks of 16 samples, r = 3: references at samples 0, 48 and 96.
        const Samples x(100, 7);
        add("references", "J = 16, r = 3, 100 samples: references at 0, 48 and 96",
            params_of(8, 16, 3, Sense::Unsigned, Mode::UnitDelay), x,
            ref(7) + times(47, d(0)) + ref(7) + times(47, d(0)) + ref(7) + times(3, d(0)));
    }
    {
        // The first sample of a new interval is a reference sample, whatever it is. The sample
        // after 200 has xhat = 200, theta = min(200, 55) = 55 and error -194: delta = 55 + 194.
        const Samples x{5, 6, 7, 8, 9, 10, 11, 12, 200, 6, 7, 8, 9, 10, 11, 12};
        add("references", "J = 8, r = 1: the reference sample differs much from the previous one",
            params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay), x,
            ref(5) + times(7, d(2)) + ref(200) + d(249) + times(6, d(2)));
    }
}

/// Signed samples, n = 8, J = 8, r = 1, and other resolutions.
void add_range_cases(const Adder &add) {
    add("signed", "unit delay with the extremes of the range",
        params_of(8, 8, 1, Sense::Signed, Mode::UnitDelay),
        Samples{-128, 127, -128, 0, -1, 1, -100, 100},
        ref(-128) + d(255) + d(255) + d(128) + d(1) + d(4) + d(201) + d(228));
    add("signed", "bypass predictor: the mapper alone, predicted value 0",
        params_of(8, 8, 1, Sense::Signed, Mode::Bypass), Samples{-128, 127, -1, 1, 0},
        d(255) + d(254) + d(1) + d(2) + d(0));
    add("signed", "bypass predictor, n = 1 (samples -1 and 0)",
        params_of(1, 8, 1, Sense::Signed, Mode::Bypass), Samples{-1, 0, 0, -1},
        d(1) + d(0) + d(0) + d(1));
    add("resolutions", "n = 1, unit delay", params_of(1, 8, 1, Sense::Unsigned, Mode::UnitDelay),
        Samples{0, 1, 1, 0, 0, 1, 0, 1}, ref(0) + d(1) + d(0) + d(1) + d(0) + d(1) + d(1) + d(1));
    add("resolutions", "n = 32, unit delay, the extremes",
        params_of(32, 8, 1, Sense::Unsigned, Mode::UnitDelay), Samples{0, 4294967295LL, 0},
        ref(0) + d(4294967295LL) + d(4294967295LL));
    add("resolutions", "n = 32 signed, unit delay, the extremes",
        params_of(32, 8, 1, Sense::Signed, Mode::UnitDelay),
        Samples{-2147483648LL, 2147483647LL, -2147483648LL},
        ref(-2147483648LL) + d(4294967295LL) + d(4294967295LL));
    add("resolutions", "n = 4 without a preprocessor",
        params_of(4, 8, 1, Sense::Unsigned, Mode::Absent), Samples{0, 15, 7}, d(0) + d(15) + d(7));
    add("resolutions", "n = 8 bypass predictor, unsigned: delta is x",
        params_of(8, 8, 1, Sense::Unsigned, Mode::Bypass), Samples{0, 1, 255},
        d(0) + d(1) + d(255));
    add("resolutions", "no samples", params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay),
        Samples{}, "");
    add("resolutions", "one sample, unit delay",
        params_of(16, 64, 4096, Sense::Unsigned, Mode::UnitDelay), Samples{65535}, ref(65535));
}

/// Parameters that are refused.
void add_refused_cases(gen121::Cases &cases) {
    const auto refused = [&](const std::string &what, const Params &p) {
        cases.add_worked("fuzz_preprocessor", "refused", what,
                         inputfmt::preprocessor::serialize_raw(p), "invalid\n");
    };
    Params p;
    p.resolution = 0;
    refused("n = 0", p);
    p = Params{};
    p.resolution = 33;
    refused("n = 33", p);
    p = Params{};
    p.block_size = 12;
    refused("J = 12", p);
    p = Params{};
    p.reference_interval = 4097;
    refused("r = 4097", p);
    p = Params{};
    p.preprocessor = Mode::Absent;
    p.sense = Sense::Signed;
    refused("signed samples without a preprocessor", p);
}

} // namespace

int main(int argc, char **argv) {
    gen121::Cases cases;
    const Adder add{cases};
    add_green_book_cases(add);
    add_reference_cases(add);
    add_range_cases(add);
    add_refused_cases(cases);
    const gen121::Module module{.title = "Hand-made vectors of the preprocessor",
                                .program = "ccsds121x0b3_gen_preprocessor_samples",
                                .harnesses = {"fuzz_preprocessor"}};
    return gen121::run_generator_with_expected(module, cases, argc, argv);
}
