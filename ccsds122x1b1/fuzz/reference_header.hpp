// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The reference of the header of a collection (5.4): the parts as lists of bits, built field by
// field from tables 5-1 to 5-7 (the widths and the order of the tables are the only knowledge), and
// a reader that cuts a list of bits at the offsets of the tables. It shares nothing with the core:
// no bit writer, no shifts of fields, `std::vector<bool>` and decimal arithmetic. Test code.
// Test code: plain loops read more clearly than the algorithms that cppcheck suggests.
// cppcheck-suppress-file useStlAlgorithm
#ifndef CCSDS122X1B1_FUZZ_REFERENCE_HEADER_HPP
#define CCSDS122X1B1_FUZZ_REFERENCE_HEADER_HPP

#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace testing122x1 {

/// A list of bits, the first one being the first transmitted.
struct BitList {
    std::vector<bool> bits;

    /// Appends an unsigned field, most significant bit first.
    ///
    /// @param[in] value the value, below 2^width.
    /// @param[in] width 0 to 64.
    void put(std::uint64_t value, unsigned width) {
        for (unsigned i = width; i > 0; --i) {
            bits.push_back(((value >> (i - 1U)) & 1U) != 0U);
        }
    }

    /// Appends a two's complement field.
    ///
    /// @param[in] value the value, in the range of the width.
    /// @param[in] width 1 to 63.
    void put_signed(std::int64_t value, unsigned width) {
        const std::int64_t modulus = pow2_i64(width);
        require(value >= -(modulus / 2) && value < modulus / 2);
        put(static_cast<std::uint64_t>(value < 0 ? value + modulus : value), width);
    }

    /// @param[in] at the first bit.
    /// @param[in] width the number of bits.
    /// @return the unsigned field there.
    [[nodiscard]] std::uint64_t get(std::size_t at, unsigned width) const {
        std::uint64_t value = 0;
        for (unsigned i = 0; i < width; ++i) {
            value = (value * 2U) + (bits[at + i] ? 1U : 0U);
        }
        return value;
    }

    /// @return the bytes, the last one filled with zero bits.
    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> out((bits.size() + 7U) / 8U, 0U);
        for (std::size_t i = 0; i < bits.size(); ++i) {
            if (bits[i]) {
                out[i / 8U] = static_cast<std::uint8_t>(out[i / 8U] + (128U >> (i % 8U)));
            }
        }
        return out;
    }
};

/// @param[in] bytes bytes.
/// @return their hexadecimal text.
[[nodiscard]] inline std::string hex_text(const std::vector<std::uint8_t> &bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t byte : bytes) {
        out.push_back(digits[byte / 16U]);
        out.push_back(digits[byte % 16U]);
    }
    return out;
}

/// @req 5.4.2 Table 5-1.
/// @param[in,out] list the header being built.
/// @param[in] user User-Defined Data.
/// @param[in] segments R or R', 1 to 65536.
/// @param[in] first First Collection.
/// @param[in] last Last Collection.
/// @param[in] setup Setup Metadata Flag.
inline void reference_mandatory(BitList &list, unsigned user, std::uint32_t segments, bool first,
                                bool last, bool setup) {
    list.put(user, 8);
    list.put(segments % 65536U, 16);
    list.put(first ? 1U : 0U, 1);
    list.put(last ? 1U : 0U, 1);
    list.put(setup ? 1U : 0U, 1);
    list.put(0, 5);
}

/// @req 5.4.3 Table 5-2.
/// @param[in,out] list the header being built.
/// @param[in] bands NTZ, 1 to 65536.
/// @param[in] upshift U.
/// @param[in] downshift D.
/// @param[in] is_signed Sample Type.
/// @param[in] depth n, 1 to 16.
/// @param[in] word W, 1 to 8.
/// @param[in] transform 0 to 3.
inline void reference_setup(BitList &list, std::uint32_t bands, unsigned upshift,
                            unsigned downshift, bool is_signed, unsigned depth, unsigned word,
                            unsigned transform) {
    list.put(bands % 65536U, 16);
    list.put(upshift, 4);
    list.put(downshift, 4);
    list.put(is_signed ? 1U : 0U, 1);
    list.put(0, 3);
    list.put(depth % 16U, 4);
    list.put(word % 8U, 3);
    list.put(0, 3);
    list.put(transform, 2);
}

/// @req 5.4.5
/// @param[in,out] list the header being built.
/// @param[in] word W in bytes.
inline void reference_padding(BitList &list, unsigned word) {
    while (list.bits.size() % (8U * word) != 0U) {
        list.bits.push_back(false);
    }
}

/// @req 5.4.4.3 Tables 5-3 to 5-5, written from the structure of the reference.
/// @param[in,out] list the header being built.
/// @param[in] regions K or K'.
/// @param[in] region_height F.
/// @param[in] omega 9 to 16.
/// @param[in] stable the flip mode.
/// @param[in] mean_bits n + U.
/// @param[in] is_signed whether the means are two's complement.
/// @param[in] means means[r][z].
/// @param[in] pairs pairs[r][z - 1] = (B, C) of the operation that has R(z) as detail output.
/// @param[in] last_flips last_flips[z - 1] for the operation that has R(z) as detail output.
inline void reference_pot_side(BitList &list, unsigned regions, unsigned region_height,
                               unsigned omega, bool stable, unsigned mean_bits, bool is_signed,
                               const std::vector<std::vector<std::int64_t>> &means,
                               const std::vector<std::vector<std::pair<int, int>>> &pairs,
                               const std::vector<int> &last_flips) {
    unsigned log_height = 0;
    while ((1U << log_height) < region_height) {
        ++log_height;
    }
    list.put(regions % 65536U, 16);
    list.put(log_height, 3);
    list.put(omega - 9U, 3);
    list.put(stable ? 1U : 0U, 1);
    list.put(0, 1);
    for (unsigned r = 0; r < regions; ++r) {
        for (const std::int64_t m : means[r]) {
            if (is_signed) {
                list.put_signed(m, mean_bits);
            } else {
                list.put(static_cast<std::uint64_t>(m), mean_bits);
            }
        }
        for (const std::pair<int, int> &pair : pairs[r]) {
            // E = 2 C + (1 - B) / 2 as a two's complement integer of omega bits
            list.put_signed((2 * pair.second) + ((1 - pair.first) / 2), omega);
        }
    }
    if (stable) {
        for (const int flip : last_flips) {
            list.put(flip != 0 ? 1U : 0U, 1);
        }
    }
}

/// @param[in] values elements.
/// @return the smallest width, 1 or more, of a two's complement field for all of them.
[[nodiscard]] inline unsigned reference_width(const std::vector<std::int32_t> &values) {
    unsigned width = 1;
    for (const std::int32_t value : values) {
        while (width < 32U && (static_cast<std::int64_t>(value) < -pow2_i64(width - 1U) ||
                               static_cast<std::int64_t>(value) >= pow2_i64(width - 1U))) {
            ++width;
        }
    }
    return width;
}

/// @req 5.4.4.4 Tables 5-6 and 5-7.
/// @param[in,out] list the header being built.
/// @param[in] regions K or K'.
/// @param[in] region_height F.
/// @param[in] psi Psi.
/// @param[in] bands NZ.
/// @param[in] repeat the Repeat field.
/// @param[in] vectors the elements of V of each stored region, region after region.
/// @param[in] matrices the elements of Q of each stored region.
/// @param[in] matrix_size NTZ x NZ.
inline void reference_aat_side(BitList &list, unsigned regions, unsigned region_height,
                               unsigned psi, std::size_t bands, bool repeat,
                               const std::vector<std::int32_t> &vectors,
                               const std::vector<std::int32_t> &matrices, std::size_t matrix_size) {
    unsigned log_height = 0;
    while ((1U << log_height) < region_height) {
        ++log_height;
    }
    list.put(regions % 65536U, 16);
    list.put(log_height, 3);
    list.put(psi, 5);
    list.put(bands % 65536U, 16);
    list.put(repeat ? 1U : 0U, 1);
    list.put(0, 7);
    const std::size_t stored = repeat ? 1U : regions;
    for (std::size_t r = 0; r < stored; ++r) {
        const std::vector<std::int32_t> v(vectors.begin() + static_cast<std::ptrdiff_t>(r * bands),
                                          vectors.begin() +
                                              static_cast<std::ptrdiff_t>((r + 1U) * bands));
        const std::vector<std::int32_t> q(
            matrices.begin() + static_cast<std::ptrdiff_t>(r * matrix_size),
            matrices.begin() + static_cast<std::ptrdiff_t>((r + 1U) * matrix_size));
        const unsigned vector_width = reference_width(v);
        const unsigned matrix_width = reference_width(q);
        list.put(0, 3);
        list.put(vector_width % 32U, 5);
        list.put(0, 3);
        list.put(matrix_width % 32U, 5);
        for (const std::int32_t value : v) {
            list.put_signed(value, vector_width);
        }
        for (const std::int32_t value : q) {
            list.put_signed(value, matrix_width);
        }
    }
}

} // namespace testing122x1

#endif // CCSDS122X1B1_FUZZ_REFERENCE_HEADER_HPP
