// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef COMMON_BIT_WRITER_HPP
#define COMMON_BIT_WRITER_HPP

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

/// Bit writer into a caller-owned byte buffer of fixed capacity.
///
/// Typical use:
/// \code
/// std::array<std::uint8_t, 64> storage;
/// common::BitWriter writer(storage);          // MSB first
/// writer.write_bit(true);
/// writer.write_bits(0x1ABC, 13);
/// if (!writer.finish()) { /* the buffer was too small */ }
/// std::span<const std::uint8_t> encoded(storage.data(), writer.size_bytes());
/// \endcode
///
/// End of stream. Writing past the capacity is never an error at the call site: the bits that do
/// not fit are dropped and the writer remembers it. overflow() is true exactly when more bits were
/// written than the capacity holds; it is sticky, so an encoder may write a whole frame and test
/// overflow() (or the result of finish()) once. Filling the buffer exactly is not an overflow.
///
/// Buffer contents. Bytes are final only after finish(); until then the last, incomplete byte is
/// held in the writer. Within the capacity, the writer may store zero bytes beyond the current end
/// of the stream (up to seven), and later writes overwrite them. It never writes outside the
/// capacity.
///
/// Design. A 64-bit accumulator holds the bits not yet stored
/// (always fewer than eight between calls). Each write ORs the field into it and then stores all
/// eight accumulator bytes with one unaligned memcpy, advancing the output by the number of
/// whole bytes in it. That store is unconditional, so there is no data dependent branch for
/// "is a byte complete". The one branch left is the bounds test that selects the byte-by-byte
/// store within eight bytes of the end of the buffer; it is predictable, and overflow itself costs
/// nothing because the byte count simply keeps growing beyond the capacity.
///
/// Size: 40 bytes.
///
/// @tparam Order bit order of the stream.
template <BitOrder Order> class BasicBitWriter {
  public:
    /// Maximum width of one write_bits call.
    static constexpr unsigned kMaxFieldBits = common::kMaxFieldBits;
    /// Largest value accepted by write_unary.
    static constexpr std::uint64_t kMaxUnary = 0xFFFFFFFFU;

    /// Creates a writer positioned at the first bit of the buffer.
    ///
    /// @param[out] bytes the destination. Not owned: it must stay valid while the writer is used.
    ///             Its content is overwritten from the start. May be empty (then every write is
    ///             an overflow).
    explicit BasicBitWriter(std::span<std::uint8_t> bytes) noexcept
        : data_(bytes.data()), capacity_(bytes.size()) {}

    /// Appends a field of n bits.
    ///
    /// MsbFirst: the most significant bit of the field is written first. LsbFirst: the least
    /// significant bit is written first.
    ///
    /// @param[in] value the field, in the low n bits. The upper bits must be zero (caller contract,
    ///            asserted); they are not masked, to keep the hot path short.
    /// @param[in] n field width in bits, 0 to kMaxFieldBits (56). 0 writes nothing (and value
    ///            must then be 0).
    void write_bits(std::uint64_t value, unsigned n) noexcept {
        internal::assert_field_width(n);
        internal::assert_fits_unsigned(value, n);
        if constexpr (Order == BitOrder::MsbFirst) {
            // Place the field right below the pending bits. (value << 1) << (63 - pending - n) is
            // value << (64 - pending - n) without the undefined shift by 64 when both are 0.
            // pending + n <= 7 + 56 = 63, so the amount never underflows.
            acc_ |= (value << 1U) << (63U - nbits_ - n);
        } else {
            acc_ |= value << nbits_;
        }
        nbits_ += n;
        flush();
    }

    /// Appends one bit.
    ///
    /// @param[in] bit the bit to write.
    void write_bit(bool bit) noexcept { write_bits(bit ? 1U : 0U, 1); }

    /// Appends zero bits up to the next byte boundary. Does nothing when already aligned.
    void align_to_byte() noexcept {
        // pending is 0..7: this makes it 0 or 8. The padding is already zero in the accumulator.
        nbits_ = (nbits_ + 7U) & ~7U;
        flush();
    }

    /// Completes the stream: pads with zero bits to a byte boundary and stores every pending
    /// byte. Writing may continue afterwards (the stream then simply is byte aligned here).
    ///
    /// @return true when everything written so far fits in the buffer, false after an overflow.
    bool finish() noexcept {
        align_to_byte();
        return !overflow();
    }

    /// Appends a two's complement field of n bits.
    ///
    /// @param[in] value the value, in -2^(n-1) .. 2^(n-1) - 1 (caller contract, asserted). With
    ///            n == 0 the value must be 0 and nothing is written.
    /// @param[in] n field width in bits, 0 to kMaxFieldBits (56). Larger values are a caller
    ///            contract violation (asserted).
    void write_signed_bits(std::int64_t value, unsigned n) noexcept {
        internal::assert_field_width(n);
        internal::assert_fits_signed(value, n);
        write_bits(static_cast<std::uint64_t>(value) & internal::low_mask(n), n);
    }

    /// Appends a unary code: value zero bits followed by one 1 bit (0 is "1", 3 is "0001"), in
    /// stream order whatever the bit order. Read back with BasicBitReader::read_unary.
    ///
    /// Writes value + 1 bits. Beyond the capacity the bits are dropped and overflow() becomes
    /// true, as for any other write.
    ///
    /// @param[in] value the number of zero bits, 0 to kMaxUnary (2^32 - 1; larger values are a
    ///            caller contract violation, asserted). The bound keeps the work of one call
    ///            finite (about value / 56 steps).
    void write_unary(std::uint64_t value) noexcept {
        internal::assert_unary_value(value, kMaxUnary);
        std::uint64_t zeros = value;
        while (zeros >= kMaxFieldBits) {
            write_bits(0, kMaxFieldBits);
            zeros -= kMaxFieldBits;
        }
        // The last bit written is the terminating 1: the least significant bit of the field when
        // MSB first, bit number zeros when LSB first (the first bit of the field is bit 0).
        const auto count = static_cast<unsigned>(zeros);
        if constexpr (Order == BitOrder::MsbFirst) {
            write_bits(1U, count + 1U);
        } else {
            write_bits(std::uint64_t{1} << count, count + 1U);
        }
    }

    /// Appends whole bytes at a byte aligned position.
    ///
    /// Not aligned: returns false and writes nothing (test is_byte_aligned() or call
    /// align_to_byte() first). Not enough room: the bytes that fit are copied, the position
    /// advances by the full size so overflow() becomes true (like any other write past the
    /// capacity), and false is returned.
    ///
    /// @param[in] bytes the data to append. May be empty (then the result only tells whether the
    ///            writer is aligned and not overflowed).
    /// @return true when the writer was byte aligned and all bytes fit; false otherwise.
    bool write_bytes(std::span<const std::uint8_t> bytes) noexcept {
        if (nbits_ != 0) {
            return false;
        }
        const std::size_t room = pos_ <= capacity_ ? capacity_ - pos_ : 0;
        const std::size_t copied = std::min(bytes.size(), room);
        if (copied > 0) {
            std::memcpy(data_ + pos_, bytes.data(), copied);
        }
        pos_ += bytes.size();
        return copied == bytes.size() && pos_ <= capacity_;
    }

    /// Completes a stream that will be read backward: writes the end mark (a single 1 bit), pads
    /// with zero bits to a byte boundary and stores every pending byte. Equivalent to
    /// write_bit(true) followed by finish(). The result is what BasicBackwardBitReader expects.
    ///
    /// @return true when everything written so far, the mark included, fits in the buffer, false
    ///         after an overflow.
    bool finish_with_end_mark() noexcept {
        write_bit(true);
        return finish();
    }

    /// Position in bits from the start of the buffer. Counts bits dropped by an overflow too.
    ///
    /// @return the number of bits written so far.
    [[nodiscard]] std::size_t bit_position() const noexcept { return pos_ * 8U + nbits_; }

    /// Number of bytes the stream occupies, counting a final incomplete byte as one.
    ///
    /// Meaningful when overflow() is false; bytes are final once finish() has been called.
    ///
    /// @return ceil(bit_position() / 8).
    [[nodiscard]] std::size_t size_bytes() const noexcept { return pos_ + (nbits_ > 0 ? 1U : 0U); }

    /// Capacity of the buffer in bits.
    ///
    /// @return 8 times the buffer length in bytes.
    [[nodiscard]] std::size_t capacity_bits() const noexcept { return capacity_ * 8U; }

    /// Bits that still fit in the buffer.
    ///
    /// @return capacity_bits() - bit_position(), or 0 after an overflow.
    [[nodiscard]] std::size_t bits_remaining() const noexcept {
        const std::size_t position = bit_position();
        return position < capacity_bits() ? capacity_bits() - position : 0;
    }

    /// Tests the position against a byte boundary.
    ///
    /// @return true when bit_position() is a multiple of 8.
    [[nodiscard]] bool is_byte_aligned() const noexcept { return nbits_ == 0; }

    /// Tests whether more bits were written than the buffer holds. Sticky.
    ///
    /// @return true when bit_position() > capacity_bits().
    [[nodiscard]] bool overflow() const noexcept { return bit_position() > capacity_bits(); }

  private:
    static constexpr std::endian kWire =
        Order == BitOrder::MsbFirst ? std::endian::big : std::endian::little;

    /// Stores the pending bytes and keeps only the sub-byte remainder in the accumulator.
    void flush() noexcept {
        const unsigned whole_bytes = nbits_ >> 3U;
        if (pos_ + 8U <= capacity_) {
            // Fast path: all eight accumulator bytes, the unfinished one included, in one store.
            // The bytes after the whole ones are not final; the next store overwrites them.
            internal::store_unsigned<kWire, std::uint64_t>(data_ + pos_, acc_);
        } else {
            // Within eight bytes of the end, or past it: store the whole bytes that still fit.
            // pos_ keeps growing past the capacity, which is what overflow() looks at.
            for (unsigned i = 0; i < whole_bytes; ++i) {
                if (pos_ + i < capacity_) {
                    unsigned shift = 0;
                    if constexpr (Order == BitOrder::MsbFirst) {
                        shift = 56U - 8U * i;
                    } else {
                        shift = 8U * i;
                    }
                    data_[pos_ + i] = static_cast<std::uint8_t>(acc_ >> shift);
                }
            }
        }
        pos_ += whole_bytes;
        // whole_bytes is at most 7, so the shift is at most 56.
        if constexpr (Order == BitOrder::MsbFirst) {
            acc_ <<= 8U * whole_bytes;
        } else {
            acc_ >>= 8U * whole_bytes;
        }
        nbits_ &= 7U;
    }

    std::uint8_t *data_;
    std::size_t capacity_;
    std::size_t pos_ = 0;   ///< Bytes already stored (or dropped) from the accumulator.
    std::uint64_t acc_ = 0; ///< Pending bits: top-aligned (MsbFirst) or bottom-aligned.
    unsigned nbits_ = 0;    ///< Number of pending bits, 0..7 between calls.
};

static_assert(sizeof(BasicBitWriter<BitOrder::MsbFirst>) <= 64,
              "BitWriter state must stay within one cache line");
// The exact size is a property of 64-bit pointers; on a 32-bit target only the bound above holds.
static_assert(sizeof(void *) != 8 || sizeof(BasicBitWriter<BitOrder::MsbFirst>) == 40,
              "BitWriter state is 40 bytes");

/// Writer for MSB-first streams (CCSDS order).
using BitWriter = BasicBitWriter<BitOrder::MsbFirst>;
/// Writer for LSB-first streams.
using LsbBitWriter = BasicBitWriter<BitOrder::LsbFirst>;

} // namespace common

#endif // COMMON_BIT_WRITER_HPP
