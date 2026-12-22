// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_BACKWARD_BIT_READER_HPP
#define COMMON_BACKWARD_BIT_READER_HPP

#include <common/bit_order.hpp>
#include <common/bits.hpp>
#include <common/byte_order.hpp>
#include <common/contracts.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace common {

/// Backward bit reader: reads a stream from its end toward its start (as zstd's reverse
/// bitstreams do), so that fields come out in the reverse of the order they were written.
///
/// The stream is produced by the forward writer of the same bit order, followed by an end mark: a
/// single 1 bit written after the last field, then zero padding to the byte boundary:
/// \code
/// writer.write_bits(a, 5); writer.write_bits(b, 9);
/// writer.write_bit(true);  writer.finish();           // end mark and padding
/// common::BackwardBitReader reader(encoded);
/// reader.read_bits(9);                                  // b
/// reader.read_bits(5);                                  // a
/// \endcode
/// A field read has the same value and the same width as the field written; only the order of the
/// fields is reversed. The end mark tells the reader where the data ends without a length, so the
/// last byte of a valid stream is never zero.
///
/// End of stream. The "end" here is the start of the buffer. Reading past it returns zero for the
/// missing bits (which are the earliest bits of the field) and sets overrun(), sticky as in the
/// forward reader. A buffer that is empty or whose last byte is zero has no end mark: is_valid()
/// is false and the reader behaves as an empty stream.
///
/// Design. Instead of an accumulator, every read loads the eight bytes that end at the byte
/// holding the last unread bit, with one unaligned memcpy, and extracts the field with a shift and
/// a mask. The only state that changes is the count of bits left, so there is no refill logic
/// and no dependency between consecutive reads other than that count. The load is in bounds as
/// long as at least 57 bits are left; the last 56 bits are served from a zero padded copy of the
/// first eight bytes (one predictable branch). Running out of bits is handled without a branch per
/// read: the count of bits taken is min(left, n) and the shortfall is accumulated.
///
/// Size: 48 bytes.
///
/// @tparam Order bit order of the stream.
template <BitOrder Order> class BasicBackwardBitReader {
  public:
    /// Maximum width of one read_bits call.
    static constexpr unsigned kMaxFieldBits = common::kMaxFieldBits;

    /// Creates a reader positioned just before the end mark.
    ///
    /// @param[in] bytes the complete stream including the end mark. Not copied: the memory must
    ///            stay valid and unmodified while the reader is used. May be empty (invalid).
    explicit BasicBackwardBitReader(std::span<const std::uint8_t> bytes) noexcept
        : data_(bytes.data()), size_(bytes.size()) {
        if (size_ > 0 && bytes.back() != 0) {
            const unsigned last = bytes.back();
            // Index, in stream order, of the end mark inside the last byte: it is the last 1 bit
            // of the stream, that is the lowest set bit (MsbFirst) or the highest (LsbFirst).
            unsigned mark = 0;
            if constexpr (Order == BitOrder::MsbFirst) {
                mark = 7U - static_cast<unsigned>(std::countr_zero(last));
            } else {
                mark = static_cast<unsigned>(std::bit_width(last)) - 1U;
            }
            total_ = (size_ - 1U) * 8U + mark;
            left_ = total_;
            valid_ = true;
        }
    }

    /// Reads a field of n bits ending at the current position and moves the position back.
    ///
    /// The result has the value the writer was given for that field (see the class description).
    /// If fewer than n bits are left, the missing bits are zero and overrun() becomes true.
    ///
    /// @param[in] n field width in bits, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted). 0 reads nothing and returns 0.
    /// @return the field, in the low n bits of the result; the upper bits are zero.
    std::uint64_t read_bits(unsigned n) noexcept {
        internal::assert_field_width(n);
        const std::size_t end = left_; // field ends here (exclusive), in bits from buffer start
        const std::uint64_t value = window(end, n);
        advance(n);
        return value;
    }

    /// Returns the n bits that read_bits(n) would return, without moving.
    ///
    /// Meant for table driven prefix decoding of a stream written in reverse: peek a fixed
    /// window, look the code up, then skip_bits() the actual code length. Bits before the start
    /// of the buffer read as zero (the earliest bits of the window). Peeking never sets
    /// overrun(), since nothing is consumed.
    ///
    /// @param[in] n window width in bits, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted).
    /// @return the window, in the low n bits of the result, zero padded before the start.
    [[nodiscard]] std::uint64_t peek_bits(unsigned n) const noexcept {
        internal::assert_field_width(n);
        return window(left_, n);
    }

    /// Moves the position back by n bits without returning them. Skipping past the start of the
    /// buffer sets overrun(), like read_bits.
    ///
    /// @param[in] n number of bits to skip, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted).
    void skip_bits(unsigned n) noexcept {
        internal::assert_field_width(n);
        advance(n);
    }

    /// Reads a two's complement field of n bits (as written by write_signed_bits) and sign
    /// extends it.
    ///
    /// @param[in] n field width in bits, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted). With n == 0 nothing is read and the result is 0.
    /// @return the value, in -2^(n-1) .. 2^(n-1) - 1. Missing bits are zero (and set overrun()).
    std::int64_t read_signed_bits(unsigned n) noexcept {
        return internal::sign_extend(read_bits(n), n);
    }

    /// Reads one bit and moves the position back.
    ///
    /// @return true for a 1 bit. A bit past the start of the buffer is false (and sets overrun()).
    bool read_bit() noexcept { return read_bits(1) != 0; }

    /// Tells whether the buffer ends with a valid end mark.
    ///
    /// @return false when the buffer is empty or its last byte is zero.
    [[nodiscard]] bool is_valid() const noexcept { return valid_; }

    /// Bits of data not yet read (those before the current position).
    ///
    /// @return the number of bits left, 0 after an overrun or for an invalid stream.
    [[nodiscard]] std::size_t bits_remaining() const noexcept { return left_; }

    /// Number of bits consumed since the end mark, counting bits requested past the start too.
    ///
    /// @return bits read so far.
    [[nodiscard]] std::size_t bit_position() const noexcept { return total_ - left_ + shortfall_; }

    /// Tests the remaining data against a byte boundary of the buffer.
    ///
    /// @return true when bits_remaining() is a multiple of 8, that is when the next field ends on
    ///         a byte boundary counted from the start of the buffer.
    [[nodiscard]] bool is_byte_aligned() const noexcept { return (left_ & 7U) == 0; }

    /// Tests whether every data bit has been consumed.
    ///
    /// @return true when bits_remaining() is 0, which includes an overrun.
    [[nodiscard]] bool at_end() const noexcept { return left_ == 0; }

    /// Tests whether more bits were requested than there was data. Sticky.
    ///
    /// @return true when some requested bit lay before the start of the buffer.
    [[nodiscard]] bool overrun() const noexcept { return shortfall_ > 0; }

  private:
    /// Moves back by n bits, accumulating what was missing as the shortfall (no branch: min).
    void advance(unsigned n) noexcept {
        const std::size_t taken = std::min<std::size_t>(left_, n);
        left_ -= taken;
        shortfall_ += n - taken;
    }

    /// The n bits that end at bit position end (exclusive), as a number.
    [[nodiscard]] std::uint64_t window(std::size_t end, unsigned n) const noexcept {
        const std::size_t taken = std::min<std::size_t>(end, n);
        const auto missing = static_cast<unsigned>(n - taken);

        // Load a window of eight bytes containing bits [end - taken, end), and note the offset
        // "hi" of the end of the field inside the window (in stream order, 0..64).
        std::uint64_t word = 0;
        std::size_t hi = end;
        if (end >= 57) {
            // The window ends at the byte holding bit end - 1, so it starts at that byte - 7,
            // which is >= 0 because end >= 57. Then hi = end - 8 * start is in 57..64 and the
            // field (at most 56 bits) starts at offset >= 1 of the window.
            const std::size_t start = ((end - 1U) >> 3U) - 7U;
            word = internal::load_unsigned<kWire, std::uint64_t>(data_ + start);
            hi = end - 8U * start;
        } else {
            // Fewer than 57 bits left: the window is the first eight bytes, zero padded when the
            // buffer is shorter. The padding lies beyond bit "end", so it is never extracted.
            std::array<std::uint8_t, 8> head{};
            for (std::size_t i = 0; i < std::min<std::size_t>(size_, 8); ++i) {
                head[i] = data_[i];
            }
            word = internal::load_unsigned<kWire, std::uint64_t>(head.data());
        }

        std::uint64_t value = 0;
        if constexpr (Order == BitOrder::LsbFirst) {
            // Stream offset k is integer bit k of the little endian window; the field is bits
            // [hi - taken, hi). A rotate right (not a shift: hi - taken may be 64 when taken is
            // 0, and a shift by 64 is undefined) followed by the mask extracts it. The missing
            // (earliest) bits are the low bits of the field.
            value = (std::rotr(word, static_cast<int>(hi - taken)) &
                     internal::low_mask(static_cast<unsigned>(taken)))
                    << missing;
        } else {
            // Stream offset k is integer bit 63 - k of the big endian window; the field is
            // integer bits [64 - hi, 64 - hi + taken). A rotate by 64 - hi serves hi == 0 (a plain
            // shift by 64 would be undefined) and hi == 64 alike; the mask drops everything else.
            // The missing (earliest) bits are the high bits of the field, already zero.
            value = std::rotr(word, static_cast<int>(64U - hi)) &
                    internal::low_mask(static_cast<unsigned>(taken));
        }
        return value;
    }

    static constexpr std::endian kWire =
        Order == BitOrder::MsbFirst ? std::endian::big : std::endian::little;

    const std::uint8_t *data_;
    std::size_t size_;
    std::size_t total_ = 0;     ///< Data bits in the stream (before the end mark).
    std::size_t left_ = 0;      ///< Data bits not read yet.
    std::size_t shortfall_ = 0; ///< Bits requested beyond the start of the buffer.
    bool valid_ = false;
};

static_assert(sizeof(BasicBackwardBitReader<BitOrder::MsbFirst>) <= 64,
              "BackwardBitReader state must stay within one cache line");
// The exact size is a property of 64-bit pointers; on a 32-bit target only the bound above holds.
static_assert(sizeof(void *) != 8 || sizeof(BasicBackwardBitReader<BitOrder::MsbFirst>) == 48,
              "BackwardBitReader state is 48 bytes");

/// Backward reader for MSB-first streams.
using BackwardBitReader = BasicBackwardBitReader<BitOrder::MsbFirst>;
/// Backward reader for LSB-first streams.
using LsbBackwardBitReader = BasicBackwardBitReader<BitOrder::LsbFirst>;

} // namespace common

#endif // COMMON_BACKWARD_BIT_READER_HPP
