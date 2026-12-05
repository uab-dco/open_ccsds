// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output of fuzz_shift for an input, computed with the core (`shift_output`) and by the
// definitions of 3.2 over the bignum (`shift_reference_output`). Test code, not library code.
//
//   every pair  "pairs", then one line per D, "D=dd" and 16 characters, '1' for each U from 0 to
//               15 that the standard allows with that D, and a last line "valid <count>".
//   samples     "shifts U D valid" with 1 or 0, then one line per sample:
//               "i=<I> up=<2^U I> t=<T> down=<[2^-D T]>".
#ifndef CCSDS122X1B1_FUZZ_OUTPUT_SHIFT_HPP
#define CCSDS122X1B1_FUZZ_OUTPUT_SHIFT_HPP

#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/shift_stage.hpp>

#include "bigint.hpp"
#include "format_shift.hpp"
#include "output_rounding.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace testing122x1 {

/// @param[in] downshift D, 0 to 15.
/// @param[in] valid a function that says whether (U, D) is allowed.
/// @return the line of the grid for that D, and the number of valid pairs in it.
template <typename Valid>
[[nodiscard]] inline std::string grid_line(unsigned downshift, const Valid &valid,
                                           unsigned &count) {
    std::string line =
        "D=" + std::string(downshift < 10 ? "0" : "") + std::to_string(downshift) + " ";
    for (unsigned upshift = 0; upshift < 16; ++upshift) {
        const bool ok = valid(upshift, downshift);
        count += ok ? 1U : 0U;
        line += ok ? '1' : '0';
    }
    return line + "\n";
}

/// @param[in] data an input of fuzz_shift.
/// @return the output of the harness, computed by the core.
[[nodiscard]] inline std::string shift_output(std::span<const std::uint8_t> data) {
    using namespace ccsds122x1;
    const inputfmt::shift::Input in = inputfmt::shift::parse(data);
    if (in.every_pair) {
        std::string out = "pairs\n";
        unsigned count = 0;
        const auto valid = [](unsigned up, unsigned down) {
            return validate_shifts(up, down) == Status::Ok;
        };
        for (unsigned downshift = 0; downshift < 16; ++downshift) {
            out += grid_line(downshift, valid, count);
        }
        return out + "valid " + std::to_string(count) + "\n";
    }
    std::string out = "shifts " + std::to_string(in.upshift) + " " + std::to_string(in.downshift) +
                      " " + (validate_shifts(in.upshift, in.downshift) == Status::Ok ? "1" : "0") +
                      "\n";
    for (const inputfmt::shift::Sample &sample : in.samples) {
        const std::int32_t up = upshift_sample(static_cast<std::int32_t>(sample.input), in.upshift);
        const std::int32_t down = downshift_sample(sample.transformed, in.downshift);
        out += "i=" + std::to_string(sample.input) + " up=" + std::to_string(up) +
               " t=" + std::to_string(sample.transformed) + " down=" + std::to_string(down) + "\n";
    }
    return out;
}

/// @param[in] data an input of fuzz_shift.
/// @return the same output, computed from the definitions.
[[nodiscard]] inline std::string shift_reference_output(std::span<const std::uint8_t> data) {
    const inputfmt::shift::Input in = inputfmt::shift::parse(data);
    if (in.every_pair) {
        std::string out = "pairs\n";
        unsigned count = 0;
        const auto valid = [](unsigned up, unsigned down) {
            return up <= 15U && down <= 15U && static_cast<int>(up) - static_cast<int>(down) <= 5;
        };
        for (unsigned downshift = 0; downshift < 16; ++downshift) {
            out += grid_line(downshift, valid, count);
        }
        return out + "valid " + std::to_string(count) + "\n";
    }
    const bool valid = static_cast<int>(in.upshift) - static_cast<int>(in.downshift) <= 5;
    std::string out = "shifts " + std::to_string(in.upshift) + " " + std::to_string(in.downshift) +
                      " " + (valid ? "1" : "0") + "\n";
    for (const inputfmt::shift::Sample &sample : in.samples) {
        const BigInt up = BigInt::from_int64(sample.input) * BigInt::pow2(in.upshift);
        const BigInt down =
            reference_tie_zero_shift(BigInt::from_int64(sample.transformed), in.downshift);
        out += "i=" + std::to_string(sample.input) + " up=" + up.to_string() +
               " t=" + std::to_string(sample.transformed) + " down=" + down.to_string() + "\n";
    }
    return out;
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_OUTPUT_SHIFT_HPP
