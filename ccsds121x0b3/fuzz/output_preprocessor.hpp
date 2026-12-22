// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_preprocessor defines for an input: text, so that expected outputs worked
// out by hand can be read and reviewed. The harness calls this function and checks properties;
// main/check_expected.cpp compares the same text with the files under sample/out/. Test code, not
// library code.
//
//   refused parameters   "invalid"
//   otherwise            one line per sample: "ref <x>" for a reference sample (which the coder
//                        takes uncoded), "d <delta>" for any other
#ifndef CCSDS121X0B3_FUZZ_OUTPUT_PREPROCESSOR_HPP
#define CCSDS121X0B3_FUZZ_OUTPUT_PREPROCESSOR_HPP

#include <ccsds121x0b3/core/predictor.hpp>

#include "format_preprocessor.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace testing121 {

/// @param[in] data an input of fuzz_preprocessor.
/// @return the output of the harness.
[[nodiscard]] inline std::string preprocessor_output(std::span<const std::uint8_t> data) {
    const inputfmt::preprocessor::Input in = inputfmt::preprocessor::parse(data);
    if (ccsds121::validate_params(in.params) != ccsds121::Status::Ok) {
        return "invalid\n";
    }
    ccsds121::Preprocessor preprocessor;
    preprocessor.init(in.params);
    std::string out;
    for (const std::int64_t x : in.samples) {
        const ccsds121::PreprocessedSample sample = preprocessor.process(x);
        out += sample.is_reference ? "ref " + std::to_string(x) + "\n"
                                   : "d " + std::to_string(sample.delta) + "\n";
    }
    return out;
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_OUTPUT_PREPROCESSOR_HPP
