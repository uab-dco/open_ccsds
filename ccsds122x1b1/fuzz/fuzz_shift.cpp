// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the upshift and downshift stages and the identity transform (core/shift_stage.hpp,
// core/identity_transform.hpp, validate_shifts of core/cube_params.hpp). Input format:
// format_shift.hpp.
//
// Properties:
//   - the output of the core equals the output of the definitions of 3.2 (equations 11 and 13,
//     with [x] of equation 7);
//   - U and D are allowed exactly when both are 0 to 15 and U - D is at most 5: 201 of the 256
//     pairs (every pair, and a margin of values above 15);
//   - the upshifted sample is 2^U times the sample, and equation 12 returns the sample;
//   - the downshift is the nearest integer, an exact half toward zero: the error is at most
//     2^(D-1), the result of -T is minus the result of T, it does not decrease with T, it is T
//     for D = 0, and the bit depth drops by at least D - 1 bits (3.2.3 note 2);
//   - the vector forms equal the sample forms; the identity transform copies, for both sample
//     types.
//
// @req 3.2.1, 3.2.2, 3.2.3, 4.3.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/cube_params.hpp>
#include <ccsds122x1b1/core/identity_transform.hpp>
#include <ccsds122x1b1/core/shift_stage.hpp>
#include <devtool/fuzz.hpp>

#include "format_shift.hpp"
#include "output_shift.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

namespace {

using ccsds122x1::ArrayView;
using ccsds122x1::Status;
using testing122x1::require;

/// @param[in] value any value.
/// @return the smallest number of bits of a signed integer that holds it.
unsigned signed_bits(std::int64_t value) {
    unsigned bits = 1;
    while (!testing122x1::BigInt::from_int64(value).fits_signed(bits)) {
        ++bits;
    }
    return bits;
}

/// The range of the samples of an image (equations 9 and 10), at and next to its ends.
///
/// @param[in] depth n.
/// @param[in] is_signed whether the samples are signed.
void check_range(unsigned depth, bool is_signed) {
    const std::int64_t smallest = is_signed ? -testing122x1::pow2_i64(depth - 1U) : 0;
    const std::int64_t largest =
        is_signed ? testing122x1::pow2_i64(depth - 1U) - 1 : testing122x1::pow2_i64(depth) - 1;
    require(ccsds122x1::sample_in_range(smallest, depth, is_signed));
    require(ccsds122x1::sample_in_range(largest, depth, is_signed));
    require(!ccsds122x1::sample_in_range(smallest - 1, depth, is_signed));
    require(!ccsds122x1::sample_in_range(largest + 1, depth, is_signed));
}

/// Every pair of shifts, and values around the limits.
void check_pairs() {
    unsigned valid = 0;
    for (unsigned upshift = 0; upshift < 40; ++upshift) {
        for (unsigned downshift = 0; downshift < 40; ++downshift) {
            const bool expected = upshift <= 15U && downshift <= 15U && upshift <= downshift + 5U;
            require((ccsds122x1::validate_shifts(upshift, downshift) == Status::Ok) == expected);
            valid += expected ? 1U : 0U;
        }
    }
    require(valid == 201U);
    for (unsigned depth = 1; depth <= 16; ++depth) {
        check_range(depth, false);
        check_range(depth, true);
    }
}

/// The properties of the downshift of one sample.
///
/// @param[in] transformed T.
/// @param[in] downshift D.
void check_downshift(std::int64_t transformed, unsigned downshift) {
    const std::int32_t down = ccsds122x1::downshift_sample(transformed, downshift);
    require(downshift != 0 || down == transformed);
    require(ccsds122x1::downshift_sample(-transformed, downshift) == -down);
    require(ccsds122x1::downshift_sample(transformed + 1, downshift) >= down);
    if (downshift > 0) {
        const std::int64_t twice_error =
            2 * (static_cast<std::int64_t>(down) * testing122x1::pow2_i64(downshift) - transformed);
        require(std::abs(twice_error) <= testing122x1::pow2_i64(downshift));
        const unsigned bits = signed_bits(transformed);
        const unsigned kept = bits > downshift ? bits - downshift + 1U : 1U;
        require(signed_bits(down) <= std::max(kept, 1U));
        require(downshift != 1U || bits == 1U || signed_bits(down) <= bits - 1U);
    }
    require(ccsds122x1::inverse_downshift_sample(down, downshift) ==
            static_cast<std::int64_t>(down) * testing122x1::pow2_i64(downshift));
}

/// The properties of the upshift of one sample.
///
/// @param[in] sample I.
/// @param[in] upshift U.
void check_upshift(std::int32_t sample, unsigned upshift) {
    const std::int32_t up = ccsds122x1::upshift_sample(sample, upshift);
    require(static_cast<std::int64_t>(up) ==
            static_cast<std::int64_t>(sample) * testing122x1::pow2_i64(upshift));
    require(ccsds122x1::inverse_upshift_sample(up, upshift) == sample);
}

/// The vector forms and the identity transform.
///
/// @param[in] in the input.
void check_vectors(const inputfmt::shift::Input &in) {
    std::vector<std::int32_t> samples;
    std::vector<std::int64_t> transformed;
    for (const inputfmt::shift::Sample &sample : in.samples) {
        samples.push_back(static_cast<std::int32_t>(sample.input));
        transformed.push_back(sample.transformed);
    }
    std::vector<std::int32_t> up(samples.size());
    ccsds122x1::upshift_samples(ArrayView<const std::int32_t>(samples.data(), samples.size()),
                                ArrayView<std::int32_t>(up.data(), up.size()), in.upshift);
    std::vector<std::int32_t> down(samples.size());
    ccsds122x1::downshift_samples(
        ArrayView<const std::int64_t>(transformed.data(), transformed.size()),
        ArrayView<std::int32_t>(down.data(), down.size()), in.downshift);
    std::vector<std::int32_t> copy32(samples.size());
    std::vector<std::int64_t> copy64(samples.size());
    ccsds122x1::identity_transform(ArrayView<const std::int32_t>(up.data(), up.size()),
                                   ArrayView<std::int32_t>(copy32.data(), copy32.size()));
    ccsds122x1::identity_transform(ArrayView<const std::int32_t>(up.data(), up.size()),
                                   ArrayView<std::int64_t>(copy64.data(), copy64.size()));
    for (std::size_t i = 0; i < samples.size(); ++i) {
        require(up[i] == ccsds122x1::upshift_sample(samples[i], in.upshift));
        require(down[i] == ccsds122x1::downshift_sample(transformed[i], in.downshift));
        require(copy32[i] == up[i] && copy64[i] == up[i]);
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::shift_output(input) == testing122x1::shift_reference_output(input));
    const inputfmt::shift::Input in = inputfmt::shift::parse(input);
    if (in.every_pair) {
        check_pairs();
        return 0;
    }
    check_range(in.depth, in.is_signed);
    for (const inputfmt::shift::Sample &sample : in.samples) {
        require(ccsds122x1::sample_in_range(sample.input, in.depth, in.is_signed));
        check_upshift(static_cast<std::int32_t>(sample.input), in.upshift);
        check_downshift(sample.transformed, in.downshift);
    }
    check_vectors(in);
    return 0;
}
