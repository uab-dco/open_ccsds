// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_frame, described once for the harness (parse) and for the case generator
// (serialize): the format of fuzz_band_interface (format_band_interface.hpp, bytes 0 to 30: the
// band, how it is coded and the policy of its segments) and one more byte:
//
//   31     kind     mod 5: 0 coded and decoded again; 1 the reconstruction of coefficients (the
//                   other fields are ignored); 2 a stream cut at many places; 3 the bytes that
//                   follow are decoded as the segments of the band (the policy of the first segment
//                   is that of the mode)
//   32...  stream   the bytes of kind 3
//
// Bytes past the end of the input read as zero.
#ifndef CCSDS122X0B2_FUZZ_FORMAT_FRAME_HPP
#define CCSDS122X0B2_FUZZ_FORMAT_FRAME_HPP

#include "format_band_interface.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::frame {

inline constexpr Field kKind{.offset = 31, .size = 1};
inline constexpr std::size_t kStreamOffset = 32;

struct Input : band::Input {
    unsigned kind = 0; ///< 0 to 4
    std::vector<std::uint8_t> stream;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    static_cast<band::Input &>(in) = band::parse(data);
    in.kind = static_cast<unsigned>(get(data, 0, kKind) % 5U);
    if (data.size() > kStreamOffset) {
        in.stream.assign(data.begin() + static_cast<std::ptrdiff_t>(kStreamOffset), data.end());
    }
    return in;
}

/// @param[in] in a case.
/// @return the bytes of the input file; parse(serialize(in)) is in.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    std::vector<std::uint8_t> out = band::serialize(in);
    put(out, 0, kKind, in.kind);
    out.resize(kStreamOffset, 0);
    out.insert(out.end(), in.stream.begin(), in.stream.end());
    return out;
}

} // namespace inputfmt::frame

#endif // CCSDS122X0B2_FUZZ_FORMAT_FRAME_HPP
