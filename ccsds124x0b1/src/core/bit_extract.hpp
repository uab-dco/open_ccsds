// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_BIT_EXTRACT_HPP
#define CCSDS124X0B1_CORE_BIT_EXTRACT_HPP

// Hardware-ready core (C++17). The bit extraction function BE of 5.2.4, in both directions: to a
// sink, and the matching deposit from a source.
//
// BE(a, b) = a at g_(H(b)-1), ..., a at g_0, where g_i is the position of the i-th '1' of b
// counted from the most significant bit (equation 11). So the bit of the LOWEST selected position
// is transmitted first, which is the opposite of the transmission order of a vector (1.6.1).
// BE(<a>, <b>), which the standard needs for y_t (equation 17), therefore takes the bits of a at
// the positions of b from the HIGHEST one down. With no '1' in b, BE is empty.
//
// Each word becomes one field of up to 32 bits, built as field = (field << 1) | bit in walk
// order.

#include <ccsds124x0b1/core/bit_ops.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// @req 5.2.4 Writes BE(values, select) of one word.
///
/// @param[in] values a.
/// @param[in] select b.
/// @param[in,out] sink the stream (core/stream_interface.hpp).
template <typename Sink>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of BE(a, b)
void write_word_extract(std::uint32_t values, std::uint32_t select, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "write_word_extract needs a bit sink");
    std::uint32_t field = 0U;
    unsigned count = 0U;
    while (select != 0U) { // at most 32 times
        field = (field << 1U) | ((values >> lowest_one(select)) & 1U);
        ++count;
        select &= select - 1U;
    }
    sink.write_bits(field, count);
}

/// @req 5.2.4 Writes BE(<values>, <select>) of one word.
///
/// @param[in] values a.
/// @param[in] select b.
/// @param[in,out] sink the stream (core/stream_interface.hpp).
template <typename Sink>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of BE(a, b)
void write_reversed_word_extract(std::uint32_t values, std::uint32_t select, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "write_reversed_word_extract needs a bit sink");
    std::uint32_t field = 0U;
    unsigned count = 0U;
    while (select != 0U) { // at most 32 times
        const unsigned position = bit_width(select) - 1U;
        field = (field << 1U) | ((values >> position) & 1U);
        ++count;
        select ^= std::uint32_t{1} << position;
    }
    sink.write_bits(field, count);
}

/// @req 5.2.4 Writes BE(a, b) of two vectors: lowest word first.
///
/// @param[in] values a.
/// @param[in] select b, with as many words as `values`.
/// @param[in,out] sink the stream (core/stream_interface.hpp).
template <typename Sink>
void write_bit_extract(ConstVectorView values, ConstVectorView select, Sink &sink) noexcept {
    internal::assert_precondition(values.size() == select.size());
    for (std::size_t w = 0; w < select.size(); ++w) {
        write_word_extract(values[w], select[w], sink);
    }
}

/// @req 5.2.4 Writes BE(<a>, <b>) or, with `invert`, BE(<~a>, <b>): highest word first.
///
/// @param[in] values a.
/// @param[in] select b, with as many words as `values`.
/// @param[in] invert whether the bits of a are inverted.
/// @param[in,out] sink the stream (core/stream_interface.hpp).
template <typename Sink>
void write_reversed_bit_extract(ConstVectorView values, ConstVectorView select, bool invert,
                                Sink &sink) noexcept {
    internal::assert_precondition(values.size() == select.size());
    const std::uint32_t flip = invert ? ~std::uint32_t{0} : 0U;
    for (std::size_t w = select.size(); w != 0U; --w) {
        write_reversed_word_extract(values[w - 1U] ^ flip, select[w - 1U], sink);
    }
}

namespace internal {

/// Reads one bit and puts it at a position of a word.
///
/// @param[in,out] source the stream.
/// @param[in] position 0 to 31.
/// @param[in] target the word to change.
/// @return `target` with the bit at `position` replaced by the next bit of the stream.
template <typename Source>
[[nodiscard]] std::uint32_t deposit_next_bit(Source &source, unsigned position,
                                             std::uint32_t target) noexcept {
    const std::uint32_t bit = source.peek_bits(1U);
    source.skip_bits(1U);
    return (target & ~(std::uint32_t{1} << position)) | (bit << position);
}

} // namespace internal

/// @req 5.2.4 The inverse of write_word_extract: reads BE(a, select) and puts the bits back.
///
/// Bits past the end of the stream read as zero; the caller checks source.overrun().
///
/// @param[in,out] source the stream (core/stream_interface.hpp).
/// @param[in] select b.
/// @param[in] target the word whose bits outside `select` are kept.
/// @return `target` with the bits at the positions of `select` replaced by those of a.
template <typename Source>
[[nodiscard]] std::uint32_t
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of BE(a, b), then the target
read_word_deposit(Source &source, std::uint32_t select, std::uint32_t target) noexcept {
    static_assert(is_bit_source<Source>::value, "read_word_deposit needs a bit source");
    while (select != 0U) { // at most 32 times
        target = internal::deposit_next_bit(source, lowest_one(select), target);
        select &= select - 1U;
    }
    return target;
}

/// @req 5.2.4 The inverse of write_reversed_word_extract: reads BE(<a>, <select>) and puts the
/// bits back.
///
/// Bits past the end of the stream read as zero; the caller checks source.overrun().
///
/// @param[in,out] source the stream (core/stream_interface.hpp).
/// @param[in] select b.
/// @param[in] target the word whose bits outside `select` are kept.
/// @return `target` with the bits at the positions of `select` replaced by those of a.
template <typename Source>
[[nodiscard]] std::uint32_t
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of BE(a, b), then the target
read_reversed_word_deposit(Source &source, std::uint32_t select, std::uint32_t target) noexcept {
    static_assert(is_bit_source<Source>::value, "read_reversed_word_deposit needs a bit source");
    while (select != 0U) { // at most 32 times
        const unsigned position = bit_width(select) - 1U;
        target = internal::deposit_next_bit(source, position, target);
        select ^= std::uint32_t{1} << position;
    }
    return target;
}

/// @req 5.2.4 The inverse of write_bit_extract.
///
/// @param[in,out] source the stream; the caller checks source.overrun().
/// @param[in] select b.
/// @param[in,out] target as many words as `select`: the bits at the positions of b are replaced.
template <typename Source>
void read_bit_deposit(Source &source, ConstVectorView select, VectorView target) noexcept {
    internal::assert_precondition(select.size() == target.size());
    for (std::size_t w = 0; w < select.size(); ++w) {
        target[w] = read_word_deposit(source, select[w], target[w]);
    }
}

/// @req 5.2.4 The inverse of write_reversed_bit_extract without inversion.
///
/// @param[in,out] source the stream; the caller checks source.overrun().
/// @param[in] select b.
/// @param[in,out] target as many words as `select`: the bits at the positions of b are replaced.
template <typename Source>
void read_reversed_bit_deposit(Source &source, ConstVectorView select, VectorView target) noexcept {
    internal::assert_precondition(select.size() == target.size());
    for (std::size_t w = select.size(); w != 0U; --w) {
        target[w - 1U] = read_reversed_word_deposit(source, select[w - 1U], target[w - 1U]);
    }
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_BIT_EXTRACT_HPP
