// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output that fuzz_mapper defines for an input: text, so that expected outputs worked out by
// hand can be read and reviewed. The harness calls this function and checks properties;
// main/check_expected.cpp compares the same text with the files under sample/out/. Test code, not
// library code.
//
//   map          "delta <delta> theta <theta>"
//   invert       "x <x> theta <theta>"
//   every        "every n up to 8"
#ifndef CCSDS121X0B3_FUZZ_OUTPUT_MAPPER_HPP
#define CCSDS121X0B3_FUZZ_OUTPUT_MAPPER_HPP

#include <ccsds121x0b3/core/mapper.hpp>

#include "format_mapper.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace testing121 {

/// @param[in] data an input of fuzz_mapper.
/// @return the output of the harness.
[[nodiscard]] inline std::string mapper_output(std::span<const std::uint8_t> data) {
    namespace format = inputfmt::mapper;
    const format::Input in = format::parse(data);
    if (in.mode == format::Mode::Every) {
        return "every n up to 8\n";
    }
    const std::string theta =
        std::to_string(ccsds121::theta(in.predicted(), in.resolution, in.sense));
    if (in.mode == format::Mode::Map) {
        const std::uint32_t delta =
            ccsds121::map_error(in.predicted(), in.sample(), in.resolution, in.sense);
        return "delta " + std::to_string(delta) + " theta " + theta + "\n";
    }
    const std::int64_t x =
        ccsds121::unmap_error(in.predicted(), in.delta(), in.resolution, in.sense);
    return "x " + std::to_string(x) + " theta " + theta + "\n";
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_OUTPUT_MAPPER_HPP
