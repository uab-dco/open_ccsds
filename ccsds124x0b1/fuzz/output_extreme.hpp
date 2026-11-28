// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_extreme defines for an input, as text: one line per cycle, the number of
// bits of o_t. The vectors are too long to be written out, and the harness holds their bits
// against the reference model. Test code, not library code.
#ifndef CCSDS124X0B1_FUZZ_OUTPUT_EXTREME_HPP
#define CCSDS124X0B1_FUZZ_OUTPUT_EXTREME_HPP

#include "format_encoder.hpp"
#include "format_extreme.hpp"
#include "output_library.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing124 {

/// @param[in] data an input of fuzz_extreme.
/// @return the output of the harness.
[[nodiscard]] inline std::string extreme_output(std::span<const std::uint8_t> data) {
    const std::vector<std::uint8_t> run = inputfmt::extreme::to_encoder_input(data);
    std::string out;
    for (const Packet &packet : library_packets(inputfmt::encoder::parse(run))) {
        out += std::to_string(packet.bits) + "\n";
    }
    return out;
}

} // namespace testing124

#endif // CCSDS124X0B1_FUZZ_OUTPUT_EXTREME_HPP
