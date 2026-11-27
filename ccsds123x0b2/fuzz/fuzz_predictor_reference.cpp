// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: differential test of the predictor against the reference model of
// predictor_reference.hpp, written straight from the text. Input format: format_predictor.hpp.
//
// Properties:
//   - the core, processing in the order of the case (any BI interleaving depth, or BSQ, with its
//     small windows), computes for every sample the same sigma, d-hat, s-breve, s-tilde, s-hat,
//     m, q, s', s'' and delta as the model, which processes in BSQ order with every value of
//     every sample stored;
//   - the weights left in the memory of the core equal those of the model;
//   - every reduced build configuration either refuses the parameters
//     (Status::UnsupportedByConfiguration) or gives exactly the results of the full build.
//
// @req 4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "predictor_checks.hpp"

#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const testing123::PredictorCase test(inputfmt::predictor::parse({data, size}));
    const std::vector<ccsds123::Sample> input = test.samples();
    const testing123::CoreRun full = testing123::check_against_reference(test, input);
    testing123::check_configuration<testing123::LosslessOnly>(test, input, full);
    testing123::check_configuration<testing123::ReducedOnly>(test, input, full);
    testing123::check_configuration<testing123::FewBands>(test, input, full);
    testing123::check_configuration<testing123::Smallest>(test, input, full);
    return 0;
}
