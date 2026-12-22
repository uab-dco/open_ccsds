// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the predictor module (and of the processing order): builds the hand-made
// cases of its harnesses with the input formats of fuzz/format_*.hpp and writes them with their
// inventory.
//
// Usage: ccsds123x0b2_gen_predictor_samples <sample dir> <inventory file>
// for the repository: ccsds123x0b2/sample ccsds123x0b2/doc/vectors-predictor.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches of this long list of cases and says so in a note, which
// --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "gen_predictor_cases.hpp"
#include "gen_predictor_other_cases.hpp"
#include "gen_predictor_params_cases.hpp"
#include "gen_support.hpp"

int main(int argc, char **argv) {
    gen::Inventory inventory;
    gen123::add_sequence_cases(inventory);
    gen123::add_predictor_cases(inventory);
    gen123::add_extreme_cases(inventory);
    gen123::params::add_params_cases(inventory);
    const gen123::Module module = {
        .title = "Hand-made vectors of the predictor and of the processing order",
        .program = "ccsds123x0b2_gen_predictor_samples",
        .harnesses = {"fuzz_sequence", "fuzz_predictor_roundtrip", "fuzz_predictor_reference",
                      "fuzz_predictor_decode", "fuzz_predictor_extreme", "fuzz_predictor_params"}};
    return gen123::run_generator(module, inventory, argc, argv);
}
