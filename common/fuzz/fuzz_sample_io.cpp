// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: sample I/O for all six sample types and both byte orders, compared with a
// byte-by-byte reference that composes values by plain arithmetic.
//
// Input format (the layout is defined once, for parsing and for the sample generator, in
// format_sample_io.hpp):
//   byte 0         offset: the sample bytes start at byte offset % 8 of an internal buffer, to
//                  exercise unaligned access
//   byte 1         destination size selector d: the destination of read_samples has
//                  d % (count + 2) elements, where count = whole samples available
//   byte 2         spare room r: the destination of write_samples has r % 3 spare bytes
//                  beyond the samples (which must stay untouched), and, for r >= 3, room for
//                  one sample less than available (so the count is limited by the room)
//   rest           the sample bytes (arbitrary; a trailing partial sample is allowed)
// Properties, for each type and byte order: get_sample and read_samples equal the reference
// values; the returned counts are min(available, room); elements and bytes beyond the converted
// range are untouched; put_sample and write_samples reproduce the original bytes (round trip);
// write_samples of reference-decoded values equals the input bytes.
#include <common/analyzer.hpp>
#include <common/sample_io.hpp>
#include <devtool/fuzz.hpp>

#include "bitio_reference.hpp"
#include "format_sample_io.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <vector>

namespace {

struct Params {
    std::vector<std::uint8_t> storage;
    std::size_t offset;
    unsigned d;
    unsigned r;
};

/// The bytes under test and what the reference says about them.
template <typename T, common::ByteOrder Order> struct View {
    static constexpr unsigned kWidth = sizeof(T);
    // cppcheck-suppress knownConditionTrueFalse ; one value per template instantiation
    static constexpr bool kBig = Order == common::ByteOrder::Big;
    const std::uint8_t *bytes;
    std::size_t byte_count;
    std::size_t count; // whole samples available

    [[nodiscard]] long long expected(std::size_t i) const {
        return ref::sample_value(bytes + i * kWidth, kWidth, kBig, std::is_signed_v<T>);
    }
};

template <typename T, common::ByteOrder Order> void check_get(const View<T, Order> &v) {
    for (std::size_t i = 0; i < v.count; ++i) {
        ref::require(static_cast<long long>(common::get_sample<T, Order>(v.bytes + i * v.kWidth)) ==
                     v.expected(i));
    }
}

// Bulk read into a destination that may be smaller than the data; returns the decoded samples.
template <typename T, common::ByteOrder Order>
std::vector<T> check_read(const View<T, Order> &v, unsigned selector) {
    // False positive of GCC -fanalyzer on std::vector: every element is initialized by the
    // constructor, and the whole function only reads them. The analyzer loses track of that.
    COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-use-of-uninitialized-value")
    const std::size_t dst_size = selector % (v.count + 2);
    const T untouched = static_cast<T>(0x5A);
    std::vector<T> decoded(dst_size, untouched);
    const std::size_t converted = common::read_samples<T, Order>(
        std::span<const std::uint8_t>(v.bytes, v.byte_count), std::span<T>(decoded));
    ref::require(converted == std::min(v.count, dst_size));
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        ref::require(i < converted ? static_cast<long long>(decoded[i]) == v.expected(i)
                                   : decoded[i] == untouched);
    }
    decoded.resize(converted);
    return decoded;
    COMMON_ANALYZER_IGNORE_END
}

// Bulk write back into a byte buffer with spare room, or one sample too small.
template <typename T, common::ByteOrder Order>
void check_write(const View<T, Order> &v, const std::vector<T> &decoded, unsigned selector) {
    const std::size_t converted = decoded.size();
    const std::size_t shortage = (selector >= 3 && converted > 0) ? v.kWidth : 0;
    const std::size_t room = converted * v.kWidth + (selector % 3U) - shortage;
    std::vector<std::uint8_t> out(room, 0xC3);
    const std::size_t written =
        common::write_samples<T, Order>(std::span<const T>(decoded), std::span<std::uint8_t>(out));
    ref::require(written == std::min(converted, room / v.kWidth));
    // False positives of GCC -fanalyzer on std::vector: out has out.size() initialized elements.
    COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-possible-null-dereference")
    COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-use-of-uninitialized-value")
    for (std::size_t i = 0; i < out.size(); ++i) {
        ref::require(out[i] == (i < written * v.kWidth ? v.bytes[i] : 0xC3));
    }
    COMMON_ANALYZER_IGNORE_END
    COMMON_ANALYZER_IGNORE_END
}

// Single writes against the reference encoding of the reference-decoded value.
template <typename T, common::ByteOrder Order>
void check_put(const View<T, Order> &v, const std::vector<T> &decoded) {
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        std::array<std::uint8_t, 4> mine{};
        std::array<std::uint8_t, 4> theirs{};
        common::put_sample<T, Order>(mine.data(), decoded[i]);
        ref::sample_bytes(v.expected(i), v.kWidth, v.kBig, theirs.data());
        for (unsigned k = 0; k < v.kWidth; ++k) {
            ref::require(mine[k] == theirs[k]);
            ref::require(mine[k] == v.bytes[i * v.kWidth + k]);
        }
    }
}

template <typename T, common::ByteOrder Order> void run(const Params &params) {
    const std::size_t byte_count = params.storage.size() - params.offset;
    const View<T, Order> view{.bytes = params.storage.data() + params.offset,
                              .byte_count = byte_count,
                              .count = byte_count / sizeof(T)};
    check_get(view);
    const std::vector<T> decoded = check_read(view, params.d);
    check_write(view, decoded, params.r);
    check_put(view, decoded);
}

template <typename T> void both(const Params &params) {
    run<T, common::ByteOrder::Big>(params);
    run<T, common::ByteOrder::Little>(params);
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::sample_io::Input input = inputfmt::sample_io::parse(std::span(data, size));
    // The buffer holds `offset` leading bytes that are not samples, then the payload.
    std::vector<std::uint8_t> storage(input.offset, 0);
    storage.insert(storage.end(), input.payload.begin(), input.payload.end());
    const Params params{.storage = storage, .offset = input.offset, .d = input.d, .r = input.r};
    both<std::uint8_t>(params);
    both<std::int8_t>(params);
    both<std::uint16_t>(params);
    both<std::int16_t>(params);
    both<std::uint32_t>(params);
    both<std::int32_t>(params);
    return 0;
}
