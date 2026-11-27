// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_RAW_IMAGE_HPP
#define CCSDS123X0B2_RAW_IMAGE_HPP

// Software library (C++23). Raw images in memory, as raw sample files hold them: the NX * NY * NZ
// samples and nothing else, each in 1, 2 or 4 bytes. This format is a choice of this library; the
// sample order of a raw image is independent of the encoding order of 5.4.2.

#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <common/sample_io.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace ccsds123 {

/// Order of the samples of a raw image, from the fastest to the slowest coordinate.
enum class SampleLayout : std::uint8_t {
    Bsq, ///< band sequential: x, then y, then z
    Bip, ///< band interleaved by pixel: z, then x, then y
    Bil, ///< band interleaved by line: x, then z, then y
};

/// How the samples of a raw image are stored. A signed sample is stored in two's complement over
/// all the bytes of its container (sign extended); an unsigned one with zeros above it.
struct RawFormat {
    SampleLayout layout = SampleLayout::Bsq;
    common::ByteOrder byte_order = common::ByteOrder::Big;
    std::uint8_t bytes_per_sample = 2; ///< 1, 2 or 4, with at least D bits
};

/// @param[in] dynamic_range D, 2 to 32.
/// @return the smallest container, in bytes, that holds D bits: 1, 2 or 4.
[[nodiscard]] constexpr std::uint8_t smallest_sample_bytes(unsigned dynamic_range) noexcept {
    if (dynamic_range <= 8U) {
        return 1U;
    }
    return dynamic_range <= 16U ? 2U : 4U;
}

/// @param[in] image a valid image.
/// @param[in] format a raw format with any values.
/// @return whether the format can hold the samples of the image.
[[nodiscard]] inline bool is_valid_raw_format(const ImageParams &image,
                                              const RawFormat &format) noexcept {
    const unsigned bytes = format.bytes_per_sample;
    return (bytes == 1U || bytes == 2U || bytes == 4U) && 8U * bytes >= image.dynamic_range &&
           (format.layout == SampleLayout::Bsq || format.layout == SampleLayout::Bip ||
            format.layout == SampleLayout::Bil) &&
           (format.byte_order == common::ByteOrder::Big ||
            format.byte_order == common::ByteOrder::Little);
}

/// @param[in] image a valid image.
/// @param[in] format a valid raw format for it.
/// @return the size of the raw image in bytes, at most 2^50.
[[nodiscard]] inline std::uint64_t raw_image_size(const ImageParams &image,
                                                  const RawFormat &format) noexcept {
    return std::uint64_t{image.nx} * image.ny * image.nz * format.bytes_per_sample;
}

/// @param[in] image a valid image.
/// @param[in] layout a layout.
/// @param[in] at coordinates inside the image.
/// @return the number of samples that precede the sample in a raw image of that layout.
[[nodiscard]] inline std::uint64_t raw_sample_index(const ImageParams &image, SampleLayout layout,
                                                    const Position &at) noexcept {
    switch (layout) {
    case SampleLayout::Bip:
        return (std::uint64_t{at.y} * image.nx + at.x) * image.nz + at.z;
    case SampleLayout::Bil:
        return (std::uint64_t{at.y} * image.nz + at.z) * image.nx + at.x;
    default: // SampleLayout::Bsq
        break;
    }
    return (std::uint64_t{at.z} * image.ny + at.y) * image.nx + at.x;
}

namespace internal {

/// @tparam Order byte order of the sample.
/// @param[in] bytes the container of one sample.
/// @param[in] size its size: 1, 2 or 4.
/// @param[in] is_signed whether the container holds a signed value.
/// @return the value of the container.
template <common::ByteOrder Order>
[[nodiscard]] Sample load_container(const std::uint8_t *bytes, unsigned size,
                                    bool is_signed) noexcept {
    if (size == 1U) {
        return is_signed ? Sample{common::get_sample<std::int8_t, Order>(bytes)}
                         : Sample{common::get_sample<std::uint8_t, Order>(bytes)};
    }
    if (size == 2U) {
        return is_signed ? Sample{common::get_sample<std::int16_t, Order>(bytes)}
                         : Sample{common::get_sample<std::uint16_t, Order>(bytes)};
    }
    return is_signed ? Sample{common::get_sample<std::int32_t, Order>(bytes)}
                     : Sample{common::get_sample<std::uint32_t, Order>(bytes)};
}

/// @tparam Order byte order of the sample.
/// @param[out] bytes the container of one sample.
/// @param[in] size its size: 1, 2 or 4.
/// @param[in] value a value that fits the container, signed or unsigned.
template <common::ByteOrder Order>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): size and value, as in load_container
void store_container(std::uint8_t *bytes, unsigned size, Sample value) noexcept {
    // The conversions keep the low bits, which for a negative value are its two's complement.
    const auto bits = static_cast<std::uint64_t>(value);
    if (size == 1U) {
        common::put_sample<std::uint8_t, Order>(bytes, static_cast<std::uint8_t>(bits));
    } else if (size == 2U) {
        common::put_sample<std::uint16_t, Order>(bytes, static_cast<std::uint16_t>(bits));
    } else {
        common::put_sample<std::uint32_t, Order>(bytes, static_cast<std::uint32_t>(bits));
    }
}

/// A raw image as the image source of the compression pipeline.
class RawImageSource {
  public:
    /// @param[in] image a valid image.
    /// @param[in] format a valid raw format for it.
    /// @param[in] bytes the raw image, raw_image_size() bytes; it must outlive this object.
    RawImageSource(const ImageParams &image, const RawFormat &format,
                   std::span<const std::uint8_t> bytes) noexcept
        : image_(image), format_(format), bytes_(bytes) {}

    /// @param[in] at coordinates inside the image.
    /// @return the value of the sample's container, which may be outside the dynamic range.
    [[nodiscard]] Sample read(const Position &at) const noexcept {
        const auto offset = static_cast<std::size_t>(raw_sample_index(image_, format_.layout, at) *
                                                     format_.bytes_per_sample);
        const std::uint8_t *const container = bytes_.subspan(offset).data();
        return format_.byte_order == common::ByteOrder::Big
                   ? load_container<common::ByteOrder::Big>(container, format_.bytes_per_sample,
                                                            image_.signed_samples)
                   : load_container<common::ByteOrder::Little>(container, format_.bytes_per_sample,
                                                               image_.signed_samples);
    }

  private:
    ImageParams image_;
    RawFormat format_;
    std::span<const std::uint8_t> bytes_;
};

/// A raw image as the image sink of the decompression pipeline.
class RawImageSink {
  public:
    /// @param[in] image a valid image.
    /// @param[in] format a valid raw format for it.
    /// @param[out] bytes the raw image, raw_image_size() bytes; it must outlive this object.
    RawImageSink(const ImageParams &image, const RawFormat &format,
                 std::span<std::uint8_t> bytes) noexcept
        : image_(image), format_(format), bytes_(bytes) {}

    /// @param[in] at coordinates inside the image.
    /// @param[in] value a sample inside the dynamic range.
    void write(const Position &at, Sample value) noexcept {
        const auto offset = static_cast<std::size_t>(raw_sample_index(image_, format_.layout, at) *
                                                     format_.bytes_per_sample);
        std::uint8_t *const container = bytes_.subspan(offset).data();
        if (format_.byte_order == common::ByteOrder::Big) {
            store_container<common::ByteOrder::Big>(container, format_.bytes_per_sample, value);
        } else {
            store_container<common::ByteOrder::Little>(container, format_.bytes_per_sample, value);
        }
    }

  private:
    ImageParams image_;
    RawFormat format_;
    std::span<std::uint8_t> bytes_;
};

} // namespace internal

} // namespace ccsds123

#endif // CCSDS123X0B2_RAW_IMAGE_HPP
