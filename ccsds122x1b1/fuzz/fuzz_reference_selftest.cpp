// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the self-test of the independent reference model of CCSDS 122.1-B-1 (reference/).
// Input format: format_reference_selftest.hpp; output: output_reference_selftest.hpp.
//
// Property: the model gives, for each hand-worked case, exactly the result that was derived by
// hand from the text of the standard (the derivation is in the comments of the case, the result
// is a literal of the source); and it keeps its own invariants (inverse of every transform,
// header read back, no zero divisor in any weight). The model ends the program (std::abort)
// when a case differs.
//
// @req 3.2, 4.3, 4.4, 4.5, 4.6, 5.2.2, 5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "output_reference_selftest.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static_cast<void>(
        testing122x1::reference_selftest_output(std::span<const std::uint8_t>(data, size)));
    return 0;
}
