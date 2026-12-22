// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output of fuzz_iwt for an input, computed with the core (`iwt_output`) and with the
// reference of reference_iwt.hpp (`iwt_reference_output`). Test code, not library code.
//
//   exhaustive mode   "exhaustive".
//   one sequence      "iwt N=<N> depth=<m> <signed|unsigned> <32|64>", then "single" and "five"
//                     followed by the transformed samples: all of them for N up to 256, else the
//                     count, the sum, the first 16 and the last 16.
//                     "single" is the single-level result (L then H), "five" the result of
//                     equation 27 (left out when the input says so).
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_IWT_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_IWT_HPP

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/iwt_1d.hpp>

#include "format_iwt.hpp"
#include "reference_iwt.hpp"

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <string>
#include <vector>

namespace testing122x1 {

/// What the core makes of one sequence.
struct CoreIwt {
    Sequence single;
    Sequence five;
};

/// Runs the single-level and the five-level forward transforms of the core on a sequence, and
/// checks that the inverses return it.
///
/// @tparam Sample int32_t or int64_t; the samples must be in its range and so must the transform.
/// @param[in] x the sequence, 1 to 65536 samples.
/// @return the two results.
template <typename Sample> [[nodiscard]] inline CoreIwt run_core(const Sequence &x) {
    const std::size_t length = x.size();
    std::vector<Sample> scratch(ccsds122x1::iwt_scratch_size(length) + 1U);
    const ccsds122x1::ArrayView<Sample> work(scratch.data(), scratch.size());
    CoreIwt out;
    for (const bool five : {false, true}) {
        std::vector<Sample> data(x.begin(), x.end());
        const ccsds122x1::ArrayView<Sample> view(data.data(), data.size());
        if (five) {
            ccsds122x1::iwt_forward_five(view, work);
        } else {
            ccsds122x1::iwt_forward_single(view, work);
        }
        (five ? out.five : out.single).assign(data.begin(), data.end());
        if (five) {
            ccsds122x1::iwt_inverse_five(view, work);
        } else {
            ccsds122x1::iwt_inverse_single(view, work);
        }
        require(Sequence(data.begin(), data.end()) == x);
    }
    return out;
}

/// @param[in] values the samples of a result.
/// @return all of them, or the summary of a long one.
[[nodiscard]] inline std::string describe(const Sequence &values) {
    std::string out;
    const auto list = [&](std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < to; ++i) {
            out += (out.empty() || out.back() == '[' ? "" : " ") + std::to_string(values[i]);
        }
    };
    if (values.size() <= 256) {
        out = "[";
        list(0, values.size());
        return out + "]";
    }
    const std::int64_t sum = std::accumulate(values.begin(), values.end(), std::int64_t{0});
    out = "N=" + std::to_string(values.size()) + " sum=" + std::to_string(sum) + " head=[";
    list(0, 16);
    out += "] tail=[";
    list(values.size() - 16, values.size());
    return out + "]";
}

/// @param[in] in the input, one sequence.
/// @return the first line.
[[nodiscard]] inline std::string iwt_header(const inputfmt::iwt::Input &in) {
    return "iwt N=" + std::to_string(in.length) + " depth=" + std::to_string(in.depth) +
           (in.is_signed ? " signed " : " unsigned ") + (in.wide_samples ? "64" : "32") + "\n";
}

/// @param[in] data an input of fuzz_iwt.
/// @return the output of the harness, computed by the core.
[[nodiscard]] inline std::string iwt_output(std::span<const std::uint8_t> data) {
    const inputfmt::iwt::Input in = inputfmt::iwt::parse(data);
    if (in.every_signal) {
        return "exhaustive\n";
    }
    const Sequence x = inputfmt::iwt::samples(in);
    const CoreIwt result = in.wide_samples ? run_core<std::int64_t>(x) : run_core<std::int32_t>(x);
    return iwt_header(in) + "single " + describe(result.single) + "\n" +
           (in.single_only ? "" : "five " + describe(result.five) + "\n");
}

/// @param[in] data an input of fuzz_iwt.
/// @return the same output, computed by the reference.
[[nodiscard]] inline std::string iwt_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::iwt::Input in = inputfmt::iwt::parse(data);
    if (in.every_signal) {
        return "exhaustive\n";
    }
    const Sequence x = inputfmt::iwt::samples(in);
    const Split split = reference_split(x);
    Sequence single = split.low;
    single.insert(single.end(), split.high.begin(), split.high.end());
    return iwt_header(in) + "single " + describe(single) + "\n" +
           (in.single_only ? "" : "five " + describe(reference_five(x)) + "\n");
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_IWT_HPP
