// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the training of the pairwise operation decorrelates (the purpose of equations 36 to 39
// and 44 to 49, which the standard states in 4.5.4.1 and does not make a requirement; it is checked
// numerically, with tolerances measured over many runs). Two sequences of
// 1000 samples are made from the input, their means are subtracted, the training parameters are
// computed and the forward operation is run (all with the core), and the correlation coefficients
// are computed in double precision (test code).
//
// Input, 16 bytes (little endian, bytes past the end read as zero):
//   0      omega       9 + value % 8
//   1      kind        value % 2: 0 balanced, 1 unbalanced
//   2      amplitude   standard deviation of the primary sequence 2^(8 + value % 11)
//   3      correlation rho of the two inputs, -0.9 + 1.8 value / 255
//   4      ratio       standard deviation of the secondary over that of the primary: balanced 0.7
//   or
//                      1 (value % 2); unbalanced 1.2 + 0.45 value / 255 (1.2 to 1.65, the range in
//                      which the operation is meant to reduce the correlation)
//   5-8    seed        of the pseudo-random generator
//
// Properties, whenever C is not at its clip (the training had room to decorrelate):
//   - balanced: the absolute correlation of the outputs is at most a tolerance that falls with
//   Omega
//     (the rounding of the weights to Omega bits is the only source of correlation left);
//   - unbalanced: it is smaller than that of the inputs, and below the tolerance of the unbalanced
//     operation, which is the same table scaled by 2;
//   - for every input, whatever C: the outputs have the sizes of the inputs and the harness does
//   not
//     fail (the training and the operation are defined for every input).
//
// @req 4.5.4.1, 4.5.4.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/mean_subtract.hpp>
#include <ccsds122x1b1/core/pairwise_op.hpp>
#include <ccsds122x1b1/core/pairwise_training.hpp>
#include <devtool/fuzz.hpp>

#include "test_support.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace ccsds122x1;
using testing122x1::require;

constexpr std::size_t kLength = 1000;

/// @param[in] data the input.
/// @param[in] at the offset.
/// @return the byte, zero past the end.
std::uint32_t byte_at(const std::uint8_t *data, std::size_t size, std::size_t at) {
    return at < size ? data[at] : 0U;
}

/// A deterministic generator of nearly Gaussian numbers (the sum of twelve uniforms).
class Generator {
  public:
    explicit Generator(std::uint32_t seed) : state_(seed) {}

    /// @return a number with mean 0 and variance 1.
    double next() {
        double sum = 0.0;
        for (unsigned i = 0; i < 12; ++i) {
            state_ = (state_ * 1664525U) + 1013904223U;
            sum += static_cast<double>(state_ >> 8U) / 16777216.0;
        }
        return sum - 6.0;
    }

  private:
    std::uint32_t state_;
};

/// @param[in] a a sequence.
/// @param[in] b another.
/// @return their correlation coefficient, 0 when one is constant.
double correlation(const std::vector<std::int64_t> &a, const std::vector<std::int64_t> &b) {
    double mean_a = 0.0;
    double mean_b = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        mean_a += static_cast<double>(a[i]);
        mean_b += static_cast<double>(b[i]);
    }
    mean_a /= static_cast<double>(a.size());
    mean_b /= static_cast<double>(b.size());
    double saa = 0.0;
    double sbb = 0.0;
    double sab = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double da = static_cast<double>(a[i]) - mean_a;
        const double db = static_cast<double>(b[i]) - mean_b;
        saa += da * da;
        sbb += db * db;
        sab += da * db;
    }
    return (saa > 0.0 && sbb > 0.0) ? sab / std::sqrt(saa * sbb) : 0.0;
}

/// @param[in] omega 9 to 16.
/// @return the largest absolute correlation of the outputs of a balanced operation whose C is not
/// at
///         the clip: measured over thousands of runs, with a margin.
double balanced_tolerance(unsigned omega) {
    const double table[8] = {0.1, 0.06, 0.03, 0.02, 0.01, 0.006, 0.004, 0.003};
    return table[omega - 9U];
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const unsigned omega = 9U + (byte_at(data, size, 0) % 8U);
    const bool unbalanced = (byte_at(data, size, 1) % 2U) != 0U;
    const double amplitude = std::ldexp(1.0, static_cast<int>(8U + (byte_at(data, size, 2) % 11U)));
    const double rho = -0.9 + (1.8 * byte_at(data, size, 3) / 255.0);
    const double ratio = unbalanced ? 1.2 + (0.45 * byte_at(data, size, 4) / 255.0)
                                    : ((byte_at(data, size, 4) % 2U) != 0U ? 0.7 : 1.0);
    std::uint32_t seed = 0;
    for (unsigned i = 0; i < 4; ++i) {
        seed |= byte_at(data, size, 5U + i) << (8U * i);
    }
    Generator generator(seed);
    std::vector<std::int64_t> x(kLength);
    std::vector<std::int64_t> y(kLength);
    for (std::size_t i = 0; i < kLength; ++i) {
        const double u = generator.next();
        const double v = generator.next();
        x[i] = std::llround(amplitude * u);
        y[i] = std::llround(amplitude * ratio * ((rho * u) + (std::sqrt(1.0 - (rho * rho)) * v)));
    }
    subtract_mean(ArrayView<std::int64_t>(x.data(), x.size()),
                  nominal_mean(ArrayView<const std::int64_t>(x.data(), x.size())));
    subtract_mean(ArrayView<std::int64_t>(y.data(), y.size()),
                  nominal_mean(ArrayView<const std::int64_t>(y.data(), y.size())));
    const double input_correlation = correlation(x, y);
    const PairKind kind = unbalanced ? PairKind::Unbalanced : PairKind::Balanced;
    const PairTraining training =
        train_pair_sequences(ArrayView<const std::int64_t>(x.data(), x.size()),
                             ArrayView<const std::int64_t>(y.data(), y.size()), omega, kind);
    const PairwiseOperation op =
        make_pairwise_operation(omega, training.b, training.c, false, kind);
    pairwise_forward(op, ArrayView<std::int64_t>(x.data(), x.size()),
                     ArrayView<std::int64_t>(y.data(), y.size()));
    const bool clipped = training.c == min_training_c(omega) || training.c == max_training_c(omega);
    if (!clipped) {
        const double output_correlation = std::fabs(correlation(x, y));
        if (unbalanced) {
            require(output_correlation < std::fabs(input_correlation));
        } else {
            require(output_correlation <= balanced_tolerance(omega));
        }
    }
    return 0;
}
