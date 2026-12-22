// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_decode, described once for the harness (parse) and for the case generator
// (serialize): parameters, the number of samples to decode, and a stream of any bits.
//
//   0      mode      value % 2: 0 a raw record of parameters (which may be refused), 1 a coded one
//                    (format_params.hpp)
//   1-7    record    format_params.hpp
//   8-9    count     N = value % 4097 samples to decode
//   10     trim      the stream ends (value % 8) bits before the end of its last byte
//   11...  stream    at most kMaxStreamBytes bytes
#ifndef CCSDS121X0B3_FUZZ_FORMAT_DECODE_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_DECODE_HPP

#include <ccsds121x0b3/core/params.hpp>

#include "format_cursor.hpp"
#include "format_params.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::decode {

inline constexpr std::size_t kMaxStreamBytes = 16384;

struct Input {
    ccsds121::Params params;
    std::uint32_t samples = 0U;
    std::vector<std::uint8_t> bytes;
    std::uint8_t trim = 0;
    /// @return the number of bits of the stream.
    [[nodiscard]] std::size_t bit_count() const {
        return bytes.empty() ? 0 : bytes.size() * 8 - trim;
    }
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    const auto mode = static_cast<std::uint8_t>(cursor.next(spec::kByte));
    in.params = mode % 2 == 0 ? params::parse_raw(cursor) : params::parse_coded(cursor);
    in.samples = static_cast<std::uint32_t>(cursor.next(spec::kHalf) % 4097U);
    in.trim = static_cast<std::uint8_t>(cursor.next(spec::kByte) % 8U);
    const std::span<const std::uint8_t> rest = cursor.rest();
    const std::size_t size = std::min(rest.size(), kMaxStreamBytes);
    in.bytes.assign(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(size));
    return in;
}

/// @param[in] p valid parameters.
/// @param[in] samples N, 0 to 4096.
/// @param[in] bytes the stream, at most kMaxStreamBytes bytes.
/// @param[in] trim 0 to 7.
/// @return the bytes of an input in the coded form.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const ccsds121::Params &p,
                                                         std::uint32_t samples,
                                                         const std::vector<std::uint8_t> &bytes,
                                                         std::uint8_t trim) {
    require(samples <= 4096U && bytes.size() <= kMaxStreamBytes && trim < 8U);
    std::vector<std::uint8_t> out{1};
    params::append_coded(out, p);
    spec::append(out, spec::kHalf, samples);
    spec::append(out, spec::kByte, trim);
    out.insert(out.end(), bytes.begin(), bytes.end());
    return out;
}

/// @param[in] p any parameters.
/// @return the bytes of an input in the raw form, with N = 1 and no stream.
[[nodiscard]] inline std::vector<std::uint8_t> serialize_raw(const ccsds121::Params &p) {
    std::vector<std::uint8_t> out{0};
    params::append_raw(out, p);
    spec::append(out, spec::kHalf, 1);
    spec::append(out, spec::kByte, 0);
    return out;
}

} // namespace inputfmt::decode

#endif // CCSDS121X0B3_FUZZ_FORMAT_DECODE_HPP
