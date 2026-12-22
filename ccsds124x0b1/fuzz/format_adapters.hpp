// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_adapters: a buffer size for the sink, a vector length, a list of
// operations on the bit streams and the bytes that are read.
//
//   0-1    capacity  bytes of the buffer of the sink, taken modulo kCapacities
//   2-3    length    F of the octet layout: 1 + (value % 65535)
//   4      n         bytes of the operations, clamped to what is left
//   5...   ops       for the sink, one write per 5 bytes (leftover bytes unused): count = byte 0
//                    modulo 33, value = bytes 1 to 4 (big endian) modulo 2^count. For the
//                    source, one operation per byte: count = (byte & 0x7F) modulo 33; with bit 7
//                    set it only peeks, else it peeks and skips.
//   ...    stream    up to the end of the input: what the source reads. Its first ceil(F / 8)
//                    bytes, zeros past its end, are also the octets of one vector.
//
// Numbers are little endian unless said. Parsing never fails: bytes past the end read as zero.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_ADAPTERS_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_ADAPTERS_HPP

#include "../../common/fuzz/format_field.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::adapters {

inline constexpr Field kCapacity{.offset = 0, .size = 2};
inline constexpr Field kLength{.offset = 2, .size = 2};
inline constexpr Field kOperations{.offset = 4, .size = 1};
inline constexpr std::size_t kHeaderSize = 5;
static_assert(tiles(std::array{kCapacity, kLength, kOperations}, kHeaderSize));

inline constexpr std::size_t kCapacities = 600;
inline constexpr std::uint32_t kLargestLength = 65535;

struct Input {
    std::size_t capacity = 0;
    std::uint32_t length = 1; ///< F, 1 to 65535
    std::span<const std::uint8_t> ops;
    std::span<const std::uint8_t> stream;
};

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty; it must outlive the result.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.capacity = static_cast<std::size_t>(get(data, 0, kCapacity)) % kCapacities;
    in.length = 1U + static_cast<std::uint32_t>(get(data, 0, kLength) % kLargestLength);
    const Region ops = prefixed_region(data, 0, kOperations);
    in.ops = data.subspan(ops.start, ops.size);
    const Region stream = tail_region(data.size(), ops.start + ops.size);
    in.stream = data.subspan(stream.start, stream.size);
    return in;
}

/// Builds the bytes of an input, for the case generator.
///
/// @param[in] capacity the buffer of the sink, below kCapacities.
/// @param[in] length F, 1 to 65535.
/// @param[in] ops at most 255 bytes of operations.
/// @param[in] stream what the source reads.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> build(std::size_t capacity, std::uint32_t length,
                                                     const std::vector<std::uint8_t> &ops,
                                                     const std::vector<std::uint8_t> &stream) {
    require(capacity < kCapacities && length >= 1 && length <= kLargestLength && ops.size() <= 255);
    std::vector<std::uint8_t> bytes;
    put(bytes, 0, kCapacity, capacity);
    put(bytes, 0, kLength, length - 1);
    put(bytes, 0, kOperations, ops.size());
    bytes.insert(bytes.end(), ops.begin(), ops.end());
    bytes.insert(bytes.end(), stream.begin(), stream.end());
    return bytes;
}

} // namespace inputfmt::adapters

#endif // CCSDS124X0B1_FUZZ_FORMAT_ADAPTERS_HPP
