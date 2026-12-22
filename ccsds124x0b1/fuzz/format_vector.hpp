// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// How a harness input describes a binary vector of F bits, shared by the input formats of
// ccsds124x0b1, and the reader of their variable parts. Nothing here uses the core: a vector is a
// list of bits indexed by the bit number of the standard (1.6.1), so that code that represents
// vectors in another way can use the same formats.
//
// A vector is made from a base vector of F bits by one record:
//
//   0      op        bits 0-1 kind, bits 2-7 count
//   kind 0 flips     `count` positions follow (0 to 63), 2 bytes each; each one inverts bit
//                    (value % F) of the base. Op 0x00 is the base itself.
//   kind 1 raw       ceil(F / 8) bytes follow: the vector in transmission order, bit F-1 in the
//                    most significant bit of the first byte; the fill bits after bit 0 are
//                    ignored. The count is ignored.
//   kind 2 xor       4 bytes follow, a word x: bit i is bit i of the base XOR bit (i % 32) of x.
//                    The count is ignored.
//   kind 3 fill      4 bytes follow, a word x: bit i is bit (i % 32) of x. The count is ignored.
//
// Numbers are little endian. Parsing never fails: bytes past the end of the input read as zero.
#ifndef CCSDS124X0B1_FUZZ_FORMAT_VECTOR_HPP
#define CCSDS124X0B1_FUZZ_FORMAT_VECTOR_HPP

#include "../../common/fuzz/format_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace inputfmt::vector_spec {

/// A binary vector: element i is bit i of the standard, so the last element is transmitted first.
using Bits = std::vector<bool>;
using Bytes = std::vector<std::uint8_t>;

inline constexpr Field kByte{.offset = 0, .size = 1};
inline constexpr Field kHalf{.offset = 0, .size = 2};
inline constexpr Field kWord{.offset = 0, .size = 4};

inline constexpr unsigned kKindFlips = 0;
inline constexpr unsigned kKindRaw = 1;
inline constexpr unsigned kKindXor = 2;
inline constexpr unsigned kKindFill = 3;
inline constexpr std::size_t kMaxFlips = 63;

/// Reads the fields of an input one after another.
class Cursor {
  public:
    /// @param[in] data the whole input; it must outlive the cursor.
    explicit Cursor(std::span<const std::uint8_t> data) : data_(data) {}

    /// @return whether every byte of the input has been read.
    [[nodiscard]] bool at_end() const { return position_ >= data_.size(); }

    /// @param[in] field a field with offset 0.
    /// @return its value at the cursor, which moves past it.
    std::uint64_t next(const Field &field) {
        const std::uint64_t value = get(data_, position_, field);
        position_ += field.size;
        return value;
    }

    /// @return what has not been read, possibly nothing.
    [[nodiscard]] std::span<const std::uint8_t> rest() const {
        const Region tail = tail_region(data_.size(), position_);
        return data_.subspan(tail.start, tail.size);
    }

  private:
    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
};

/// @param[in] length F, at least 1.
/// @return ceil(F / 8).
[[nodiscard]] inline std::size_t octet_count(std::size_t length) { return (length + 7) / 8; }

/// @param[in] cursor the input at a vector record; moved past it.
/// @param[in] base a vector of F bits, F at least 1.
/// @return the vector that the record makes from the base.
[[nodiscard]] inline Bits read_vector(Cursor &cursor, const Bits &base) {
    const std::size_t length = base.size();
    const auto op = static_cast<unsigned>(cursor.next(kByte));
    const unsigned kind = op & 3U;
    Bits vector = base;
    if (kind == kKindFlips) {
        for (unsigned i = 0; i < (op >> 2U); ++i) {
            const std::size_t at = static_cast<std::size_t>(cursor.next(kHalf)) % length;
            vector[at] = !vector[at];
        }
    } else if (kind == kKindRaw) {
        std::uint64_t octet = 0;
        for (std::size_t k = 0; k < octet_count(length) * 8; ++k) {
            if (k % 8 == 0) {
                octet = cursor.next(kByte);
            }
            if (k < length) {
                vector[length - 1 - k] = ((octet >> (7 - k % 8)) & 1U) != 0;
            }
        }
    } else {
        const std::uint64_t word = cursor.next(kWord);
        for (std::size_t i = 0; i < length; ++i) {
            const bool bit = ((word >> (i % 32)) & 1U) != 0;
            vector[i] = kind == kKindXor ? (base[i] != bit) : bit;
        }
    }
    return vector;
}

/// @param[in,out] out the input being built.
/// @param[in] field a field with offset 0.
/// @param[in] value its value.
inline void append(Bytes &out, const Field &field, std::uint64_t value) {
    put(out, out.size(), field, value);
}

/// Appends a record that inverts some bits of the base; with no positions, the base itself.
///
/// @param[in,out] out the input being built.
/// @param[in] positions at most kMaxFlips bit numbers, each below F.
inline void append_flips(Bytes &out, const std::vector<std::uint16_t> &positions) {
    require(positions.size() <= kMaxFlips);
    append(out, kByte, (positions.size() << 2U) + kKindFlips);
    for (const std::uint16_t position : positions) {
        append(out, kHalf, position);
    }
}

/// Appends a record that gives a vector as it is.
///
/// @param[in,out] out the input being built.
/// @param[in] vector the vector.
inline void append_raw(Bytes &out, const Bits &vector) {
    append(out, kByte, kKindRaw);
    std::uint8_t octet = 0;
    for (std::size_t k = 0; k < octet_count(vector.size()) * 8; ++k) {
        if (k < vector.size() && vector[vector.size() - 1 - k]) {
            octet = static_cast<std::uint8_t>(octet | (0x80U >> (k % 8)));
        }
        if (k % 8 == 7) {
            out.push_back(octet);
            octet = 0;
        }
    }
}

/// Appends a record that XORs the base with a repeated word.
///
/// @param[in,out] out the input being built.
/// @param[in] word the word.
inline void append_xor(Bytes &out, std::uint32_t word) {
    append(out, kByte, kKindXor);
    append(out, kWord, word);
}

/// Appends a record that repeats a word over the whole vector.
///
/// @param[in,out] out the input being built.
/// @param[in] word the word.
inline void append_fill(Bytes &out, std::uint32_t word) {
    append(out, kByte, kKindFill);
    append(out, kWord, word);
}

/// @param[in] text characters '0' and '1' in transmission order, the first one bit F-1, as the
///            standard writes vectors.
/// @return the vector.
[[nodiscard]] inline Bits from_text(std::string_view text) {
    Bits vector(text.size());
    for (std::size_t k = 0; k < text.size(); ++k) {
        require(text[k] == '0' || text[k] == '1');
        vector[text.size() - 1 - k] = text[k] == '1';
    }
    return vector;
}

/// @param[in] vector a vector.
/// @return its bits as the characters '0' and '1' in transmission order, bit F-1 first.
[[nodiscard]] inline std::string to_text(const Bits &vector) {
    std::string text;
    text.reserve(vector.size());
    for (std::size_t k = vector.size(); k != 0; --k) {
        text.push_back(vector[k - 1] ? '1' : '0');
    }
    return text;
}

/// @param[in] length F.
/// @param[in] positions bit numbers below F.
/// @return a vector with ones at those positions only.
[[nodiscard]] inline Bits ones_at(std::size_t length, const std::vector<std::size_t> &positions) {
    Bits vector(length, false);
    for (const std::size_t position : positions) {
        require(position < length);
        vector[position] = true;
    }
    return vector;
}

} // namespace inputfmt::vector_spec

#endif // CCSDS124X0B1_FUZZ_FORMAT_VECTOR_HPP
