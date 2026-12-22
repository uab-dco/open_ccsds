// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the training parameters of the pairwise operation and the mean subtraction
// (core/pairwise_training.hpp, core/mean_subtract.hpp). Input format: format_pairwise.hpp.
//
// Properties:
//   - the scaled variances and covariance of equation 36, B of equation 37 and C of equations 38
//     and 39 equal the exact evaluation over the bignum (reference_pairwise.hpp), for sequences of
//     up to 64 samples of up to 35 bits, random, correlated (so that the covariance is far from
//     zero) and equal (so that the two variances are equal), for both kinds and every Omega;
//   - the training of statistics accumulated sample by sample equals the training of the sequences;
//   - the nominal mean is the floor of the arithmetic mean (equation 34), also for negative sums;
//     subtracting it and adding it back returns the sequence;
//   - exhaustive mode (first byte 0xFF): every pair of sequences of length 1 and 2 with values in
//     -2 to 2, and of length 3 with values in -1 to 1, for Omega 9 and 16, both kinds, so that the
//     covariance is zero, the variances are equal and the quotient of equation 38 lands exactly on
//     the clip at both ends.
//
// @req 4.5.3.3.2, 4.5.4.3 (equations 34, 36 to 39)
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/mean_subtract.hpp>
#include <ccsds122x1b1/core/pairwise_training.hpp>
#include <devtool/fuzz.hpp>

#include "format_pairwise.hpp"
#include "output_pairwise.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using testing122x1::require;

/// Trains one pair of sequences with the core and the reference and requires the same result.
///
/// @param[in] x the primary sequence.
/// @param[in] y the secondary sequence.
/// @param[in] omega 9 to 16.
/// @param[in] unbalanced the kind.
void check_pair(const std::vector<std::int64_t> &x, const std::vector<std::int64_t> &y,
                unsigned omega, bool unbalanced) {
    const testing122x1::RefMoments m = testing122x1::reference_moments(x, y);
    const testing122x1::RefTraining ref = testing122x1::reference_training(m, omega, unbalanced);
    const ccsds122x1::PairKind kind =
        unbalanced ? ccsds122x1::PairKind::Unbalanced : ccsds122x1::PairKind::Balanced;
    const ccsds122x1::PairTraining got = ccsds122x1::train_pair_sequences(
        ccsds122x1::ArrayView<const std::int64_t>(x.data(), x.size()),
        ccsds122x1::ArrayView<const std::int64_t>(y.data(), y.size()), omega, kind);
    require(got.b == ref.b && got.c == ref.c);
}

/// Every short pair of sequences.
void check_exhaustive() {
    for (const unsigned omega : {9U, 16U}) {
        for (const bool unbalanced : {false, true}) {
            for (std::size_t length = 1; length <= 3; ++length) {
                const std::int64_t low = length <= 2 ? -2 : -1;
                const std::int64_t values = length <= 2 ? 5 : 3;
                std::int64_t total = 1;
                for (std::size_t i = 0; i < 2 * length; ++i) {
                    total *= values;
                }
                for (std::int64_t code = 0; code < total; ++code) {
                    std::vector<std::int64_t> x(length);
                    std::vector<std::int64_t> y(length);
                    std::int64_t rest = code;
                    for (std::size_t i = 0; i < length; ++i) {
                        x[i] = low + (rest % values);
                        rest /= values;
                    }
                    for (std::size_t i = 0; i < length; ++i) {
                        y[i] = low + (rest % values);
                        rest /= values;
                    }
                    check_pair(x, y, omega, unbalanced);
                }
            }
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::train_output(input) == testing122x1::train_reference_output(input));
    const inputfmt::pairwise::TrainInput in = inputfmt::pairwise::parse_train(input);
    if (in.mode == inputfmt::pairwise::TrainMode::Every) {
        check_exhaustive();
    } else if (in.mode == inputfmt::pairwise::TrainMode::Training) {
        check_pair(in.x, in.y, in.omega, in.unbalanced);
        // the other kind, on the same sequences
        check_pair(in.x, in.y, in.omega, !in.unbalanced);
    } else {
        require(ccsds122x1::nominal_mean(ccsds122x1::ArrayView<const std::int64_t>(
                    in.x.data(), in.x.size())) == testing122x1::reference_mean(in.x));
    }
    return 0;
}
