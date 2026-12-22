// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_second_ext defines for an input: text, so that expected outputs worked out
// by hand can be read and reviewed. The harness calls this function and checks properties;
// main/check_expected.cpp compares the same text with the files under sample/out/. Test code, not
// library code.
//
//   pair     "gamma <gamma>", or "gamma saturated" when kGammaSaturated is returned
//   inverse  "beta <beta> ms <ms> first <delta_(2j-1)> second <delta_(2j)>", or the same followed
//            by " invalid" when either member does not fit in n bits
//   every    "every pair"
#ifndef CCSDS121X0B3_FUZZ_OUTPUT_SECOND_EXT_HPP
#define CCSDS121X0B3_FUZZ_OUTPUT_SECOND_EXT_HPP

#include <ccsds121x0b3/core/second_extension.hpp>

#include "format_second_ext.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace testing121 {

/// @param[in] data an input of fuzz_second_ext.
/// @return the output of the harness.
[[nodiscard]] inline std::string second_ext_output(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::second_ext;
    const format::Input in = format::parse(data);
    if (in.mode == format::Mode::Every) {
        return "every pair\n";
    }
    if (in.mode == format::Mode::Pair) {
        const std::uint64_t gamma = ccsds121::gamma_of_pair(in.first, in.second);
        return "gamma " +
               (gamma == ccsds121::kGammaSaturated ? std::string("saturated")
                                                   : std::to_string(gamma)) +
               "\n";
    }
    const ccsds121::GammaDecoding pair = ccsds121::pair_of_gamma(in.gamma);
    const std::uint64_t range = std::uint64_t{1} << in.resolution;
    const bool fits = pair.first < range && pair.second < range;
    return "beta " + std::to_string(pair.beta) + " ms " + std::to_string(pair.ms) + " first " +
           std::to_string(pair.first) + " second " + std::to_string(pair.second) +
           (fits ? "" : " invalid") + "\n";
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_OUTPUT_SECOND_EXT_HPP
