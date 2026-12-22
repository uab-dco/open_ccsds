// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS121X0B3_CORE_FS_CODE_HPP
#define CCSDS121X0B3_CORE_FS_CODE_HPP

// Hardware-ready core (C++17). The fundamental sequence (FS) codeword of 3.2: m zeros followed by
// a one, for any m, written and read in pieces of at most 32 bits.

#include <ccsds121x0b3/core/contracts.hpp>
#include <ccsds121x0b3/core/status.hpp>
#include <ccsds121x0b3/core/stream_interface.hpp>

#include <cstdint>

namespace ccsds121 {

/// Largest m that write_fs accepts: 2^32, a little more than the largest FS codeword of a sample
/// (2^32 - 1 zeros for n = 32 and k = 0). The pieces of 32 zeros make the loop bounded by 2^27.
inline constexpr std::uint64_t kMaxFsValue = std::uint64_t{1} << 32U;

/// @req 3.2.1 table 3-1 Length of the FS codeword of m.
///
/// @param[in] m the number of zeros, less than 2^64 - 1.
/// @return m + 1.
[[nodiscard]] constexpr std::uint64_t fs_length(std::uint64_t m) noexcept {
    internal::assert_at_most(m, ~std::uint64_t{0} - 1U);
    return m + 1U;
}

/// @req 3.2.1 table 3-1 Writes the FS codeword of m: m zeros and a one. This is also the codeword
/// of the split-sample options for the integer part of a sample (3.3.1) and of the zero-block
/// and second-extension options (3.4.2, table 3-2).
///
/// @tparam Sink a bit sink (stream_interface.hpp).
/// @param[in,out] sink the stream.
/// @param[in] m the number of zeros, 0 to kMaxFsValue.
template <typename Sink> void write_fs(Sink &sink, std::uint64_t m) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
    internal::assert_at_most(m, kMaxFsValue);
    // Pieces of 32 zeros, then the rest of the zeros and the one in a single write (value 1 in
    // r + 1 bits is r zeros and a one).
    std::uint64_t left = m;
    while (left >= 32U) {
        sink.write_bits(0U, 32U);
        left -= 32U;
    }
    sink.write_bits(1U, static_cast<unsigned>(left) + 1U);
}

/// @req 3.2.1 table 3-1 Reads an FS codeword: counts the zeros up to the first one.
///
/// A codeword with more than `limit` zeros is refused. The scan consumes the stream in pieces of
/// 32 bits, so when the stream ends before any one the answer is Status::TruncatedData, except
/// that Status::InvalidCodedData is given as soon as a whole piece of zeros read from the stream
/// brings the count above the limit (so a stream of z zeros and no one gives InvalidCodedData at
/// least when z >= limit + 32, and Status::TruncatedData when z <= limit).
///
/// @tparam Source a bit source (stream_interface.hpp).
/// @param[in,out] source the stream; advanced past the codeword when the result is Ok, otherwise
///            in an unspecified place (the caller stops).
/// @param[in] limit the largest number of zeros that is allowed.
/// @param[out] m the number of zeros; written only when the result is Ok.
/// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData.
template <typename Source>
[[nodiscard]] Status read_fs(Source &source, std::uint64_t limit, std::uint64_t &m) noexcept {
    static_assert(is_bit_source<Source>::value, "Source must be a bit source");
    std::uint64_t zeros = 0U;
    for (;;) { // each pass consumes 32 bits of a finite stream, or ends
        const std::uint32_t piece = source.peek_bits(32U);
        if (piece != 0U) {
            // The first one is in this piece: count the zeros in front of it.
            unsigned lead = 0U;
            while ((piece & (0x80000000U >> lead)) == 0U) { // at most 31 passes
                lead += 1U;
            }
            if (zeros + lead > limit) {
                return Status::InvalidCodedData;
            }
            source.skip_bits(lead + 1U);
            m = zeros + lead;
            return Status::Ok;
        }
        source.skip_bits(32U);
        if (source.overrun()) {
            return Status::TruncatedData;
        }
        zeros += 32U;
        if (zeros > limit) {
            return Status::InvalidCodedData;
        }
    }
}

} // namespace ccsds121

#endif // CCSDS121X0B3_CORE_FS_CODE_HPP
