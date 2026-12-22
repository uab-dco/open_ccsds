// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_hybrid_decoder, described once for the harness (parse) and for the case
// generator (serialize).
//
//   parameters  17 bytes   the parameter record of format_hybrid_sequence.hpp
//   tail        rest       the compressed stream that is decoded from its end, at most 2^20
//                          bytes (more are ignored). Bytes past the end of the input read as
//                          zero for the parameters.
#ifndef CCSDS123X0B2_FUZZ_FORMAT_HYBRID_DECODER_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_HYBRID_DECODER_HPP

#include "format_hybrid_sequence.hpp"

#include <algorithm>

namespace inputfmt::hybrid_decoder {

inline constexpr std::size_t kMaxStream = std::size_t{1} << 20U;

struct Input {
    hybrid_sequence::Params params;
    std::vector<std::uint8_t> stream;
    bool operator==(const Input &) const = default;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the parameters and the stream.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.params = hybrid_sequence::parse_params(data);
    const Region tail = tail_region(data.size(), hybrid_sequence::kParamsSize);
    const std::size_t size = std::min(tail.size, kMaxStream);
    in.stream.assign(data.begin() + static_cast<std::ptrdiff_t>(tail.start),
                     data.begin() + static_cast<std::ptrdiff_t>(tail.start + size));
    return in;
}

/// @param[in] in an input with a stream of at most kMaxStream bytes.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.stream.size() <= kMaxStream);
    std::vector<std::uint8_t> out;
    hybrid_sequence::put_params(out, in.params);
    out.insert(out.end(), in.stream.begin(), in.stream.end());
    return out;
}

} // namespace inputfmt::hybrid_decoder

#endif // CCSDS123X0B2_FUZZ_FORMAT_HYBRID_DECODER_HPP
