// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the sample-adaptive coder module: builds the hand-made cases of its
// harnesses with the input formats of fuzz/format_sample_adaptive*.hpp and writes them with their
// inventory.
//
// Usage: ccsds123x0b2_gen_sample_adaptive_samples <sample dir> <inventory file>
// for the repository: ccsds123x0b2/sample ccsds123x0b2/doc/vectors-sample_adaptive.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches of this long list of cases and says so in a note, which
// --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "gen_sample_adaptive_cases.hpp"
#include "gen_sample_adaptive_params_cases.hpp"
#include "gen_support.hpp"

int main(int argc, char **argv) {
    namespace cases = gen123::sample_adaptive;
    gen::Inventory inventory;
    cases::add_dynamic_range_cases(inventory);
    cases::add_initialization_cases(inventory);
    cases::add_unary_limit_cases(inventory);
    cases::add_counter_cases(inventory);
    cases::add_accumulator_range_cases(inventory);
    cases::add_data_cases(inventory);
    cases::add_order_cases(inventory);
    cases::add_limit_cases(inventory);
    cases::add_word_size_cases(inventory);
    cases::add_codeword_cases(inventory);
    cases::add_body_cases(inventory);
    cases::add_extreme_cases(inventory);
    cases::add_params_cases(inventory);
    const gen123::Module module = {
        .title = "Hand-made vectors of the sample-adaptive entropy coder",
        .program = "ccsds123x0b2_gen_sample_adaptive_samples",
        .harnesses = {"fuzz_sample_adaptive_roundtrip", "fuzz_sample_adaptive_reference",
                      "fuzz_sample_adaptive_decode", "fuzz_sample_adaptive_extreme",
                      "fuzz_sample_adaptive_params"}};
    return gen123::run_generator(module, inventory, argc, argv);
}
