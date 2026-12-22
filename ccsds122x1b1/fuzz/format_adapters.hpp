// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_adapters and fuzz_tools_roundtrip, described once for the harnesses (parse)
// and for the case generator (prefix). A small prefix says how the cube reaches the library (the
// raw layout) and which refusal to try; the rest is an input of format_cube.hpp (the 40 bytes of
// the parameters, byte 23 as the options of the 2D coder, and the samples), so that every case of
// the cube coder is also a case here.
//
//   0      layout    value % 4: 0 BSQ, 1 BIP, 2 BIL, 3 not a layout (refused)
//   1      bytes     value % 4: a sample of 1, 2 or 4 bytes; 3 is not a sample size (refused)
//   2      order     bit 0: big endian (else little endian)
//   3      flags     fuzz_adapters: bit 0 the raw cube is one byte short, bit 1 one byte long, bit
//   2
//                    one sample is outside the n bits, bit 3 the sample array is one short, bit 4
//                    the output is one byte short, bit 5 the compressed image is cut in half, bit 6
//                    the raw output is one byte short, bit 7 the compressed image is cut to one
//                    byte. fuzz_tools_roundtrip: bit 0 an option that does not exist, bit 1 a width
//                    of 16, bit 2 no --bands, bit 3 an option given twice, bit 4 the compressed
//                    image is cut, bit 5 the sample size is given on the command line.
//   4...   rest      an input of format_cube.hpp
//
// Bytes past the end of the input read as zero. Test code, not library code.
#ifndef CCSDS122X1B1_FUZZ_FORMAT_ADAPTERS_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_ADAPTERS_HPP

#include "format_cube.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::adapters {

inline constexpr std::size_t kPrefixBytes = 4;

/// What the prefix says.
struct Prefix {
    unsigned layout = 0;     ///< 0 BSQ, 1 BIP, 2 BIL
    unsigned size_code = 0;  ///< 0 to 3: 1, 2, 4 bytes, and 3 (not a size)
    bool big_endian = false; ///< the byte order
    unsigned flags = 0;      ///< what to try, see above
};

/// @param[in] data any input.
/// @return the prefix.
[[nodiscard]] inline Prefix parse_prefix(std::span<const std::uint8_t> data) {
    const auto at = [&data](std::size_t i) -> unsigned { return i < data.size() ? data[i] : 0U; };
    return Prefix{.layout = at(0) % 4U,
                  .size_code = at(1) % 4U,
                  .big_endian = (at(2) & 1U) != 0U,
                  .flags = at(3)};
}

/// @param[in] data any input.
/// @return the bytes after the prefix, at least the 40 of the parameters of format_cube.hpp.
[[nodiscard]] inline std::vector<std::uint8_t> parse_rest(std::span<const std::uint8_t> data) {
    std::vector<std::uint8_t> rest;
    if (data.size() > kPrefixBytes) {
        rest.assign(data.begin() + static_cast<std::ptrdiff_t>(kPrefixBytes), data.end());
    }
    rest.resize(std::max<std::size_t>(rest.size(), cube::kHeaderBytes), 0U);
    return rest;
}

/// @param[in] prefix the prefix.
/// @param[in] rest an input of format_cube.hpp.
/// @return the bytes of the input.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Prefix &prefix,
                                                         const std::vector<std::uint8_t> &rest) {
    std::vector<std::uint8_t> out = {static_cast<std::uint8_t>(prefix.layout),
                                     static_cast<std::uint8_t>(prefix.size_code),
                                     static_cast<std::uint8_t>(prefix.big_endian ? 1U : 0U),
                                     static_cast<std::uint8_t>(prefix.flags)};
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

} // namespace inputfmt::adapters

#endif // CCSDS122X1B1_FUZZ_FORMAT_ADAPTERS_HPP
