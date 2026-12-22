// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the prediction error mapper (4.4) and its inverse (Green Book 5.4). Input format:
// format_mapper.hpp.
//
// Properties:
//   - the sample range and theta are those of 4.4;
//   - map_error gives what the equation of 4.4 gives, written out in literal121::map, and the
//     result is below 2^n;
//   - unmap_error inverts map_error, and map_error inverts unmap_error: for a predicted value the
//     mapping is a bijection between the 2^n samples and the 2^n values 0 to 2^n - 1 (checked for
//     all of them when n is at most 8, and in the neighborhoods of the range ends and of theta
//     otherwise).
//
// @req 4.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/core/mapper.hpp>
#include <devtool/fuzz.hpp>

#include "format_mapper.hpp"
#include "literal_primitives.hpp"
#include "output_mapper.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds121::Sense;
using testing121::require;

/// Checks one sample for one predicted value.
///
/// @param[in] predicted xhat.
/// @param[in] x the sample.
/// @param[in] n resolution.
/// @param[in] sense data sense.
void check_sample(std::int64_t predicted, std::int64_t x, std::uint32_t n, Sense sense) {
    const std::uint32_t delta = ccsds121::map_error(predicted, x, n, sense);
    require(std::int64_t{delta} == literal121::map(predicted, x, n, sense));
    require(std::uint64_t{delta} < (std::uint64_t{1} << (n % 64U)));
    require(ccsds121::unmap_error(predicted, delta, n, sense) == x);
}

/// Checks one preprocessed value for one predicted value.
///
/// @param[in] predicted xhat.
/// @param[in] delta a value below 2^n.
/// @param[in] n resolution.
/// @param[in] sense data sense.
void check_delta(std::int64_t predicted, std::uint32_t delta, std::uint32_t n, Sense sense) {
    const std::int64_t x = ccsds121::unmap_error(predicted, delta, n, sense);
    require(x >= literal121::x_min(n, sense) && x <= literal121::x_max(n, sense));
    require(ccsds121::map_error(predicted, x, n, sense) == delta);
}

/// Checks everything for one predicted value, for a small n: every sample, and that the mapped
/// values are all different (so, being 2^n of them below 2^n, they are all of them).
///
/// @param[in] predicted xhat.
/// @param[in] n resolution, at most 8.
/// @param[in] sense data sense.
void check_predicted_fully(std::int64_t predicted, std::uint32_t n, Sense sense) {
    std::vector<bool> seen(std::size_t{1} << n, false);
    for (std::int64_t x = literal121::x_min(n, sense); x <= literal121::x_max(n, sense); ++x) {
        check_sample(predicted, x, n, sense);
        const std::uint32_t delta = ccsds121::map_error(predicted, x, n, sense);
        require(!seen[delta]);
        seen[delta] = true;
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    namespace format = inputfmt::mapper;
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    const std::string output = testing121::mapper_output(input);
    if (in.mode == format::Mode::Every) {
        for (std::uint32_t n = 1; n <= 8U; ++n) {
            for (const Sense sense : {Sense::Unsigned, Sense::Signed}) {
                require(ccsds121::sample_min(n, sense) == literal121::x_min(n, sense));
                require(ccsds121::sample_max(n, sense) == literal121::x_max(n, sense));
                for (std::int64_t p = literal121::x_min(n, sense); p <= literal121::x_max(n, sense);
                     ++p) {
                    require(ccsds121::theta(p, n, sense) == literal121::literal_theta(p, n, sense));
                    check_predicted_fully(p, n, sense);
                    for (std::uint32_t delta = 0; delta < (std::uint32_t{1} << n); ++delta) {
                        check_delta(p, delta, n, sense);
                    }
                }
            }
        }
        return 0;
    }
    const std::int64_t predicted = in.predicted();
    require(ccsds121::theta(predicted, in.resolution, in.sense) ==
            literal121::literal_theta(predicted, in.resolution, in.sense));
    require(ccsds121::sample_min(in.resolution, in.sense) ==
            literal121::x_min(in.resolution, in.sense));
    require(ccsds121::sample_max(in.resolution, in.sense) ==
            literal121::x_max(in.resolution, in.sense));
    if (in.mode == format::Mode::Map) {
        check_sample(predicted, in.sample(), in.resolution, in.sense);
        require(output.starts_with("delta "));
    } else {
        check_delta(predicted, in.delta(), in.resolution, in.sense);
        require(output.starts_with("x "));
    }
    // The values around the ends of the range and around theta, whatever the input said.
    const std::int64_t t = literal121::literal_theta(predicted, in.resolution, in.sense);
    const std::int64_t lo = literal121::x_min(in.resolution, in.sense);
    const std::int64_t hi = literal121::x_max(in.resolution, in.sense);
    for (const std::int64_t base : {lo, hi, predicted - t, predicted + t}) {
        for (std::int64_t step = -2; step <= 2; ++step) {
            const std::int64_t x = base + step;
            if (x >= lo && x <= hi) {
                check_sample(predicted, x, in.resolution, in.sense);
            }
        }
    }
    const auto top = static_cast<std::int64_t>((std::uint64_t{1} << (in.resolution % 64U)) - 1U);
    for (const std::int64_t base : {std::int64_t{0}, top, 2 * t, 2 * t + 1}) {
        for (std::int64_t step = -2; step <= 2; ++step) {
            const std::int64_t delta = base + step;
            if (delta >= 0 && delta <= top) {
                check_delta(predicted, static_cast<std::uint32_t>(delta), in.resolution, in.sense);
            }
        }
    }
    return 0;
}
