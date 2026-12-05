// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the weights of the pairwise operation (core/pairwise_weights.hpp). Input format:
// format_pairwise.hpp.
//
// Properties:
//   - for every Omega 9 to 16, B, C, flip and kind, the sign, t, p, sqrt(2) and the three weights
//     of the core equal the reference of reference_pairwise.hpp (equations 40 to 49 written once
//     and evaluated over the helpers of annex G, and over the bignum), where the core never divides
//     by zero or takes the root of a negative number (asserted in the sanitizer builds);
//   - every weight has at most Omega + 2 bits (G120.3 5.4.2) and s is 1 or -1;
//   - the parameters that the standard does not allow are refused;
//   - exhaustive mode (first byte 0xFF): every C for Omega 9 to 13, and every fifth C (and both
//     ends) for Omega 14 to 16, both B, both kinds, both flips; the bignum reference on every 61st.
//
// @req 4.5.4.4 (equations 40 to 49)
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
// The refusals are checked on purpose: cppcheck knows that they hold.
// cppcheck-suppress-file knownConditionTrueFalse
#include <ccsds122x1b1/core/pairwise_weights.hpp>
#include <devtool/fuzz.hpp>

#include "format_pairwise.hpp"
#include "output_pairwise.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

namespace {

using inputfmt::pairwise::Params;
using testing122x1::require;

/// All the properties of one set of parameters.
///
/// @param[in] p the parameters.
/// @param[in] with_bignum whether to also compare with the bignum evaluation.
void check_params(const Params &p, bool with_bignum) {
    require(ccsds122x1::validate_pairwise_params(p.omega, p.b, p.c) == ccsds122x1::Status::Ok);
    const testing122x1::RefWeights core = testing122x1::core_weights(p);
    const testing122x1::RefWeights annex = testing122x1::reference_weights_of(p);
    require(core.t == annex.t && core.p == annex.p && core.sqrt2 == annex.sqrt2 &&
            core.s == annex.s);
    require(core.w1 == annex.w1 && core.w2 == annex.w2 && core.w3 == annex.w3);
    if (with_bignum) {
        const testing122x1::RefWeights big =
            testing122x1::reference_weights<testing122x1::BigArithmetic>(p.omega, p.b, p.c, p.flip,
                                                                         p.unbalanced);
        require(big.t == annex.t && big.p == annex.p && big.sqrt2 == annex.sqrt2 &&
                big.s == annex.s);
        require(big.w1 == annex.w1 && big.w2 == annex.w2 && big.w3 == annex.w3);
    }
    const std::int64_t limit = testing122x1::pow2_i64(p.omega + 2U);
    require(std::llabs(core.w1) < limit && std::llabs(core.w2) < limit &&
            std::llabs(core.w3) < limit);
    require(core.s == 1 || core.s == -1);
}

/// What is refused.
void check_refusals() {
    using ccsds122x1::Status;
    for (unsigned omega = 9; omega <= 16; ++omega) {
        const int low = inputfmt::pairwise::smallest_c(omega);
        const int high = inputfmt::pairwise::largest_c(omega);
        require(ccsds122x1::validate_pairwise_params(omega, 1, low - 1) ==
                Status::InvalidParameter);
        require(ccsds122x1::validate_pairwise_params(omega, -1, high + 1) ==
                Status::InvalidParameter);
        require(ccsds122x1::validate_pairwise_params(omega, 0, 0) == Status::InvalidParameter);
        require(ccsds122x1::validate_pairwise_params(omega, 2, 0) == Status::InvalidParameter);
        require(ccsds122x1::validate_pairwise_params(omega, -2, 0) == Status::InvalidParameter);
    }
    require(ccsds122x1::validate_pairwise_params(8, 1, 0) == Status::InvalidParameter);
    require(ccsds122x1::validate_pairwise_params(17, 1, 0) == Status::InvalidParameter);
}

/// The grid.
void check_exhaustive() {
    for (unsigned omega = 9; omega <= 16; ++omega) {
        const int low = inputfmt::pairwise::smallest_c(omega);
        const int high = inputfmt::pairwise::largest_c(omega);
        const int step = omega <= 13 ? 1 : 5;
        for (int c = low; c <= high; c = (c + step > high && c != high) ? high : c + step) {
            for (const int b : {1, -1}) {
                for (const bool flip : {false, true}) {
                    for (const bool unbalanced : {false, true}) {
                        const Params p{
                            .omega = omega, .b = b, .c = c, .flip = flip, .unbalanced = unbalanced};
                        check_params(p, (static_cast<unsigned>(c - low) % 61U) == 0U);
                    }
                }
            }
            if (c == high) {
                break;
            }
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::weights_output(input) == testing122x1::weights_reference_output(input));
    check_refusals();
    const inputfmt::pairwise::WeightsInput in = inputfmt::pairwise::parse_weights(input);
    if (in.every) {
        check_exhaustive();
    } else {
        check_params(in.params, true);
    }
    return 0;
}
