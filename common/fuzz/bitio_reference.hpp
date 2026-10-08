// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Deliberately simple reference models for the common/ fuzz harnesses. They work one bit (or
// one byte) at a time with no cleverness, so that they can be checked by reading them. They
// are test code, not part of the library: the STL is used freely.
#ifndef COMMON_FUZZ_BITIO_REFERENCE_HPP
#define COMMON_FUZZ_BITIO_REFERENCE_HPP

#include <common/bit_order.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace ref {

/// Property check that works in every build type (assert does not).
inline void require(bool condition) {
    if (!condition) {
        std::abort();
    }
}

/// Reads input bytes in a fixed order; bytes past the end read as zero, so any input is valid.
class Cursor {
  public:
    Cursor(const std::uint8_t *data, std::size_t size) : data_(data), size_(size) {}
    std::uint8_t byte() { return index_ < size_ ? data_[index_++] : std::uint8_t{0}; }
    /// n little endian bytes (n <= 8).
    std::uint64_t le(unsigned n) {
        std::uint64_t v = 0;
        for (unsigned i = 0; i < n; ++i) {
            v |= static_cast<std::uint64_t>(byte()) << (8U * i);
        }
        return v;
    }
    bool empty() const { return index_ >= size_; }
    std::size_t remaining() const { return index_ < size_ ? size_ - index_ : 0; }

  private:
    const std::uint8_t *data_;
    std::size_t size_;
    std::size_t index_ = 0;
};

/// Stream bit at position p (0 = first bit of byte 0); zero outside the buffer.
inline bool stream_bit(const std::vector<std::uint8_t> &bytes, common::BitOrder order,
                       long long p) {
    if (p < 0 || static_cast<std::size_t>(p) >= bytes.size() * 8U) {
        return false;
    }
    const unsigned in_byte = static_cast<unsigned>(p % 8);
    const unsigned shift = order == common::BitOrder::MsbFirst ? 7U - in_byte : in_byte;
    return ((bytes[static_cast<std::size_t>(p / 8)] >> shift) & 1U) != 0;
}

/// Field of n bits whose first stream bit is at position p. The first bit is the most
/// significant bit of the value (MsbFirst) or the least significant one (LsbFirst).
inline std::uint64_t field_at(const std::vector<std::uint8_t> &bytes, common::BitOrder order,
                              long long p, unsigned n) {
    std::uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (stream_bit(bytes, order, p + static_cast<long long>(i))) {
            v |= order == common::BitOrder::MsbFirst ? std::uint64_t{1} << (n - 1U - i)
                                                     : std::uint64_t{1} << i;
        }
    }
    return v;
}

/// Two's complement value of an n-bit field, by plain arithmetic.
inline long long signed_value(std::uint64_t field, unsigned n) {
    if (n > 0 && field >= (std::uint64_t{1} << (n - 1U))) {
        return static_cast<long long>(field) - (1LL << n);
    }
    return static_cast<long long>(field);
}

/// Result of scanning a unary code.
struct Unary {
    std::uint64_t count;
    long long next; ///< position after the code
};

/// Unary code starting at bit position p of a stream of total bits: zeros up to a 1. When no 1
/// exists before the end, all remaining bits are consumed plus one more; either way the scan
/// stops at p and the code ends at p + 1.
inline Unary unary_at(const std::vector<std::uint8_t> &bytes, common::BitOrder order, long long p,
                      long long total) {
    std::uint64_t count = 0;
    while (p < total && !stream_bit(bytes, order, p)) {
        ++count;
        ++p;
    }
    return Unary{.count = count, .next = p + 1};
}

/// Bit-by-bit writer: a vector of bits.
class Writer {
  public:
    explicit Writer(common::BitOrder order) : order_(order) {}
    void put(std::uint64_t value, unsigned n) {
        for (unsigned i = 0; i < n; ++i) {
            const unsigned k = order_ == common::BitOrder::MsbFirst ? n - 1U - i : i;
            bits_.push_back(((value >> k) & 1U) != 0);
        }
    }
    /// Two's complement field.
    void put_signed(long long value, unsigned n) {
        put(static_cast<std::uint64_t>(value) & ((std::uint64_t{1} << n) - 1U), n);
    }
    /// Unary code: count zeros then a one.
    void put_unary(std::uint64_t count) {
        for (std::uint64_t i = 0; i < count; ++i) {
            put(0, 1);
        }
        put(1, 1);
    }
    std::size_t bits() const { return bits_.size(); }
    /// Zero bits needed to reach the next byte boundary.
    unsigned pad() const { return static_cast<unsigned>((8 - bits_.size() % 8) % 8); }
    /// Bytes, the last one padded with zero bits.
    std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> out((bits_.size() + 7) / 8, 0);
        for (std::size_t p = 0; p < bits_.size(); ++p) {
            if (bits_[p]) {
                const unsigned in_byte = static_cast<unsigned>(p % 8);
                const unsigned shift =
                    order_ == common::BitOrder::MsbFirst ? 7U - in_byte : in_byte;
                out[p / 8] = static_cast<std::uint8_t>(out[p / 8] | (1U << shift));
            }
        }
        return out;
    }

  private:
    common::BitOrder order_;
    std::vector<bool> bits_;
};

/// Position of the end mark of a backward stream: the last 1 bit in stream order. Returns -1
/// when the stream is invalid: empty, or its last byte is zero (the mark must be in the last
/// byte).
inline long long end_mark(const std::vector<std::uint8_t> &bytes, common::BitOrder order) {
    if (bytes.empty() || bytes.back() == 0) {
        return -1;
    }
    for (long long p = static_cast<long long>(bytes.size()) * 8 - 1; p >= 0; --p) {
        if (stream_bit(bytes, order, p)) {
            return p;
        }
    }
    return -1;
}

/// Sample reference: width in bytes w, the bytes in stream order, composed by plain arithmetic.
inline std::uint64_t compose(const std::uint8_t *p, unsigned w, bool big) {
    std::uint64_t v = 0;
    for (unsigned i = 0; i < w; ++i) {
        const unsigned byte_index = big ? i : w - 1U - i;
        v = v * 256U + p[byte_index];
    }
    return v;
}

/// Decodes w bytes as a signed or unsigned sample, as a 64-bit signed value.
inline long long sample_value(const std::uint8_t *p, unsigned w, bool big, bool is_signed) {
    const std::uint64_t raw = compose(p, w, big);
    const std::uint64_t half = std::uint64_t{1} << (8U * w - 1U);
    if (is_signed && raw >= half) {
        return static_cast<long long>(raw) - static_cast<long long>(half * 2U);
    }
    return static_cast<long long>(raw);
}

/// Encodes a value (in range for the type) as w bytes.
inline void sample_bytes(long long value, unsigned w, bool big, std::uint8_t *out) {
    const long long modulus = 1LL << (8U * w);
    std::uint64_t raw = static_cast<std::uint64_t>(value < 0 ? value + modulus : value);
    for (unsigned i = 0; i < w; ++i) {
        const unsigned byte_index = big ? w - 1U - i : i;
        out[byte_index] = static_cast<std::uint8_t>(raw % 256U);
        raw /= 256U;
    }
}

} // namespace ref

#endif // COMMON_FUZZ_BITIO_REFERENCE_HPP
