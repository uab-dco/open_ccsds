// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_tools_roundtrip, described once for the harness (parse) and for the case
// generator (serialize): what the command-line tools do, as a library call. The octets of the input
// file of the compressor are made from the samples of an input of format_encoder.hpp.
//
//   0      order     value % 2: 0 little endian octets, 1 big endian
//   1      word      the Output Word Size B, 1 + value % 8
//   2...   rest      an input of format_encoder.hpp (parameters and samples)
//
// Parsing never fails: bytes past the end of the input read as zero. Test code, not library code.
#ifndef CCSDS121X0B3_FUZZ_FORMAT_TOOLS_ROUNDTRIP_HPP
#define CCSDS121X0B3_FUZZ_FORMAT_TOOLS_ROUNDTRIP_HPP

#include "format_cursor.hpp"
#include "format_encoder.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::tools {

struct Input {
    bool big_endian = false;
    std::uint32_t word_size = 1;
    encoder::Input coded;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    spec::Cursor cursor(data);
    Input in;
    in.big_endian = cursor.next(spec::kByte) % 2U != 0U;
    in.word_size = 1U + static_cast<std::uint32_t>(cursor.next(spec::kByte) % 8U);
    in.coded = encoder::parse(cursor.rest());
    return in;
}

/// @param[in] big_endian the byte order.
/// @param[in] word_size B, 1 to 8.
/// @param[in] p valid parameters.
/// @param[in] samples at most encoder::kMaxSamples samples in the range of the parameters.
/// @return the bytes of an input.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(bool big_endian, std::uint32_t word_size,
                                                         const ccsds121::Params &p,
                                                         const std::vector<std::int64_t> &samples) {
    std::vector<std::uint8_t> out;
    spec::append(out, spec::kByte, big_endian ? 1U : 0U);
    spec::append(out, spec::kByte, word_size - 1U);
    const std::vector<std::uint8_t> rest = encoder::serialize(p, samples);
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

} // namespace inputfmt::tools

#endif // CCSDS121X0B3_FUZZ_FORMAT_TOOLS_ROUNDTRIP_HPP
