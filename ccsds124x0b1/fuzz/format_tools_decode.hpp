// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_tools_decode: a framed stream of any octets, as a file of the tools may
// hold it, and what the decompressor is told.
//
//   0-1    length    F that the decompressor is given, 1 to 65535; 0: it has to learn F
//   2      memory    only with length 0: the vector length that the memory is sized for,
//                    0: 40 (holds up to 64), 1: 1000, 2: 4096, 3: 65535 (taken modulo 4)
//   3...   stream    the framed stream (framing.hpp), up to the end
//
// At most max_vectors() output vectors of a stream are read, so that one input never takes long.
// Parsing never fails: bytes past the end read as zero.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_TOOLS_DECODE_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_TOOLS_DECODE_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::tools_decode {

inline constexpr Field kLength{.offset = 0, .size = 2};
inline constexpr Field kMemory{.offset = 2, .size = 1};
inline constexpr std::size_t kHeaderSize = 3;
static_assert(tiles(std::array{kLength, kMemory}, kHeaderSize));

inline constexpr std::size_t kMaxVectors = 512;
/// Bound on the memory vector length times the number of output vectors.
inline constexpr std::size_t kMaxWork = std::size_t{1} << 22U;

struct Input {
    std::uint32_t length = 0;  ///< F given to the decompressor, or 0
    std::uint32_t largest = 0; ///< the vector length that the memory is sized for
    std::span<const std::uint8_t> stream;

    /// @return the most output vectors that are read.
    [[nodiscard]] std::size_t max_vectors() const {
        return std::min<std::size_t>(kMaxVectors, kMaxWork / largest);
    }
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty; it must outlive the result.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    constexpr std::uint32_t kSizes[] = {40, 1000, 4096, 65535};
    Input in;
    in.length = static_cast<std::uint32_t>(get(data, 0, kLength));
    in.largest = in.length != 0 ? in.length : kSizes[get(data, 0, kMemory) % 4];
    const Region stream = tail_region(data.size(), kHeaderSize);
    in.stream = data.subspan(stream.start, stream.size);
    return in;
}

/// Builds the bytes of an input, for the case generator.
///
/// @param[in] length F given to the decompressor, or 0.
/// @param[in] memory 0 to 3, see above; used only with length 0.
/// @param[in] stream the framed stream.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> build(std::uint32_t length, unsigned memory,
                                                     const std::vector<std::uint8_t> &stream) {
    std::vector<std::uint8_t> bytes;
    put(bytes, 0, kLength, length);
    put(bytes, 0, kMemory, memory);
    bytes.insert(bytes.end(), stream.begin(), stream.end());
    return bytes;
}

} // namespace inputfmt::tools_decode

#endif // CCSDS124X0B1_FUZZ_FORMAT_TOOLS_DECODE_HPP
