// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_aat, described once for the harness (parse) and for the case generator
// (serialize). Little endian; parsing never fails (bytes past the end read as zero).
//
//   0      mode        value % 2: 0 the matrix and the vector are the elements of the stream;
//                      1 derived: Q and V are made from a real matrix Q' and vector V' as
//                      G120.3 3.4.2 says (equations Q = [2^(D-U+Psi) Q'], V = [2^U V']), with Q'
//                      and V' given as integers over 2^8
//   1      bands       NZ, 1 + value % 32
//   2      outputs     NTZ, 1 + value % NZ
//   3      psi         Psi, value % 32
//   4      depth       n + U, the bit depth of the samples x (of I-up), 1 + value % 31
//   5      flags       bit 0: signed samples (else unsigned); bit 1: the elements of Q and V are
//                      extreme values; bit 2: the samples are extreme values; bit 3: literal
//   6      count       number of vectors X, 1 + value % 8
//   7      upshift     U, value % 16 (derived mode)
//   8      downshift   D, value % 16 (derived mode)
//   9...   stream      4 bytes per element, taken around the stream (no bytes: zeros), in the
//                      order: the NTZ x NZ elements of Q (row by row), the NZ elements of V, then
//                      the NZ samples of each vector. An element is, when bit 1 of the flags is
//                      set, one of -2^31, 2^31 - 1, 0, 1, -1, 2^30, -2^30 or a signed byte (chosen
//                      by the low 3 bits of its first byte; the signed byte is the second one);
//                      else the low (1 + the top 5 bits) bits of the 4 bytes as a signed integer. A
//                      sample is the low `depth` bits (as a signed or unsigned integer), or, when
//                      bit 2 is set, the smallest or the largest value of the range (chosen by the
//                      low bit). Bit 3 of the flags (literal): in the plain mode every element and
//                      every sample is the 4 bytes as a signed 32-bit integer, as it is (in the
//                      derived mode only the samples). In the derived mode an element of Q' or V'
//                      is the low 24 bits as a signed integer (over 2^8) and Q and V are derived
//                      from them.
#ifndef CCSDS122X1B1_FUZZ_FORMAT_AAT_HPP
#define CCSDS122X1B1_FUZZ_FORMAT_AAT_HPP

#include "../../common/fuzz/format_field.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace inputfmt::aat {

inline constexpr std::size_t kHeaderBytes = 9;

inline constexpr Field kByte{.offset = 0, .size = 1};
inline constexpr Field kWord{.offset = 0, .size = 4};

struct Input {
    bool derived = false;
    std::size_t bands = 1;   ///< NZ
    std::size_t outputs = 1; ///< NTZ
    unsigned psi = 0;
    unsigned depth = 1;
    bool is_signed = false;
    bool extreme_elements = false;
    bool extreme_samples = false;
    bool literal = false;
    std::size_t count = 1;
    unsigned upshift = 0;
    unsigned downshift = 0;
    /// the elements of Q (plain mode) or the numerators of Q' over 2^8 (derived mode), NTZ x NZ
    std::vector<std::int64_t> matrix;
    /// the elements of V (plain mode) or the numerators of V' over 2^8 (derived mode), NZ
    std::vector<std::int64_t> offsets;
    std::vector<std::vector<std::int64_t>> vectors; ///< the samples
};

/// Reads the elements of the stream one after another, around.
class Stream {
  public:
    /// @param[in] data the whole input.
    explicit Stream(std::span<const std::uint8_t> data) : data_(data) {}

    /// @return the next 4 bytes as an unsigned integer.
    std::uint64_t next_word() {
        std::uint64_t value = 0;
        const Region tail = tail_region(data_.size(), kHeaderBytes);
        for (std::size_t j = 0; j < 4 && tail.size > 0; ++j) {
            value |= get(data_, kHeaderBytes + ((position_ + j) % tail.size), kByte) << (8U * j);
        }
        position_ += 4;
        return value;
    }

  private:
    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
};

/// @param[in] raw a word.
/// @param[in] extreme whether the elements are extreme values.
/// @return an element of Q or V.
[[nodiscard]] inline std::int64_t element(std::uint64_t raw, bool extreme) {
    if (extreme) {
        const std::int64_t table[7] = {
            -testing122x1::pow2_i64(31), testing122x1::pow2_i64(31) - 1, 0, 1, -1,
            testing122x1::pow2_i64(30),  -testing122x1::pow2_i64(30)};
        const std::uint64_t choice = raw & 7U;
        return choice < 7U ? table[choice] : static_cast<std::int8_t>((raw >> 8U) & 0xFFU);
    }
    const unsigned bits = 1U + static_cast<unsigned>(raw >> 27U);
    const std::uint64_t mask = bits >= 32U ? 0xFFFFFFFFULL : ((std::uint64_t{1} << bits) - 1U);
    const std::uint64_t low = raw & mask;
    const std::uint64_t sign = std::uint64_t{1} << (bits - 1U);
    return static_cast<std::int64_t>(low) -
           ((low & sign) != 0U ? static_cast<std::int64_t>(mask) + 1 : 0);
}

/// @param[in] raw a word.
/// @return the word as a signed 32-bit integer.
[[nodiscard]] inline std::int64_t literal_element(std::uint64_t raw) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(raw));
}

/// @param[in] raw a word.
/// @param[in] in the input (depth, sign, extremes).
/// @return a sample.
[[nodiscard]] inline std::int64_t sample(std::uint64_t raw, const Input &in) {
    const std::int64_t low = in.is_signed ? -testing122x1::pow2_i64(in.depth - 1U) : 0;
    const std::int64_t high = in.is_signed ? testing122x1::pow2_i64(in.depth - 1U) - 1
                                           : testing122x1::pow2_i64(in.depth) - 1;
    if (in.extreme_samples) {
        return (raw & 1U) != 0U ? high : low;
    }
    return low + static_cast<std::int64_t>(raw % static_cast<std::uint64_t>(high - low + 1));
}

/// @param[in] data any input.
/// @return what it stands for.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.derived = get(data, 0, kByte) % 2U == 1U;
    in.bands = 1U + static_cast<std::size_t>(get(data, 1, kByte) % 32U);
    in.outputs = 1U + static_cast<std::size_t>(get(data, 2, kByte) % in.bands);
    in.psi = static_cast<unsigned>(get(data, 3, kByte) % 32U);
    in.depth = 1U + static_cast<unsigned>(get(data, 4, kByte) % 31U);
    const std::uint64_t flags = get(data, 5, kByte);
    in.is_signed = (flags & 1U) != 0U;
    in.extreme_elements = (flags & 2U) != 0U;
    in.extreme_samples = (flags & 4U) != 0U;
    in.literal = (flags & 8U) != 0U;
    in.count = 1U + static_cast<std::size_t>(get(data, 6, kByte) % 8U);
    in.upshift = static_cast<unsigned>(get(data, 7, kByte) % 16U);
    in.downshift = static_cast<unsigned>(get(data, 8, kByte) % 16U);
    Stream stream(data);
    const auto derived_element = [&]() {
        const std::uint64_t raw = stream.next_word() & 0xFFFFFFU;
        return static_cast<std::int64_t>(raw) - ((raw & 0x800000U) != 0U ? 0x1000000 : 0);
    };
    for (std::size_t i = 0; i < in.outputs * in.bands; ++i) {
        in.matrix.push_back(in.derived
                                ? derived_element()
                                : (in.literal ? literal_element(stream.next_word())
                                              : element(stream.next_word(), in.extreme_elements)));
    }
    for (std::size_t i = 0; i < in.bands; ++i) {
        in.offsets.push_back(in.derived
                                 ? derived_element()
                                 : (in.literal ? literal_element(stream.next_word())
                                               : element(stream.next_word(), in.extreme_elements)));
    }
    for (std::size_t k = 0; k < in.count; ++k) {
        std::vector<std::int64_t> x;
        for (std::size_t i = 0; i < in.bands; ++i) {
            x.push_back(in.literal ? literal_element(stream.next_word())
                                   : sample(stream.next_word(), in));
        }
        in.vectors.push_back(x);
    }
    return in;
}

/// @param[in] in the input. Its matrix, offsets and samples are written as they are: as signed
///            32-bit words in the literal mode, as 24-bit words (over 2^8) in the derived mode.
/// @return the bytes of the file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.bands >= 1 && in.outputs >= 1 && in.outputs <= in.bands && in.psi < 32 &&
            in.depth >= 1 && in.depth <= 31 && in.count >= 1 && in.count <= 8);
    std::vector<std::uint8_t> out;
    put(out, 0, kByte, in.derived ? 1U : 0U);
    put(out, 1, kByte, in.bands - 1U);
    put(out, 2, kByte, in.outputs - 1U);
    put(out, 3, kByte, in.psi);
    put(out, 4, kByte, in.depth - 1U);
    put(out, 5, kByte,
        (in.is_signed ? 1U : 0U) | (in.extreme_elements ? 2U : 0U) |
            (in.extreme_samples ? 4U : 0U) | (in.literal ? 8U : 0U));
    put(out, 6, kByte, in.count - 1U);
    put(out, 7, kByte, in.upshift);
    put(out, 8, kByte, in.downshift);
    std::size_t at = kHeaderBytes;
    const auto word = [&](std::int64_t value, bool narrow) {
        const std::uint64_t bits = static_cast<std::uint64_t>(
            static_cast<std::uint32_t>(static_cast<std::int32_t>(value)));
        put(out, at, kWord, narrow ? (bits & 0xFFFFFFU) : bits);
        at += 4;
    };
    for (const std::int64_t value : in.matrix) {
        word(value, in.derived);
    }
    for (const std::int64_t value : in.offsets) {
        word(value, in.derived);
    }
    for (const std::vector<std::int64_t> &x : in.vectors) {
        for (const std::int64_t value : x) {
            word(value, false);
        }
    }
    return out;
}

} // namespace inputfmt::aat

#endif // CCSDS122X1B1_FUZZ_FORMAT_AAT_HPP
