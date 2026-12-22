// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CCSDS124_HPP
#define CCSDS124X0B1_CCSDS124_HPP

// The public interface of the library: CCSDS 124.0-B-1 compression and decompression of binary
// vectors held in octets (C++23). All memory is the caller's; errors are values (std::expected).
// One object per stream and one call per vector: nothing is held back (2.1).
//
// Compression:
//   1. get compressor_memory_words(F) words of memory and call Compressor::init with F and M_0;
//   2. for each input vector, call Compressor::compress with the parameters of the cycle (3.3.2),
//      the vector_bytes(F) octets of I_t and an output of max_packet_bytes(F) octets. The result
//      says how long o_t is.
//
// Decompression (DERIVED from the compressor):
//   1. get decompressor_memory_words(F) words of memory, for the F of the stream or, when it is
//      not known, for the largest one to be accepted, and call Decompressor::init;
//   2. for each output vector that arrives, call Decompressor::decompress with its octets, the
//      number of output vectors lost just before it, and an output of output_bytes() octets. The
//      result says whether the input vector was reconstructed.
//
// RecoveringDecompressor does the same and can also decode backwards: when a later output vector
// tells enough, it gives the input vectors of earlier ones that could not be decoded when they
// arrived. It needs memory for the output vectors that it keeps
// (recovering_decompressor_memory_words), and each call of decompress() with exactly the octets
// of one output vector.
//
// How input vectors are held in octets is raw_vectors.hpp (not in the standard). How
// output vectors are delimited is not part of the standard (2.2): compress() gives each one alone,
// with zero bits up to a whole octet; decompress() takes octets that start with one and never uses
// what follows it. framing.hpp holds the one way of putting them one after another that the tools
// use; this header does not depend on it.

#include <ccsds124x0b1/bit_stream_adapters.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/decoder.hpp>
#include <ccsds124x0b1/core/encoder.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/params.hpp>
#include <ccsds124x0b1/core/recovering_decoder.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/raw_vectors.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds124 {

/// Why an operation of the library failed.
enum class Error : std::uint8_t {
    InvalidParameter,   ///< a vector length (3.2) or parameters of a cycle (3.3) not allowed
    InsufficientMemory, ///< memory too small; also a learned F above the capacity
    /// Octets that do not hold a vector: not vector_bytes(F) of them, or a fill bit at '1'.
    InvalidVector,
    OutputOverflow,   ///< an output given by the caller is too small
    InvalidCodedData, ///< bits that no compressor writes, at all or after what was decoded
    TruncatedData,    ///< the compressed data ends too early
    /// Only from framing.hpp: an output vector of a stream gives no input vector, so the stream
    /// cannot be followed.
    UndecodableVector,
};

/// The length of one output vector o_t.
struct PacketSize {
    std::uint32_t bits = 0U; ///< the number of bits of o_t
    std::size_t bytes = 0U;  ///< the octets that compress() wrote, ceil(bits / 8)
};

/// @param[in] length F, 1 to kMaxVectorLength.
/// @return the words of memory of a compressor: those of the core and one vector for I_t.
[[nodiscard]] constexpr std::size_t compressor_memory_words(std::uint32_t length) noexcept {
    return encoder_memory_words(length) + word_count(length);
}

/// @param[in] length F, or the largest F to be accepted, 1 to kMaxVectorLength.
/// @return the words of memory of a decompressor.
[[nodiscard]] constexpr std::size_t decompressor_memory_words(std::uint32_t length) noexcept {
    return decoder_memory_words(length);
}

/// @param[in] length F, or the largest F to be accepted, 1 to kMaxVectorLength.
/// @param[in] records the output vectors that can be kept, at most kMaxKeptOutputVectors.
/// @return the words of memory of a decompressor that also decodes backwards.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): length and number are conventional
[[nodiscard]] constexpr std::size_t
recovering_decompressor_memory_words(std::uint32_t length, std::size_t records) noexcept {
    return recovering_memory_words(length, records);
}

/// The output that compress() asks for. The bound is max_packet_bits() of core/encoder.hpp, which
/// is not in the standard.
///
/// @param[in] length F, 1 to kMaxVectorLength.
/// @return the most octets that one output vector takes.
[[nodiscard]] constexpr std::size_t max_packet_bytes(std::uint32_t length) noexcept {
    return octets_for_bits(max_packet_bits(length));
}

namespace internal {

/// @param[in] status a status of Decoder::decode other than Status::Ok.
/// @return the matching error.
[[nodiscard]] constexpr Error to_decoding_error(Status status) noexcept {
    if (status == Status::TruncatedData) {
        return Error::TruncatedData;
    }
    if (status == Status::InsufficientMemory) {
        return Error::InsufficientMemory;
    }
    return Error::InvalidCodedData;
}

/// @param[in] words the words of the memory of a decompressor.
/// @return the largest vector length that it can hold, 0 to kMaxVectorLength.
[[nodiscard]] constexpr std::uint32_t largest_length_held(std::size_t words) noexcept {
    const std::size_t each = words / kDecoderVectors; // words of one vector
    if (each >= word_count(kMaxVectorLength)) {
        return kMaxVectorLength;
    }
    return static_cast<std::uint32_t>(each) * kVectorWordBits;
}

/// @param[in] words the words of the memory of a recovering decompressor.
/// @param[in] records the output vectors that it can keep, at most kMaxKeptOutputVectors.
/// @return the largest vector length that it can hold, 0 to kMaxVectorLength.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): words and number are conventional
[[nodiscard]] constexpr std::uint32_t largest_length_recovered(std::size_t words,
                                                               std::size_t records) noexcept {
    // The words needed grow with the length, in steps of one word of a vector.
    for (std::uint32_t count = word_count(kMaxVectorLength); count != 0U; --count) {
        const std::uint32_t length = held_length(count * kVectorWordBits);
        if (recovering_memory_words(length, records) <= words) {
            return length;
        }
    }
    return 0U;
}

} // namespace internal

/// Compressor of one stream.
class Compressor {
  public:
    /// @req 3.2 3.3.1 Starts a stream: the next input vector is I_0.
    ///
    /// @param[in] vector_length F.
    /// @param[in] initial_mask M_0, vector_bytes(F) octets (raw_vectors.hpp). It is copied.
    /// @param[in] memory at least compressor_memory_words(F) words, not initialized by the
    ///            caller; it must outlive the compressor.
    /// @return nothing, or Error::InvalidParameter for F outside 1 to 2^16 - 1,
    ///         Error::InvalidVector for octets that do not hold M_0, or
    ///         Error::InsufficientMemory. With an error the compressor is as before the call, and
    ///         the memory has not been written.
    [[nodiscard]] std::expected<void, Error> init(std::uint32_t vector_length,
                                                  std::span<const std::uint8_t> initial_mask,
                                                  std::span<std::uint32_t> memory) noexcept {
        if (validate_vector_length(vector_length) != Status::Ok) {
            return std::unexpected(Error::InvalidParameter);
        }
        if (!is_raw_vector(initial_mask, vector_length)) {
            return std::unexpected(Error::InvalidVector);
        }
        if (memory.size() < compressor_memory_words(vector_length)) {
            return std::unexpected(Error::InsufficientMemory);
        }
        const VectorView block(memory.data(), memory.size());
        const std::size_t words = word_count(vector_length);
        input_ = subview(block, 0U, words);
        const EncoderMemory encoder_memory = make_encoder_memory(
            subview(block, words, encoder_memory_words(vector_length)), vector_length);
        read_raw_vector(initial_mask, vector_length, input_);
        // F and the memory were checked above, so the core cannot refuse.
        [[maybe_unused]] const Status status =
            encoder_.init(vector_length, read_only(input_), encoder_memory);
        internal::assert_precondition(status == Status::Ok);
        length_ = vector_length;
        return {};
    }

    /// @req 5.3.1 Compresses the next input vector into its output vector o_t.
    ///
    /// Call only after a successful init() (caller contract, asserted).
    ///
    /// @param[in] params R_t, p_t, f_t and r_t (3.3.2); f_t and r_t must be true when
    ///            t <= R_t (they are not forced).
    /// @param[in] input I_t, vector_bytes(F) octets (raw_vectors.hpp).
    /// @param[out] output at least max_packet_bytes(F) octets, apart from the input. The first
    ///             PacketSize::bytes hold o_t, its first bit the most significant bit of the
    ///             first octet, with zero bits after its last one. The octets after those have
    ///             no meaning and may have been changed.
    /// @return the length of o_t, or Error::InvalidVector for octets that do not hold I_t,
    ///         Error::OutputOverflow for a smaller output, or Error::InvalidParameter for
    ///         parameters that 3.3.2 does not allow at this t. With an error nothing was
    ///         written, and the compressor still waits for I_t.
    [[nodiscard]] std::expected<PacketSize, Error>
    compress(const CycleParams &params, std::span<const std::uint8_t> input,
             std::span<std::uint8_t> output) noexcept {
        internal::assert_precondition(length_ != 0U); // init() succeeded
        if (!is_raw_vector(input, length_)) {
            return std::unexpected(Error::InvalidVector);
        }
        // With room for the longest o_t the sink cannot overflow, which would lose bits of a
        // cycle that has already happened.
        if (output.size() < max_packet_bytes(length_)) {
            return std::unexpected(Error::OutputOverflow);
        }
        read_raw_vector(input, length_, input_);
        PackerSink sink(output);
        if (encoder_.encode(params, read_only(input_), sink) != Status::Ok) {
            return std::unexpected(Error::InvalidParameter);
        }
        sink.finish();
        const auto bits = static_cast<std::uint32_t>(sink.bit_count());
        return PacketSize{.bits = bits, .bytes = octets_for_bits(bits)};
    }

    /// @return F, or 0 before a successful init().
    [[nodiscard]] std::uint32_t vector_length() const noexcept { return length_; }

  private:
    Encoder encoder_;
    VectorView input_;          ///< I_t as words of the core
    std::uint32_t length_ = 0U; ///< F
};

/// Decompressor of one stream, forwards only. DERIVED, see core/decoder.hpp.
class Decompressor {
  public:
    /// @req 3.2 Starts a stream, with no mask and no vector.
    ///
    /// @param[in] memory at least decompressor_memory_words(F) words, or with F unknown at least
    ///            decompressor_memory_words(1), not initialized by the caller; it must outlive
    ///            the decompressor.
    /// @param[in] vector_length F, or 0 to learn it from the first output vector that carries it
    ///            and is accepted (one with r_t = 1). With 0, the size of the memory bounds the
    ///            accepted F: see capacity().
    /// @return nothing, or Error::InvalidParameter for a length above 2^16 - 1, or
    ///         Error::InsufficientMemory. With an error the decompressor is as before the call.
    [[nodiscard]] std::expected<void, Error> init(std::span<std::uint32_t> memory,
                                                  std::uint32_t vector_length = 0U) noexcept {
        if (vector_length > kMaxVectorLength) {
            return std::unexpected(Error::InvalidParameter);
        }
        const std::uint32_t largest =
            vector_length != 0U ? vector_length : internal::largest_length_held(memory.size());
        if (largest == 0U || memory.size() < decompressor_memory_words(largest)) {
            return std::unexpected(Error::InsufficientMemory);
        }
        const VectorView block(memory.data(), memory.size());
        // The length and the memory were checked above, so the core cannot refuse.
        [[maybe_unused]] const Status status =
            decoder_.init(vector_length, make_decoder_memory(block, largest));
        internal::assert_precondition(status == Status::Ok);
        return {};
    }

    /// @req 5.3.1 Decompresses one output vector. DERIVED (see core/decoder.hpp).
    ///
    /// Call only after a successful init() (caller contract, asserted).
    ///
    /// @param[in] packet octets that start with o_t, its first bit the most significant bit of
    ///            the first one. What follows o_t is not used.
    /// @param[in] loss the output vectors lost just before this one: those that were not given to
    ///            this function (see LossCount in core/decoder.hpp). A count that is too low can
    ///            make the decompressor deliver wrong data without noticing.
    /// @param[out] vector at least output_bytes() octets, apart from the packet. When the
    ///             result says that the vector was delivered, the first
    ///             vector_bytes(vector_length()) hold I_t (raw_vectors.hpp); otherwise nothing is
    ///             written.
    /// @return what was obtained; not obtaining the vector is not an error. The errors are
    ///         Error::OutputOverflow for a smaller output, with which the packet was not looked
    ///         at and nothing changed; and, with F, mask and vector as before and the output
    ///         vector counted as one more since they were current (the caller must not add it
    ///         to a later loss count): Error::InvalidCodedData, Error::TruncatedData, or
    ///         Error::InsufficientMemory for an F, learned from o_t, above capacity(). While F
    ///         is unknown, a stream with F above capacity() can also give
    ///         Error::InvalidCodedData: for a coded position of capacity() or above, which comes
    ///         before F in o_t.
    [[nodiscard]] std::expected<DecodeResult, Error>
    decompress(std::span<const std::uint8_t> packet, const LossCount &loss,
               std::span<std::uint8_t> vector) noexcept {
        // Asked before decoding: once the state has moved on, it is too late to refuse.
        if (vector.size() < output_bytes()) {
            return std::unexpected(Error::OutputOverflow);
        }
        UnpackerSource source(packet);
        DecodeResult result;
        const Status status = decoder_.decode(source, loss, result);
        if (status != Status::Ok) {
            return std::unexpected(internal::to_decoding_error(status));
        }
        if (result.vector_delivered) {
            const std::uint32_t length = decoder_.vector_length();
            write_raw_vector(decoder_.vector(), length, vector.first(vector_bytes(length)));
        }
        return result;
    }

    /// @return F, or 0 while it is unknown.
    [[nodiscard]] std::uint32_t vector_length() const noexcept { return decoder_.vector_length(); }

    /// @return the largest vector length that this decompressor accepts, 0 before init().
    [[nodiscard]] std::uint32_t capacity() const noexcept { return decoder_.capacity(); }

    /// @return the octets that decompress() asks for in its output: vector_bytes(F), or, while F
    ///         is unknown, vector_bytes(capacity()).
    [[nodiscard]] std::size_t output_bytes() const noexcept {
        return vector_bytes(vector_length() != 0U ? vector_length() : capacity());
    }

  private:
    Decoder decoder_;
};

/// Decompressor of one stream that also decodes backwards, for a transport that delimits output
/// vectors. DERIVED, see core/recovering_decoder.hpp, which also states when what it delivers is
/// right. It does not hold an output vector against what earlier ones said, as Decompressor does
/// (core/decoder.hpp): nothing of that kind stops one that would resynchronize it.
class RecoveringDecompressor {
  public:
    /// @req 3.2 Starts a stream, with no mask, no vector and nothing kept.
    ///
    /// @param[in] memory at least recovering_decompressor_memory_words(F, records.size()) words,
    ///            or with F unknown at least that for F = 1, not initialized by the caller; it
    ///            must outlive the decompressor.
    /// @param[in] records one for each output vector that can be kept for backward decoding, at
    ///            most 2^16 - 1 of them; may be empty. Not initialized by the caller; they must
    ///            outlive the decompressor.
    /// @param[in] vector_length F, or 0 to learn it, as in Decompressor::init. With 0, the size
    ///            of the memory and the number of records bound the accepted F: see capacity().
    /// @return nothing, or Error::InvalidParameter for a length above 2^16 - 1 or too many
    ///         records, or Error::InsufficientMemory. With an error the decompressor must not be
    ///         used.
    [[nodiscard]] std::expected<void, Error> init(std::span<std::uint32_t> memory,
                                                  std::span<KeptOutputVector> records,
                                                  std::uint32_t vector_length = 0U) noexcept {
        if (vector_length > kMaxVectorLength || records.size() > kMaxKeptOutputVectors) {
            return std::unexpected(Error::InvalidParameter);
        }
        const std::uint32_t largest =
            vector_length != 0U ? vector_length
                                : internal::largest_length_recovered(memory.size(), records.size());
        if (largest == 0U ||
            memory.size() < recovering_decompressor_memory_words(largest, records.size())) {
            return std::unexpected(Error::InsufficientMemory);
        }
        const RecoveringMemory parts =
            make_recovering_memory(VectorView(memory.data(), memory.size()), largest,
                                   ArrayView<KeptOutputVector>(records.data(), records.size()));
        // The length and the memory were checked above, so the core cannot refuse.
        [[maybe_unused]] const Status status = decoder_.init(vector_length, parts);
        internal::assert_precondition(status == Status::Ok);
        return {};
    }

    /// @req 5.3.1 Decompresses one output vector, and then, backwards, what it makes possible
    /// among the output vectors that are kept. DERIVED (see core/recovering_decoder.hpp).
    ///
    /// Call only after a successful init() (caller contract, asserted).
    ///
    /// @param[in] unit the octets that the transport gives for one output vector: o_t, its first
    ///            bit the most significant bit of the first octet, and zero bits up to a whole
    ///            octet after its last one, as compress() gives it. Fewer or more octets, and a
    ///            fill bit at '1', are refused where the end of o_t can be found.
    /// @param[in] loss the output vectors missing just before this one (see LossCount in
    ///            core/decoder.hpp); for the first unit, its time index. A count that is too low
    ///            can make the decompressor deliver wrong data without noticing.
    /// @param[out] vector at least output_bytes() octets, apart from the unit. It serves for
    ///             every vector that is delivered, one after the other: for the earlier ones
    ///             during the calls of `earlier`, and for I_t when the call returns with a
    ///             result that says that it was delivered. Otherwise its content has no meaning.
    /// @param[in] earlier called as earlier(back, octets) once for every input vector of an
    ///            earlier output vector that this call obtains, oldest first: the vector of time
    ///            t - back, vector_bytes(F) octets of `vector`, valid during the call only. It
    ///            must not call this object, except vector_length(). It must not throw. `back`
    ///            is exact: an input vector that lies more than 2^32 - 1 back is not delivered.
    /// @return as Decompressor::decompress.
    template <typename Sink>
    [[nodiscard]] std::expected<DecodeResult, Error>
    decompress(std::span<const std::uint8_t> unit, const LossCount &loss,
               std::span<std::uint8_t> vector, Sink &&earlier) noexcept {
        // Asked before decoding: once the state has moved on, it is too late to refuse.
        if (vector.size() < output_bytes()) {
            return std::unexpected(Error::OutputOverflow);
        }
        // A unit above every output vector and its fill only has to stay too long.
        const std::size_t most = max_packet_bytes(kMaxVectorLength) + 1U;
        const std::span<const std::uint8_t> used = unit.first(std::min(unit.size(), most));
        const UnpackerSource source(used);
        DecodeResult result;
        const Status status =
            decoder_.decode(source, static_cast<std::uint32_t>(used.size() * 8U), loss, result,
                            [this, &vector, &earlier](const RecoveredVector &found) noexcept {
                                const std::uint32_t length = decoder_.vector_length();
                                const std::span<std::uint8_t> octets =
                                    vector.first(vector_bytes(length));
                                write_raw_vector(found.vector, length, octets);
                                earlier(found.back, std::span<const std::uint8_t>(octets));
                            });
        if (status != Status::Ok) {
            return std::unexpected(internal::to_decoding_error(status));
        }
        if (result.vector_delivered) {
            const std::uint32_t length = decoder_.vector_length();
            write_raw_vector(decoder_.vector(), length, vector.first(vector_bytes(length)));
        }
        return result;
    }

    /// @return F, or 0 while it is unknown.
    [[nodiscard]] std::uint32_t vector_length() const noexcept { return decoder_.vector_length(); }

    /// @return the largest vector length that this decompressor accepts, 0 before init().
    [[nodiscard]] std::uint32_t capacity() const noexcept { return decoder_.capacity(); }

    /// @return as Decompressor::output_bytes.
    [[nodiscard]] std::size_t output_bytes() const noexcept {
        return vector_bytes(vector_length() != 0U ? vector_length() : capacity());
    }

  private:
    RecoveringDecoder decoder_;
};

} // namespace ccsds124

#endif // CCSDS124X0B1_CCSDS124_HPP
