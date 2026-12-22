// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_BIT_READER_HPP
#define COMMON_BIT_READER_HPP

#include <common/analyzer.hpp>
#include <common/bit_order.hpp>
#include <common/bits.hpp>
#include <common/byte_order.hpp>
#include <common/contracts.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace common {

/// Forward bit reader over a caller-owned byte buffer.
///
/// Typical use:
/// \code
/// common::BitReader reader(bytes);            // MSB first, bytes is a std::span<const uint8_t>
/// const auto flag = reader.read_bit();
/// const auto value = reader.read_bits(13);
/// if (reader.overrun()) { /* the stream was shorter than the parse needed */ }
/// \endcode
///
/// End of stream. Reading is never an error at the call site: bits past the end of the buffer read
/// as zero, and the reader remembers that it was asked for them. overrun() is true exactly when
/// bit_position() exceeds size_bits(). It is sticky (positions never go back), so a parser may
/// read a whole header and test overrun() once at the end. Reading exactly up to the last bit is
/// not an overrun.
///
/// Design. A 64-bit accumulator holds the next bits of the stream,
/// left aligned for MsbFirst and right aligned for LsbFirst. A read takes bits from it and,
/// only when it holds too few, refills it by loading eight bytes at once with one unaligned
/// memcpy (the last bytes of the buffer are loaded one at a time). The only branch on the hot path
/// is that "accumulator too empty" test, taken about once per seven bytes consumed. The count of
/// valid bits is a signed integer on purpose: once the buffer is exhausted it keeps decreasing
/// below zero, which records the overrun with no extra branch or flag, and the accumulator then
/// supplies zeros.
///
/// Size: 40 bytes, one cache line holds the reader with room to spare.
///
/// @tparam Order bit order of the stream.
template <BitOrder Order> class BasicBitReader {
  public:
    /// Maximum width of one read_bits call.
    static constexpr unsigned kMaxFieldBits = common::kMaxFieldBits;

    /// Creates a reader positioned at the first bit of the buffer.
    ///
    /// @param[in] bytes the stream. Not copied: the memory must stay valid and unmodified while
    ///            the reader is used. May be empty (then every read is an overrun).
    explicit BasicBitReader(std::span<const std::uint8_t> bytes) noexcept
        : data_(bytes.data()), size_(bytes.size()) {}

    /// Reads a field of n bits and advances.
    ///
    /// MsbFirst: the first bit read is the most significant bit of the result. LsbFirst: the first
    /// bit read is the least significant bit of the result. Bits past the end of the buffer are
    /// zero (and set overrun()).
    ///
    /// @param[in] n field width in bits, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted). 0 reads nothing and returns 0.
    /// @return the field, in the low n bits of the result; the upper bits are zero.
    std::uint64_t read_bits(unsigned n) noexcept {
        internal::assert_field_width(n);
        ensure(n);
        const std::uint64_t value = top(n);
        consume(n);
        return value;
    }

    /// Returns the next n bits without consuming them.
    ///
    /// Same value as the read_bits(n) that would follow. Meant for table driven prefix decoding:
    /// peek a fixed window, look the code up, then skip_bits() the actual code length. Near the
    /// end of the buffer the bits past the end read as zero. Peeking never sets overrun(), since
    /// nothing is consumed; the position is unchanged (the accumulator may be refilled).
    ///
    /// @param[in] n window width in bits, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted).
    /// @return the next n bits in the low n bits of the result, zero padded past the end.
    std::uint64_t peek_bits(unsigned n) noexcept {
        internal::assert_field_width(n);
        ensure(n);
        return top(n);
    }

    /// Advances by n bits without returning them.
    ///
    /// Skipping past the end of the buffer sets overrun(), like read_bits. After a peek_bits(w)
    /// with n <= w, the skip needs no refill, so the pair costs one refill test.
    ///
    /// @param[in] n number of bits to skip, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted); use seek_bits() for longer jumps.
    void skip_bits(unsigned n) noexcept {
        internal::assert_field_width(n);
        ensure(n);
        consume(n);
    }

    /// Reads a two's complement field of n bits and sign extends it.
    ///
    /// @param[in] n field width in bits, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted). With n == 0 nothing is read and the result is 0.
    /// @return the value, in -2^(n-1) .. 2^(n-1) - 1. Bits past the end of the buffer are zero
    ///         (and set overrun()).
    std::int64_t read_signed_bits(unsigned n) noexcept {
        return internal::sign_extend(read_bits(n), n);
    }

    /// Reads a unary coded value: counts 0 bits up to a terminating 1 bit and consumes both.
    ///
    /// Convention: the value v is coded as v zero bits followed by one 1 bit (0 is "1", 3 is
    /// "0001"), in stream order whatever the bit order. This is the code written by
    /// BasicBitWriter::write_unary. The zeros are counted a word at a time with a count of leading
    /// (MsbFirst) or trailing (LsbFirst) zeros of the accumulator.
    ///
    /// The scan cannot run away on a corrupt stream: it stops at the end of the buffer. If no 1
    /// bit is found, every remaining bit is consumed plus one more (as if the missing terminator
    /// had been requested), so overrun() becomes true and bit_position() is size_bits() + 1 (one
    /// more than before when already past the end). The returned count is then the number of zero
    /// bits that were found. The largest value that can be returned is size_bits() - 1.
    ///
    /// @return the number of zero bits before the terminator (or before the end of the buffer).
    std::uint64_t read_unary() noexcept {
        std::uint64_t count = 0;
        for (;;) {
            if (nbits_ < static_cast<std::int64_t>(kMaxFieldBits)) {
                refill();
            }
            if (nbits_ <= 0) {
                drop(1); // buffer exhausted without a terminator
                return count;
            }
            unsigned zeros = 0;
            if constexpr (Order == BitOrder::MsbFirst) {
                zeros = static_cast<unsigned>(std::countl_zero(acc_));
            } else {
                zeros = static_cast<unsigned>(std::countr_zero(acc_));
            }
            if (zeros < static_cast<std::uint64_t>(nbits_)) {
                drop(zeros + 1U); // zeros < nbits_ <= 64, so this is at most 64 bits
                return count + zeros;
            }
            // Only zeros in the valid bits (acc_ bits beyond them may be real stream bits, so
            // zeros can exceed nbits_): take them all and load more.
            count += static_cast<std::uint64_t>(nbits_);
            drop(static_cast<unsigned>(nbits_));
        }
    }

    /// Moves to an absolute bit position.
    ///
    /// Allows going back (rewinding) as well as forward. The usual pattern to look ahead is to
    /// save bit_position() and later seek back to it. A successful seek clears a previous
    /// overrun.
    ///
    /// @param[in] position bit offset from the start of the buffer, 0 to size_bits() inclusive
    ///            (size_bits() is the end of the stream).
    /// @return true when the reader moved; false when position > size_bits(), in which case the
    ///         reader is left exactly as it was.
    bool seek_bits(std::size_t position) noexcept {
        if (position > size_bits()) {
            return false;
        }
        pos_ = position >> 3U;
        acc_ = 0;
        nbits_ = 0;
        skip_bits(static_cast<unsigned>(position & 7U)); // the byte exists when this is not 0
        return true;
    }

    /// Moves to the first bit of the buffer. Same as seek_bits(0), which cannot fail.
    void rewind() noexcept { static_cast<void>(seek_bits(0)); }

    /// Copies whole bytes from a byte aligned position and advances past them.
    ///
    /// Not aligned: returns false, nothing is read, the position and out are unchanged (this is a
    /// state the caller can test with is_byte_aligned() first, so it is not treated as overrun).
    /// Fewer than out.size() bytes left: the available bytes are copied, the rest of out is set
    /// to zero, the position advances by the full size (so overrun() becomes true, like any
    /// other read past the end) and false is returned.
    ///
    /// @param[out] out destination; its size is the number of bytes to read. May be empty (then
    ///             the result only tells whether the position is aligned and not past the end).
    /// @return true when the reader was byte aligned and out.size() bytes were available; false
    ///         otherwise (see above).
    bool read_bytes(std::span<std::uint8_t> out) noexcept {
        const std::size_t position = bit_position();
        if ((position & 7U) != 0) {
            return false;
        }
        const std::size_t first = position >> 3U;
        const std::size_t available = first <= size_ ? size_ - first : 0;
        const std::size_t copied = std::min(out.size(), available);
        if (copied > 0) {
            // False positive of GCC -fanalyzer: copied > 0 implies out.size() > 0, and a span with
            // elements has a valid data pointer, which the analyzer cannot know.
            COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-null-argument")
            COMMON_ANALYZER_IGNORE_BEGIN("-Wanalyzer-possible-null-argument")
            std::memcpy(out.data(), data_ + first, copied);
            COMMON_ANALYZER_IGNORE_END
            COMMON_ANALYZER_IGNORE_END
        }
        if (copied < out.size()) {
            std::memset(out.data() + copied, 0, out.size() - copied);
        }
        const std::size_t end = first + out.size();
        acc_ = 0;
        if (end <= size_) {
            pos_ = end;
            nbits_ = 0;
        } else {
            // Past the end: stay at pos_ == size_ and let nbits_ go negative, as read_bits does.
            pos_ = size_;
            nbits_ = static_cast<std::int64_t>(size_ * 8U) - static_cast<std::int64_t>(end * 8U);
        }
        return copied == out.size() && first <= size_;
    }

    /// Reads one bit and advances.
    ///
    /// @return true for a 1 bit. A bit past the end of the buffer is false (and sets overrun()).
    bool read_bit() noexcept { return read_bits(1) != 0; }

    /// Skips the bits up to the next byte boundary. Does nothing when already aligned.
    ///
    /// Bits past the end of the buffer count as zero, so aligning at the end of the buffer
    /// never overruns unless the position was already past the end.
    ///
    /// @return the value of the skipped bits (0 when none were skipped), so that a parser can
    ///         check that the padding is zero.
    std::uint64_t align_to_byte() noexcept {
        return read_bits(static_cast<unsigned>((8U - (bit_position() & 7U)) & 7U));
    }

    /// Position in bits from the start of the buffer. Counts bits requested past the end too.
    ///
    /// @return the number of bits consumed so far.
    [[nodiscard]] std::size_t bit_position() const noexcept {
        return pos_ * 8U - static_cast<std::size_t>(nbits_);
    }

    /// Size of the buffer in bits.
    ///
    /// @return 8 times the buffer length in bytes.
    [[nodiscard]] std::size_t size_bits() const noexcept { return size_ * 8U; }

    /// Bits still available before the end of the buffer.
    ///
    /// @return size_bits() - bit_position(), or 0 after an overrun.
    [[nodiscard]] std::size_t bits_remaining() const noexcept {
        const std::size_t position = bit_position();
        return position < size_bits() ? size_bits() - position : 0;
    }

    /// Tests the position against a byte boundary.
    ///
    /// @return true when bit_position() is a multiple of 8.
    [[nodiscard]] bool is_byte_aligned() const noexcept { return (bit_position() & 7U) == 0; }

    /// Tests whether every bit of the buffer has been consumed.
    ///
    /// @return true when bit_position() >= size_bits(), which includes an overrun.
    [[nodiscard]] bool at_end() const noexcept { return bit_position() >= size_bits(); }

    /// Tests whether more bits were requested than the buffer holds. Sticky.
    ///
    /// @return true when bit_position() > size_bits().
    [[nodiscard]] bool overrun() const noexcept { return bit_position() > size_bits(); }

  private:
    /// Makes sure the accumulator holds at least n valid bits, unless the buffer is exhausted.
    void ensure(unsigned n) noexcept {
        if (nbits_ < static_cast<std::int64_t>(n)) {
            refill();
        }
    }

    /// The next n bits of the accumulator, as a number.
    [[nodiscard]] std::uint64_t top(unsigned n) const noexcept {
        if constexpr (Order == BitOrder::MsbFirst) {
            // The top n bits of the accumulator, as (acc >> 1) >> (63 - n). A single shift by
            // 64 - n would be undefined for n == 0; this form is valid for every n in 0..56.
            return (acc_ >> 1U) >> (63U - n);
        } else {
            return acc_ & internal::low_mask(n);
        }
    }

    /// Like consume, for 1 to 64 bits: the byte by byte refill can leave 64 valid bits, and a
    /// single shift by 64 is undefined, so the shift is split in two.
    void drop(unsigned n) noexcept {
        if constexpr (Order == BitOrder::MsbFirst) {
            acc_ = (acc_ << (n - 1U)) << 1U;
        } else {
            acc_ = (acc_ >> (n - 1U)) >> 1U;
        }
        nbits_ -= static_cast<std::int64_t>(n);
    }

    /// Drops n bits from the accumulator (0 to 63); the count may go negative (overrun).
    void consume(unsigned n) noexcept {
        if constexpr (Order == BitOrder::MsbFirst) {
            acc_ <<= n;
        } else {
            acc_ >>= n;
        }
        nbits_ -= static_cast<std::int64_t>(n);
    }

    static constexpr std::endian kWire =
        Order == BitOrder::MsbFirst ? std::endian::big : std::endian::little;

    /// Tops the accumulator up to at least 56 valid bits, or to the end of the buffer.
    ///
    /// Precondition: nbits_ < 56, and nbits_ >= 0 unless the buffer is exhausted.
    void refill() noexcept {
        if (size_ - pos_ >= 8U) {
            // Fast path: eight bytes in one load, ORed in just below (above, for LsbFirst) the
            // valid bits. Only whole bytes are then counted as consumed from the buffer, namely
            // (63 - nbits) / 8, which leaves nbits in 56..63. The partial byte that also got
            // into the accumulator is not counted; the next refill ORs the same bits again,
            // which changes nothing (x | x == x), and that avoids any masking here.
            const std::uint64_t word = internal::load_unsigned<kWire, std::uint64_t>(data_ + pos_);
            const auto have = static_cast<unsigned>(nbits_);
            if constexpr (Order == BitOrder::MsbFirst) {
                acc_ |= word >> have;
            } else {
                acc_ |= word << have;
            }
            const unsigned whole_bytes = (63U - have) >> 3U;
            pos_ += whole_bytes;
            nbits_ += static_cast<std::int64_t>(whole_bytes * 8U);
        } else {
            // Tail of the buffer (fewer than eight bytes left, possibly none): byte by byte.
            // When the buffer is exhausted pos_ == size_ and nothing is added, so the
            // accumulator keeps shifting in zeros.
            while (nbits_ <= 56 && pos_ < size_) {
                const auto have = static_cast<unsigned>(nbits_);
                const std::uint64_t byte = data_[pos_];
                if constexpr (Order == BitOrder::MsbFirst) {
                    acc_ |= byte << (56U - have);
                } else {
                    acc_ |= byte << have;
                }
                ++pos_;
                nbits_ += 8;
            }
        }
    }

    const std::uint8_t *data_;
    std::size_t size_;
    std::size_t pos_ = 0;    ///< Index of the next byte to load into the accumulator.
    std::uint64_t acc_ = 0;  ///< Next stream bits; bits beyond nbits_ are zero or true stream bits.
    std::int64_t nbits_ = 0; ///< Valid bits in acc_; negative after an overrun.
};

static_assert(sizeof(BasicBitReader<BitOrder::MsbFirst>) <= 64,
              "BitReader state must stay within one cache line");
// The exact size is a property of 64-bit pointers; on a 32-bit target only the bound above holds.
static_assert(sizeof(void *) != 8 || sizeof(BasicBitReader<BitOrder::MsbFirst>) == 40,
              "BitReader state is 40 bytes");

/// Forward reader for MSB-first streams (CCSDS order).
using BitReader = BasicBitReader<BitOrder::MsbFirst>;
/// Forward reader for LSB-first streams.
using LsbBitReader = BasicBitReader<BitOrder::LsbFirst>;

} // namespace common

#endif // COMMON_BIT_READER_HPP
