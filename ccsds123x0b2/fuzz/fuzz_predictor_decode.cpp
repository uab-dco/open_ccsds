// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decompression of arbitrary mapped indices (the decode-first side of the predictor).
// Input format: format_predictor.hpp, with the data read as mapped indices.
//
// Properties:
//   - the core refuses a mapped index (Status::InvalidCodedData) exactly when no quantizer index
//     that a compressor can produce for that sample maps to it, as the reference model finds by
//     trying the candidates in equation (55); a refused value changes no state;
//   - for every other value the core and the reference model reconstruct the same sample, with
//     the same intermediate values, and end with the same weights;
//   - compressing the reconstructed image, with the same parameters, gives back the mapped
//     indices that were decompressed, and the same reconstruction. (A refused value is replaced
//     by 0, which is always valid, and decompression goes on.)
//
// @req 4.9.2 4.11
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "predictor_checks.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const testing123::PredictorCase test(inputfmt::predictor::parse({data, size}));
    testing123::check_decompression(test);
    return 0;
}
