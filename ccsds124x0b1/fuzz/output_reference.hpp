// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_encoder_reference defines for an input: that of fuzz_encoder
// (output_encoder.hpp), which here must also be, byte for byte, what the independent reference
// model (reference_model.hpp) gives. The first difference is reported before aborting. Test code,
// not library code.
#ifndef CCSDS124X0B1_FUZZ_OUTPUT_REFERENCE_HPP
#define CCSDS124X0B1_FUZZ_OUTPUT_REFERENCE_HPP

#include "format_encoder.hpp"
#include "output_encoder.hpp"
#include "reference_model.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>

namespace testing124 {

/// Says where the two compressors first differ.
///
/// @param[in] in the input that was run.
/// @param[in] core the output of the core.
/// @param[in] model the output of the reference model.
inline void report_reference_difference(const inputfmt::encoder::Input &in, const std::string &core,
                                        const std::string &model) {
    std::size_t at = 0;
    while (at < core.size() && at < model.size() && core[at] == model[at]) {
        ++at;
    }
    std::size_t line = 0;
    std::size_t column = 0;
    for (std::size_t i = 0; i < at; ++i) {
        column = core[i] == '\n' ? 0 : column + 1;
        line += core[i] == '\n' ? 1U : 0U;
    }
    static_cast<void>(std::fprintf(
        stderr,
        "core and reference model differ: F = %u, cycle %zu (from 0, refused ones counted), bit "
        "%zu of the line; the core gives %zu bytes, the model %zu\n",
        static_cast<unsigned>(in.length), line, column, core.size(), model.size()));
}

/// @param[in] data an input in the format of fuzz_encoder.
/// @return the output of the harness; aborts when the two compressors differ.
[[nodiscard]] inline std::string reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::encoder::Input in = inputfmt::encoder::parse(data);
    const std::string core = encoder_output(data);
    const std::string model = ccsds124ref::output_text(in);
    if (core != model) {
        report_reference_difference(in, core, model);
    }
    require(core == model);
    return core;
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_OUTPUT_REFERENCE_HPP
