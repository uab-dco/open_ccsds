// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the pairwise operation on sequences (core/pairwise_op.hpp). Input format:
// format_pairwise.hpp.
//
// Properties, for every Omega, B, C, flip and kind, and for samples of up to 40 bits (random, or
// the extremes of the range):
//   - the principal and detail outputs of the core equal the reference (equations 50 to 54, over
//     int64_t with its own floor) and the output texts agree;
//   - the inverse (equations 55 to 58) returns both inputs exactly (the output function checks it
//     for the core and for the reference), also in 32 bits when the samples are small;
//   - the operation is the same on a pair as on the pair inside a sequence.
//
// @req 4.5.4.5, 4.5.4.6 (equations 50 to 58)
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/pairwise_op.hpp>
#include <devtool/fuzz.hpp>

#include "format_pairwise.hpp"
#include "output_pairwise.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    using testing122x1::require;
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::pairwise_output(input) == testing122x1::pairwise_reference_output(input));
    const inputfmt::pairwise::PairwiseInput in = inputfmt::pairwise::parse_pairwise(input);
    const ccsds122x1::PairwiseOperation op = ccsds122x1::make_pairwise_operation(
        in.params.omega, in.params.b, in.params.c, in.params.flip,
        in.params.unbalanced ? ccsds122x1::PairKind::Unbalanced : ccsds122x1::PairKind::Balanced);
    for (std::size_t i = 0; i < in.x.size(); ++i) {
        const ccsds122x1::PairwiseSamples out =
            ccsds122x1::pairwise_forward_sample(op, in.x[i], in.y[i]);
        const ccsds122x1::PairwiseSamples back =
            ccsds122x1::pairwise_inverse_sample(op, out.principal, out.detail);
        require(back.principal == in.x[i] && back.detail == in.y[i]);
    }
    return 0;
}
