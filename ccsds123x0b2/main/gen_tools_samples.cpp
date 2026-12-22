// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the tools module (library layer and tools): builds the hand-made cases of
// its harnesses with the input formats of fuzz/format_tools_*.hpp and writes them with their
// inventory. The compressed images of the decode-first cases are made with the library of the
// tree that runs the generator.
//
// Usage: ccsds123x0b2_gen_tools_samples <sample dir> <inventory file>
// for the repository: ccsds123x0b2/sample ccsds123x0b2/doc/vectors-tools.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches of this long list of cases and says so in a note, which
// --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "gen_tools_cases.hpp"

int main(int argc, char **argv) {
    namespace cases = gen123::tools;
    gen::Inventory inventory;
    cases::add_stream_cases(inventory);
    cases::add_coder_cases(inventory);
    cases::add_fidelity_cases(inventory);
    cases::add_header_option_cases(inventory);
    cases::add_format_cases(inventory);
    cases::add_extreme_cases(inventory);
    cases::add_decode_cases(inventory);
    cases::add_header_params_cases(inventory);
    const gen123::Module module = {.title =
                                       "Hand-made vectors of the library layer and of the tools",
                                   .program = "ccsds123x0b2_gen_tools_samples",
                                   .harnesses = {"fuzz_tools_streams", "fuzz_tools_roundtrip",
                                                 "fuzz_tools_decode", "fuzz_tools_header_params"}};
    return gen123::run_generator(module, inventory, argc, argv);
}
