// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_FRAMING_HPP
#define CCSDS124X0B1_FRAMING_HPP

// Software library (C++23). One way of putting the output vectors of a stream into one block of
// octets, which is what the files of the tools hold.
//
// NOT FROM THE STANDARD, which leaves packaging to the mission (2.2). Here
// each o_t is followed by zero bits up to a whole octet, and these pieces follow one another with
// nothing between them: no length, no marker, no count, no check data. Writing it needs no code:
// it is what Compressor::compress() gives, one result after another.
//
// Reading it needs the decompressor, because only it finds where an output vector ends. So only a
// whole stream can be taken apart: from I_0 on, with nothing lost, or at least one that gives an
// input vector for every output vector. A stream that was cut between two output vectors cannot
// be told from a shorter one. ccsds124.hpp does not depend on this header.

#include <ccsds124x0b1/ccsds124.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/decoder.hpp>
#include <ccsds124x0b1/raw_vectors.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds124 {

/// Takes a framed stream apart, one output vector at a time.
class FramedReader {
  public:
    /// @param[in] stream the framed stream, possibly empty; it is not copied and must stay valid
    ///            and unchanged.
    explicit FramedReader(std::span<const std::uint8_t> stream) noexcept : stream_(stream) {}

    /// @return whether every octet has been used.
    [[nodiscard]] bool at_end() const noexcept { return position_ == stream_.size(); }

    /// @return the octet at which the next output vector starts.
    [[nodiscard]] std::size_t position() const noexcept { return position_; }

    /// Decompresses the next output vector of the stream, with nothing lost before it.
    ///
    /// Call only when at_end() is false (caller contract, asserted). After an error the stream
    /// cannot be followed any further: do not call again with the same decompressor.
    ///
    /// @param[in,out] decompressor the decompressor of this stream, started with
    ///                Decompressor::init before the first call and given to every call.
    /// @param[out] vector at least decompressor.output_bytes() octets. With a result, the first
    ///             vector_bytes(F) hold the input vector.
    /// @return what was obtained, always with the vector delivered. The errors are those of
    ///         Decompressor::decompress; Error::UndecodableVector for an output vector that
    ///         gives no input vector (the stream does not start where it should, or it is not a
    ///         stream of this framing); and Error::InvalidCodedData for a fill bit at '1'. With
    ///         an error position() stays.
    [[nodiscard]] std::expected<DecodeResult, Error> next(Decompressor &decompressor,
                                                          std::span<std::uint8_t> vector) noexcept {
        internal::assert_precondition(!at_end());
        const std::span<const std::uint8_t> rest = stream_.subspan(position_);
        // Nothing says that the first one of the stream is o_0, so its time index is not
        // claimed (LossCount in core/decoder.hpp); after it, nothing is missing.
        const LossCount loss{.known = position_ != 0U, .lost = 0U};
        const std::expected<DecodeResult, Error> result =
            decompressor.decompress(rest, loss, vector);
        if (!result.has_value()) {
            return std::unexpected(result.error());
        }
        if (!(*result).vector_delivered) {
            return std::unexpected(Error::UndecodableVector);
        }
        // The vector was delivered, so the whole of o_t was read: it takes at least one octet.
        const auto bits = static_cast<std::uint32_t>((*result).bits_consumed);
        const std::size_t octets = octets_for_bits(bits);
        if (!has_zero_fill(rest.first(octets), bits)) {
            return std::unexpected(Error::InvalidCodedData);
        }
        position_ += octets;
        return result;
    }

  private:
    std::span<const std::uint8_t> stream_;
    std::size_t position_ = 0U; ///< never above stream_.size()
};

} // namespace ccsds124

#endif // CCSDS124X0B1_FRAMING_HPP
