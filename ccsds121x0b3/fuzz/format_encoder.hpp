// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_encoder and fuzz_roundtrip, described once for the harnesses (parse) and
// for the case generator (serialize). The input of the block coder: parameters and the samples of
// the input, as the user gives them (the harness pads them to whole blocks).
//
//   0      mode      value % 2: 0 a raw record of parameters (which may be refused), 1 a coded one
//                    (format_params.hpp)
//   1-7    record    format_params.hpp
//   8-9    count     N = value % 4097 samples
//   10...  samples   records, each by its first byte (tag), until N samples are made (bytes past
//   the
//                    end of the input read as zero):
//                    tag % 4 = 0  absolute: 4 bytes follow, x = x_min + value % 2^n
//                    tag % 4 = 2  repeat: 1 byte follows, c: the previous sample again, c + 1
//                                 times (fewer at the end), and x_min first if there is none
//                    otherwise    step: 1 byte follows, a signed step s, and
//                                 x = x_min + (previous x - x_min + s) mod 2^n
//                    (the previous sample before the first one is x_min)
#ifndef CCSDS121X0B3_FUZZ_FORMAT_ENCODER_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_ENCODER_HPP

#include <ccsds121x0b3/core/params.hpp>

#include "format_cursor.hpp"
#include "format_params.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::encoder {

inline constexpr std::uint32_t kMaxSamples = 4096;

struct Input {
    ccsds121::Params params;
    std::vector<std::int64_t> samples; ///< N samples; empty when the parameters are refused
};

/// @param[in] p valid parameters.
/// @return the smallest sample value x_min.
[[nodiscard]] inline std::int64_t minimum(const ccsds121::Params &p) {
    return p.sense == ccsds121::Sense::Signed
               ? -static_cast<std::int64_t>(std::uint64_t{1} << ((p.resolution - 1U) % 64U))
               : 0;
}

/// @param[in] p valid parameters.
/// @return 2^n.
[[nodiscard]] inline std::int64_t range(const ccsds121::Params &p) {
    return static_cast<std::int64_t>(std::uint64_t{1} << (p.resolution % 64U));
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for; samples are only made when the parameters are valid.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    const auto mode = static_cast<std::uint8_t>(cursor.next(spec::kByte));
    in.params = mode % 2 == 0 ? params::parse_raw(cursor) : params::parse_coded(cursor);
    const auto count = static_cast<std::uint32_t>(cursor.next(spec::kHalf) % (kMaxSamples + 1U));
    if (ccsds121::validate_params(in.params) != ccsds121::Status::Ok) {
        return in;
    }
    const std::int64_t lowest = minimum(in.params);
    const std::int64_t size = range(in.params);
    std::int64_t previous = lowest;
    while (in.samples.size() < count) {
        const std::uint64_t tag = cursor.next(spec::kByte);
        if (tag % 4U == 0U) {
            previous = lowest + static_cast<std::int64_t>(cursor.next(spec::kWord) %
                                                          static_cast<std::uint64_t>(size));
        } else if (tag % 4U == 2U) {
            const std::uint64_t repeat = cursor.next(spec::kByte) + 1U;
            for (std::uint64_t i = 1; i < repeat && in.samples.size() + 1U < count; ++i) {
                in.samples.push_back(previous);
            }
        } else {
            const auto step = static_cast<std::int8_t>(cursor.next(spec::kByte));
            const std::int64_t shifted = (previous - lowest + step) % size;
            previous = lowest + (shifted < 0 ? shifted + size : shifted);
        }
        in.samples.push_back(previous);
    }
    return in;
}

/// @param[in] p valid parameters, with an unsigned sense when the preprocessor is absent.
/// @param[in] samples at most kMaxSamples samples in the range of the parameters.
/// @return the bytes of an input in the coded form that gives these samples (equal consecutive
///         samples are written as repeats).
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const ccsds121::Params &p,
                                                         const std::vector<std::int64_t> &samples) {
    require(samples.size() <= kMaxSamples);
    std::vector<std::uint8_t> out{1};
    params::append_coded(out, p);
    spec::append(out, spec::kHalf, samples.size());
    std::size_t i = 0;
    while (i < samples.size()) {
        const std::int64_t x = samples[i];
        require(x >= minimum(p) && x < minimum(p) + range(p));
        spec::append(out, spec::kByte, 0);
        spec::append(out, spec::kWord, static_cast<std::uint64_t>(x - minimum(p)));
        ++i;
        std::size_t same = 0;
        while (i + same < samples.size() && samples[i + same] == x) {
            ++same;
        }
        while (same != 0) { // a repeat record of c + 1 = 256 samples at most gives 255 more
            const std::size_t more = same < 256U ? same : 256U;
            spec::append(out, spec::kByte, 2);
            spec::append(out, spec::kByte, more - 1U);
            same -= more;
            i += more;
        }
    }
    return out;
}

/// @param[in] p any parameters.
/// @return the bytes of an input in the raw form, with no samples.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_raw(const ccsds121::Params &p) {
    std::vector<std::uint8_t> out{0};
    params::append_raw(out, p);
    spec::append(out, spec::kHalf, 0);
    return out;
}

} // namespace inputfmt::encoder

#endif // CCSDS121X0B3_FUZZ_FORMAT_ENCODER_HPP
