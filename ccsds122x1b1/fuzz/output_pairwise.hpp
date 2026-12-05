// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The outputs of fuzz_pot_weights, fuzz_pairwise and fuzz_pot_train for an input, computed with the
// core (`*_output`) and with the reference of reference_pairwise.hpp (`*_reference_output`). See
// output_wide.hpp. Test code, not library code.
//
//   fuzz_pot_weights  "omega=.. b=.. c=.. flip=.. kind t=.. p=.. sqrt2=.. s=.. w1=.. w2=.. w3=..";
//                     "exhaustive" for the grid mode
//   fuzz_pairwise     the parameters and weights line, then "x y -> chi phi" for each pair
//   fuzz_pot_train    training: "omega=.. kind N=..", the scaled variances and covariance, "b=..
//   c=..";
//                     mean: "mean m", "subtracted [...]"
// Test code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_PAIRWISE_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_PAIRWISE_HPP

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/mean_subtract.hpp>
#include <ccsds122x1b1/core/pairwise_op.hpp>
#include <ccsds122x1b1/core/pairwise_training.hpp>
#include <ccsds122x1b1/core/pairwise_weights.hpp>

#include "format_pairwise.hpp"
#include "output_wide.hpp"
#include "reference_pairwise.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {

/// @param[in] p the parameters.
/// @return the first part of a line: "omega=.. b=.. c=.. flip=.. kind".
[[nodiscard]] inline std::string params_text(const inputfmt::pairwise::Params &p) {
    return "omega=" + std::to_string(p.omega) + " b=" + std::to_string(p.b) +
           " c=" + std::to_string(p.c) + " flip=" + (p.flip ? "1" : "0") +
           (p.unbalanced ? " unbalanced" : " balanced");
}

/// @param[in] r the intermediate quantities and weights.
/// @return the rest of the line of fuzz_pot_weights.
[[nodiscard]] inline std::string weights_text(const RefWeights &r) {
    return " t=" + std::to_string(r.t) + " p=" + std::to_string(r.p) +
           " sqrt2=" + std::to_string(r.sqrt2) + " s=" + std::to_string(r.s) +
           " w1=" + std::to_string(r.w1) + " w2=" + std::to_string(r.w2) +
           " w3=" + std::to_string(r.w3);
}

/// @param[in] p the parameters.
/// @return the weights from the core, as plain numbers.
[[nodiscard]] inline RefWeights core_weights(const inputfmt::pairwise::Params &p) {
    const ccsds122x1::PairKind kind =
        p.unbalanced ? ccsds122x1::PairKind::Unbalanced : ccsds122x1::PairKind::Balanced;
    const ccsds122x1::PairwiseIntermediates q =
        ccsds122x1::pairwise_intermediates(p.omega, p.b, p.c);
    const ccsds122x1::PairwiseWeights w =
        ccsds122x1::pairwise_weights(p.omega, p.b, p.c, p.flip, kind);
    return RefWeights{
        .t = q.t, .p = q.p, .sqrt2 = q.sqrt2, .s = w.s, .w1 = w.w1, .w2 = w.w2, .w3 = w.w3};
}

/// @param[in] p the parameters.
/// @return the weights from the reference over annex G arithmetic.
[[nodiscard]] inline RefWeights reference_weights_of(const inputfmt::pairwise::Params &p) {
    return reference_weights<AnnexGArithmetic>(p.omega, p.b, p.c, p.flip, p.unbalanced);
}

/// @param[in] data an input of fuzz_pot_weights.
/// @return the output, computed by the core.
[[nodiscard]] inline std::string weights_output(std::span<const std::uint8_t> data) {
    const inputfmt::pairwise::WeightsInput in = inputfmt::pairwise::parse_weights(data);
    if (in.every) {
        return "exhaustive\n";
    }
    return params_text(in.params) + weights_text(core_weights(in.params)) + "\n";
}

/// @param[in] data an input of fuzz_pot_weights.
/// @return the output, computed by the reference.
[[nodiscard]] inline std::string weights_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::pairwise::WeightsInput in = inputfmt::pairwise::parse_weights(data);
    if (in.every) {
        return "exhaustive\n";
    }
    return params_text(in.params) + weights_text(reference_weights_of(in.params)) + "\n";
}

/// @param[in] data an input of fuzz_pairwise.
/// @return the output, computed by the core with 64-bit samples (and checked against 32-bit ones
///         and against the inverse).
[[nodiscard]] inline std::string pairwise_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::pairwise::PairwiseInput in = inputfmt::pairwise::parse_pairwise(data);
    const inputfmt::pairwise::Params &p = in.params;
    const PairKind kind = p.unbalanced ? PairKind::Unbalanced : PairKind::Balanced;
    const PairwiseOperation op = make_pairwise_operation(p.omega, p.b, p.c, p.flip, kind);
    std::vector<std::int64_t> x = in.x;
    std::vector<std::int64_t> y = in.y;
    pairwise_forward(op, ArrayView<std::int64_t>(x.data(), x.size()),
                     ArrayView<std::int64_t>(y.data(), y.size()));
    if (in.depth <= 27) { // the outputs are below 2^(depth + 3): the same in 32 bits
        std::vector<std::int32_t> x32(in.x.begin(), in.x.end());
        std::vector<std::int32_t> y32(in.y.begin(), in.y.end());
        pairwise_forward(op, ArrayView<std::int32_t>(x32.data(), x32.size()),
                         ArrayView<std::int32_t>(y32.data(), y32.size()));
        for (std::size_t i = 0; i < x.size(); ++i) {
            require(x32[i] == x[i] && y32[i] == y[i]);
        }
    }
    std::string out = params_text(p) + "\nweights s=" + std::to_string(op.weights.s) +
                      " w1=" + std::to_string(op.weights.w1) +
                      " w2=" + std::to_string(op.weights.w2) +
                      " w3=" + std::to_string(op.weights.w3) + "\n";
    std::vector<std::int64_t> back_x = x;
    std::vector<std::int64_t> back_y = y;
    pairwise_inverse(op, ArrayView<std::int64_t>(back_x.data(), back_x.size()),
                     ArrayView<std::int64_t>(back_y.data(), back_y.size()));
    require(back_x == in.x && back_y == in.y);
    for (std::size_t i = 0; i < x.size(); ++i) {
        out += std::to_string(in.x[i]) + " " + std::to_string(in.y[i]) + " -> " +
               std::to_string(x[i]) + " " + std::to_string(y[i]) + "\n";
    }
    return out;
}

/// @param[in] data an input of fuzz_pairwise.
/// @return the output, computed by the reference (forward and inverse).
[[nodiscard]] inline std::string pairwise_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::pairwise::PairwiseInput in = inputfmt::pairwise::parse_pairwise(data);
    const inputfmt::pairwise::Params &p = in.params;
    const RefWeights w = reference_weights_of(p);
    std::string out = params_text(p) + "\nweights s=" + std::to_string(w.s) +
                      " w1=" + std::to_string(w.w1) + " w2=" + std::to_string(w.w2) +
                      " w3=" + std::to_string(w.w3) + "\n";
    for (std::size_t i = 0; i < in.x.size(); ++i) {
        const RefPair forward = reference_pairwise_forward(p.omega, p.c, w, in.x[i], in.y[i]);
        const RefPair back =
            reference_pairwise_inverse(p.omega, p.c, w, forward.first, forward.second);
        require(back.first == in.x[i] && back.second == in.y[i]);
        out += std::to_string(in.x[i]) + " " + std::to_string(in.y[i]) + " -> " +
               std::to_string(forward.first) + " " + std::to_string(forward.second) + "\n";
    }
    return out;
}

/// @param[in] values a sequence.
/// @return "[v0 v1 ...]".
[[nodiscard]] inline std::string list_text(const std::vector<std::int64_t> &values) {
    std::string out = "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        out += (i == 0 ? "" : " ") + std::to_string(values[i]);
    }
    return out + "]";
}

/// @param[in] in the input of fuzz_pot_train in the training mode.
/// @return the first line.
[[nodiscard]] inline std::string train_header(const inputfmt::pairwise::TrainInput &in) {
    return "omega=" + std::to_string(in.omega) + (in.unbalanced ? " unbalanced" : " balanced") +
           " N=" + std::to_string(in.x.size()) + "\n";
}

/// @param[in] data an input of fuzz_pot_train.
/// @return the output, computed by the core.
[[nodiscard]] inline std::string train_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::pairwise::TrainInput in = inputfmt::pairwise::parse_train(data);
    if (in.mode == inputfmt::pairwise::TrainMode::Every) {
        return "exhaustive\n";
    }
    if (in.mode == inputfmt::pairwise::TrainMode::Mean) {
        std::vector<std::int64_t> y = in.x;
        const std::int64_t mean = nominal_mean(ArrayView<const std::int64_t>(y.data(), y.size()));
        subtract_mean(ArrayView<std::int64_t>(y.data(), y.size()), mean);
        const std::string text =
            "mean " + std::to_string(mean) + "\nsubtracted " + list_text(y) + "\n";
        add_mean(ArrayView<std::int64_t>(y.data(), y.size()), mean);
        require(y == in.x);
        return text;
    }
    const PairKind kind = in.unbalanced ? PairKind::Unbalanced : PairKind::Balanced;
    const ArrayView<const std::int64_t> xv(in.x.data(), in.x.size());
    const ArrayView<const std::int64_t> yv(in.y.data(), in.y.size());
    PairStatistics stats;
    for (std::size_t i = 0; i < in.x.size(); ++i) {
        add_to_statistics(stats, in.x[i], in.y[i]);
    }
    const PairTraining training = train_pair_sequences(xv, yv, in.omega, kind);
    require(training.b == train_pair(stats, in.omega, kind).b &&
            training.c == train_pair(stats, in.omega, kind).c);
    return train_header(in) + "variance_x " + signed_value(scaled_variance_x(stats)).to_string() +
           "\nvariance_y " + signed_value(scaled_variance_y(stats)).to_string() + "\ncovariance " +
           signed_value(scaled_covariance(stats)).to_string() +
           "\nb=" + std::to_string(training.b) + " c=" + std::to_string(training.c) + "\n";
}

/// @param[in] data an input of fuzz_pot_train.
/// @return the output, computed by the reference.
[[nodiscard]] inline std::string train_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::pairwise::TrainInput in = inputfmt::pairwise::parse_train(data);
    if (in.mode == inputfmt::pairwise::TrainMode::Every) {
        return "exhaustive\n";
    }
    if (in.mode == inputfmt::pairwise::TrainMode::Mean) {
        const std::int64_t mean = reference_mean(in.x);
        std::vector<std::int64_t> y = in.x;
        for (std::int64_t &value : y) {
            value -= mean;
        }
        return "mean " + std::to_string(mean) + "\nsubtracted " + list_text(y) + "\n";
    }
    const RefMoments m = reference_moments(in.x, in.y);
    const RefTraining t = reference_training(m, in.omega, in.unbalanced);
    return train_header(in) + "variance_x " + m.variance_x.to_string() + "\nvariance_y " +
           m.variance_y.to_string() + "\ncovariance " + m.covariance.to_string() +
           "\nb=" + std::to_string(t.b) + " c=" + std::to_string(t.c) + "\n";
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_PAIRWISE_HPP
