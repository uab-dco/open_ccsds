// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_SAMPLE_IO_HPP
#define COMMON_SAMPLE_IO_HPP

// Sample I/O: reading and writing the fixed-length aligned multibyte samples (1, 2 and 4 bytes,
// signed or unsigned, big or little endian) in which images are stored in files and memory.
// Unrelated to the bit-level streams of bit_reader.hpp and bit_writer.hpp.
//
// Every function resolves sample type and byte order at compile time. The results do not depend
// on the endianness of the host and no alignment is required of the byte buffers. There is no heap
// use: callers provide all memory.

#include <common/byte_order.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace common {

/// Byte order of the multibyte samples in a byte buffer.
enum class ByteOrder : std::uint8_t {
    Big,    ///< Most significant byte first (CCSDS and network order).
    Little, ///< Least significant byte first.
};

/// True for the six sample types supported by this header.
template <typename T>
inline constexpr bool is_sample_type_v =
    std::is_same_v<T, std::uint8_t> || std::is_same_v<T, std::int8_t> ||
    std::is_same_v<T, std::uint16_t> || std::is_same_v<T, std::int16_t> ||
    std::is_same_v<T, std::uint32_t> || std::is_same_v<T, std::int32_t>;

namespace internal {

/// Byte order as the standard library names it. A variable, not a function, because it is only
/// ever needed at compile time.
template <ByteOrder Order>
inline constexpr std::endian kWire =
    Order == ByteOrder::Big ? std::endian::big : std::endian::little;

} // namespace internal

/// Reads one sample.
///
/// Values are converted exactly: signed samples are two's complement, so 0xFF 0xFE read as
/// int16_t big endian is -2.
///
/// @tparam T sample type: uint8_t, int8_t, uint16_t, int16_t, uint32_t or int32_t.
/// @tparam Order byte order of the sample in memory.
/// @param[in] src address of the first of sizeof(T) readable bytes. Any alignment. Must not be
/// null.
/// @return the sample value.
template <typename T, ByteOrder Order>
[[nodiscard]] inline T get_sample(const std::uint8_t *src) noexcept {
    static_assert(is_sample_type_v<T>, "unsupported sample type");
    using U = std::make_unsigned_t<T>;
    return std::bit_cast<T>(internal::load_unsigned<internal::kWire<Order>, U>(src));
}

/// Writes one sample. Mirror of get_sample.
///
/// @tparam T sample type: uint8_t, int8_t, uint16_t, int16_t, uint32_t or int32_t.
/// @tparam Order byte order of the sample in memory.
/// @param[out] dst address of the first of sizeof(T) writable bytes. Any alignment. Must not be
/// null.
/// @param[in] value sample to store.
template <typename T, ByteOrder Order> inline void put_sample(std::uint8_t *dst, T value) noexcept {
    static_assert(is_sample_type_v<T>, "unsupported sample type");
    using U = std::make_unsigned_t<T>;
    internal::store_unsigned<internal::kWire<Order>, U>(dst, std::bit_cast<U>(value));
}

/// Reads a run of consecutive samples.
///
/// Converts min(src.size() / sizeof(T), dst.size()) samples. A trailing partial sample in src (when
/// src.size() is not a multiple of sizeof(T)) is ignored, and elements of dst beyond the converted
/// ones are left untouched. Neither is an error; compare the return value with the expected count.
/// The loop is a plain counted loop over independent elements, so the compiler can vectorize the
/// byte swap.
///
/// @tparam T sample type: uint8_t, int8_t, uint16_t, int16_t, uint32_t or int32_t.
/// @tparam Order byte order of the samples in src.
/// @param[in] src bytes holding the samples. Any alignment. May be empty.
/// @param[out] dst destination for the converted samples. May be empty. Must not overlap src.
/// @return number of samples converted, which is also the number of leading elements of dst
///         written.
template <typename T, ByteOrder Order>
inline std::size_t read_samples(std::span<const std::uint8_t> src, std::span<T> dst) noexcept {
    static_assert(is_sample_type_v<T>, "unsupported sample type");
    const std::size_t count = std::min(src.size() / sizeof(T), dst.size());
    for (std::size_t i = 0; i < count; ++i) {
        dst[i] = get_sample<T, Order>(src.data() + i * sizeof(T));
    }
    return count;
}

/// Writes a run of consecutive samples. Mirror of read_samples.
///
/// Converts min(src.size(), dst.size() / sizeof(T)) samples. A trailing partial sample's worth of
/// room in dst is left untouched, and so are the elements of src beyond the converted ones.
///
/// @tparam T sample type: uint8_t, int8_t, uint16_t, int16_t, uint32_t or int32_t.
/// @tparam Order byte order of the samples written to dst.
/// @param[in] src samples to store. May be empty.
/// @param[out] dst destination bytes. Any alignment. May be empty. Must not overlap src.
/// @return number of samples converted, which is also the number of samples fully written, that is
///         sizeof(T) times this many leading bytes of dst.
template <typename T, ByteOrder Order>
inline std::size_t write_samples(std::span<const T> src, std::span<std::uint8_t> dst) noexcept {
    static_assert(is_sample_type_v<T>, "unsupported sample type");
    const std::size_t count = std::min(src.size(), dst.size() / sizeof(T));
    for (std::size_t i = 0; i < count; ++i) {
        put_sample<T, Order>(dst.data() + i * sizeof(T), src[i]);
    }
    return count;
}

} // namespace common

#endif // COMMON_SAMPLE_IO_HPP
