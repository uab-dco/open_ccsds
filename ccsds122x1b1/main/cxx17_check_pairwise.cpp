// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the headers
// of the pairwise operation and the mean subtraction and instantiates their templates. It is
// compiled with -std=c++17 -Wpedantic and warnings as errors (see ../CMakeLists.txt), and run as a
// test. A few facts that need no data are checked at compile time.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/mean_subtract.hpp>
#include <ccsds122x1b1/core/pairwise_op.hpp>
#include <ccsds122x1b1/core/pairwise_training.hpp>
#include <ccsds122x1b1/core/pairwise_weights.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

namespace {

using ccsds122x1::PairKind;

// Equations 41 to 49 for omega = 9, C = 127 (the largest): t = 0, p = 1024, sqrt(2)~ = 2896.
constexpr ccsds122x1::PairwiseIntermediates kEnd = ccsds122x1::pairwise_intermediates(9U, 1, 127);
static_assert(kEnd.t == 0 && kEnd.p == 1024 && kEnd.sqrt2 == 2896);
constexpr ccsds122x1::PairwiseWeights kWeights =
    ccsds122x1::pairwise_weights(9U, 1, 127, false, PairKind::Balanced);
static_assert(kWeights.s == 1 && kWeights.w1 == 181 && kWeights.w2 == -362 && kWeights.w3 == 181);
static_assert(ccsds122x1::pairwise_sign(-1, -3, true) == 1 &&
              ccsds122x1::pairwise_sign(-1, 3, false) == 1 &&
              ccsds122x1::pairwise_sign(-1, 3, true) == -1);
static_assert(ccsds122x1::validate_pairwise_params(9U, 1, 128) ==
              ccsds122x1::Status::InvalidParameter);

/// Runs the template functions for one sample type.
///
/// @tparam Sample int32_t or int64_t.
/// @return whether the pair came back unchanged.
template <typename Sample> bool run() {
    std::array<Sample, 4> x{10, -3, 7, 0};
    std::array<Sample, 4> y{5, 8, -2, 1};
    const std::array<Sample, 4> original_x = x;
    const std::array<Sample, 4> original_y = y;
    const ccsds122x1::ArrayView<Sample> xv(x.data(), x.size());
    const ccsds122x1::ArrayView<Sample> yv(y.data(), y.size());
    const ccsds122x1::PairTraining training = ccsds122x1::train_pair_sequences(
        ccsds122x1::ArrayView<const Sample>(x.data(), x.size()),
        ccsds122x1::ArrayView<const Sample>(y.data(), y.size()), 12U, PairKind::Balanced);
    const ccsds122x1::PairwiseOperation op =
        ccsds122x1::make_pairwise_operation(12U, training.b, training.c, false, PairKind::Balanced);
    ccsds122x1::pairwise_forward(op, xv, yv);
    ccsds122x1::pairwise_inverse(op, xv, yv);
    const std::int64_t mean =
        ccsds122x1::nominal_mean(ccsds122x1::ArrayView<const Sample>(x.data(), x.size()));
    ccsds122x1::subtract_mean(xv, mean);
    ccsds122x1::add_mean(xv, mean);
    return x == original_x && y == original_y;
}

} // namespace

int main() { return (run<std::int32_t>() && run<std::int64_t>()) ? 0 : 1; }
