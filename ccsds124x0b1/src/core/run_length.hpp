// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_RUN_LENGTH_HPP
#define CCSDS124X0B1_CORE_RUN_LENGTH_HPP

// Hardware-ready core (C++17). The run-length encoding RLE of 5.2.3, in both directions, for the
// only way the standard uses it: on a reversed vector, RLE(<v>) (equations 16 with 15, and 21).
//
// RLE(a) codes, for each '1' of a from the most significant bit down, COUNT of one more than the
// zeros before it, and ends with '10' (equation 10). The most significant bit of <v> is bit 0 of
// v, so RLE(<v>) walks v from bit 0 upward, and each count is the distance from the previous '1'
// (for the first one, its position plus 1). Zeros above the highest '1' of v are not coded, and
// the number of bits of v does not appear in the code.

#include <ccsds124x0b1/core/bit_ops.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/counter_code.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

namespace internal {
inline constexpr std::uint32_t kRunTerminatorBits = 0x2U; ///< '10'
inline constexpr unsigned kRunTerminatorLength = 2U;
} // namespace internal

/// Writes RLE(<v>) of a vector v that is given one word at a time, from word 0 upward, so that v
/// need not be stored. One object codes one vector.
class RunLengthWriter {
  public:
    /// @req 5.2.3 Codes the '1' bits of the next word of v.
    ///
    /// @param[in] word the next 32 bits of v; its least significant bit comes first. No '1' bit
    ///            may be at position kMaxVectorLength of v or above.
    /// @param[in,out] sink the stream (core/stream_interface.hpp).
    template <typename Sink> void put_word(std::uint32_t word, Sink &sink) noexcept {
        while (word != 0U) { // at most 32 times: each pass removes one '1'
            const std::uint32_t position = word_start_ + lowest_one(word);
            write_count(position - next_ + 1U, sink);
            next_ = position + 1U;
            word &= word - 1U;
        }
        word_start_ += kVectorWordBits;
    }

    /// @req 5.2.3 Writes the '10' that ends the code, after the last word.
    ///
    /// @param[in,out] sink the stream (core/stream_interface.hpp).
    template <typename Sink> void finish(Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "RunLengthWriter needs a bit sink");
        sink.write_bits(internal::kRunTerminatorBits, internal::kRunTerminatorLength);
    }

  private:
    std::uint32_t word_start_ = 0U; ///< position in v of bit 0 of the next word
    std::uint32_t next_ = 0U;       ///< one past the position of the last coded '1'
};

/// @req 5.2.3 Writes RLE(<v>).
///
/// @param[in] vector v, with no '1' bit at position kMaxVectorLength or above.
/// @param[in,out] sink the stream (core/stream_interface.hpp).
template <typename Sink>
void write_reversed_run_length(ConstVectorView vector, Sink &sink) noexcept {
    RunLengthWriter writer;
    for (std::size_t w = 0; w < vector.size(); ++w) {
        writer.put_word(vector[w], sink);
    }
    writer.finish(sink);
}

/// @req 5.2.3 Reads RLE(<v>) and gives v.
///
/// @param[in,out] source the stream (core/stream_interface.hpp).
/// @param[in] limit the positions of '1' bits must be below it: F, or a bound on F while F is not
///            known. At most 32 * vector.size() and kMaxVectorLength.
/// @param[out] vector v, all its words written; meaningful only with Status::Ok.
/// @return Status::Ok; Status::TruncatedData when the stream ends inside the code; or
///         Status::InvalidCodedData for a position of `limit` or above, or bits that are no
///         codeword.
template <typename Source>
[[nodiscard]] Status read_reversed_run_length(Source &source, std::uint32_t limit,
                                              VectorView vector) noexcept {
    internal::assert_precondition(limit <= kMaxVectorLength);
    internal::assert_precondition(limit <= vector.size() * kVectorWordBits);
    clear_vector(vector);
    std::uint32_t next = 0U; // one past the position of the last '1'; never above limit
    // At most limit + 1 passes: each one returns or moves `next` up by at least 1.
    for (;;) {
        std::uint32_t count = 0U;
        const Status status = read_count(source, count);
        if (status != Status::Ok) {
            return status;
        }
        if (count == kRunTerminator) {
            return Status::Ok;
        }
        if (count > limit - next) {
            return Status::InvalidCodedData;
        }
        next += count;
        set_bit(vector, next - 1U);
    }
}

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_RUN_LENGTH_HPP
