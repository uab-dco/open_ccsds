// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_DECODER_HPP
#define CCSDS124X0B1_CORE_DECODER_HPP

// Hardware-ready core (C++17). Decompression of one output vector at a time, forwards. Decoding
// earlier output vectors backwards is core/recovering_decoder.hpp, which is built on this.
//
// DERIVED, all of it: the standard specifies the compressor only. What the decoder keeps, when it can decode and what it refuses follow from
// inverting equations 6 to 22. The informative text of 2.1 says what a decompressor needs (the
// last reconstructed vector, a synchronized mask and the unpredictable bits) and that the mask can
// be synchronized after the loss of up to V_t output vectors. The derivation, the proof of the
// conditions and the choices are in the comments of this header.
//
// In short. The decoder keeps a mask and a reconstructed vector, each with its age: the number of
// output vectors, lost or not usable for it, since the one it belongs to. A decoder that has never
// had one has an age that no V_t reaches. For an output vector o_t:
//   the mask M_t is known when it is sent (f_t = 1); when the age of the kept mask is at most V_t:
//     outside <X_t> it is the kept mask; inside, k_t and e_t give it, or, with V_t = 0, it is the
//     kept mask inverted; or when V_t > 0 and <X_t> holds every position, so that k_t and e_t
//     give the whole mask;
//   the vector I_t is known when it is sent (r_t = 1), or when M_t is known and the age of the
//     kept vector is at most V_t: the bits that u_t holds replace those of the kept vector.
// Otherwise the decoder cannot decode that output vector, which is not an error. It never guesses.
//
// These are the cases of full and partial resynchronization of the informative report (draft), sections
// 3.3.4.1 to 3.3.4.3, with the two ages as its two counts.
//
// The decoder also counts the output vectors of the stream before the next one, as far as the
// loss counts tell, to refuse output vectors that no compressor writes at that time (Green Book
// draft, section 3.3.6). The count only matters while it is small, so it stops at 16.
//
// The decoder is one template with two instances, which differ only in what they refuse (the
// lists are in doc/architecture.md, section 9):
//
//   - Decoder, the forward decompressor, refuses every output vector that it can tell no compliant
//     compressor wrote there (N-1 to N-21): from the output vector itself, from the time index and
//     from what the output vectors before it said (core/stream_history.hpp). What a lost output
//     vector would have said is unknown, and nothing is held against it. After an output vector
//     that was changed on the way and accepted, good ones can be refused until what it said is
//     more than 15 output vectors old.
//   - PlainDecoder refuses N-1 to N-10 only. RecoveringDecoder is built on it: there nothing that
//     an earlier output vector said may stop a later one that would resynchronize the decoder.
//     It keeps no history, and needs no memory and no time for one.
//
// The caller owns the whole state (DecoderMemory and the Decoder object), which can be saved and
// restored.

#include <ccsds124x0b1/core/bit_extract.hpp>
#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/counter_code.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/mask_transform.hpp>
#include <ccsds124x0b1/core/packet_parser.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/core/stream_history.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace ccsds124 {

/// The memory of a PlainDecoder: committed state and work space, one vector each. The contents
/// need no initialization. The views must not overlap.
struct PlainDecoderMemory {
    VectorView mask;        ///< the committed mask
    VectorView vector;      ///< the last reconstructed input vector
    VectorView changes;     ///< work space: <X_t>, then the mask of u_t
    VectorView values;      ///< work space: the bits of k_t at their positions
    VectorView next_mask;   ///< work space: the mask until the output vector is accepted
    VectorView next_vector; ///< work space: the vector until the output vector is accepted
};

/// The memory of a Decoder: that of a PlainDecoder, and what the history needs. As there, the
/// contents need no initialization and the views must not overlap.
struct DecoderMemory : PlainDecoderMemory {
    VectorView select;       ///< work space: the mask of u_t, then D_t
    VectorView change_ring;  ///< of the history: kHistoryRingSlots times as many words
    VectorView input_lags;   ///< of the history: kHistoryLagPlanes times as many words
    VectorView last_changes; ///< of the history: <X_u> of the last output vector
    VectorView last_values;  ///< of the history: y_u of the last output vector
    VectorView build;        ///< of the history: a bound on B_(t-1)
};

namespace internal {
/// Vectors of a PlainDecoderMemory.
inline constexpr std::uint32_t kPlainDecoderVectors = 6U;
/// Vectors of a DecoderMemory, the ring and the lags counted as the vectors that they hold.
inline constexpr std::uint32_t kDecoderVectors =
    kPlainDecoderVectors + kHistoryRingSlots + kHistoryLagPlanes + 4U;
/// An age that no V_t reaches: the mask or the vector is too old to be used, or there is none.
/// Also a time index that no V_t exceeds: large or unknown.
inline constexpr std::uint32_t kStateTooOld = kMaxEffectiveRobustness + 1U;
/// A delimited unit goes on for fewer bits than this after its output vector.
inline constexpr std::uint64_t kUnitFillLimit = 8U;

/// Asserts that a decoder can be told F. Internal, a contract check like those of contracts.hpp.
///
/// @param[in] length F; must be 1 to `capacity`.
/// @param[in] known the F that the decoder knows, 0 or `length`.
/// @param[in] capacity the capacity of the decoder.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): used in one place, in this order
inline void assert_learnable_length([[maybe_unused]] std::uint32_t length,
                                    [[maybe_unused]] std::uint32_t known,
                                    [[maybe_unused]] std::uint32_t capacity) noexcept {
    assert((known == 0U || known == length) && length >= 1U && length <= capacity);
}

/// What a Decoder keeps beside the committed state, to hold output vectors against earlier ones.
struct HistoryState {
    StreamHistory stream; ///< what the accepted output vectors have established
    /// Output vectors that certainly came before the next one, up to kStateTooOld: as the count
    /// of the decoder, but not lost with an unknown loss count.
    std::uint32_t at_least = 0U;
};

/// What a PlainDecoder keeps for that: nothing.
struct NoHistoryState {};
} // namespace internal

/// @param[in] length the largest F to be decoded, 1 to kMaxVectorLength.
/// @return the words of all the vectors of a PlainDecoderMemory.
[[nodiscard]] constexpr std::size_t plain_decoder_memory_words(std::uint32_t length) noexcept {
    return std::size_t{internal::kPlainDecoderVectors} * word_count(length);
}

/// @param[in] length the largest F to be decoded, 1 to kMaxVectorLength.
/// @return the words of all the vectors of a DecoderMemory.
[[nodiscard]] constexpr std::size_t decoder_memory_words(std::uint32_t length) noexcept {
    return std::size_t{internal::kDecoderVectors} * word_count(length);
}

/// Cuts one block of memory into the vectors of a PlainDecoder.
///
/// @param[in] block at least plain_decoder_memory_words(length) words.
/// @param[in] length the largest F to be decoded, 1 to kMaxVectorLength.
/// @return the views.
[[nodiscard]] inline PlainDecoderMemory make_plain_decoder_memory(VectorView block,
                                                                  std::uint32_t length) noexcept {
    const std::size_t words = word_count(length);
    PlainDecoderMemory memory;
    memory.mask = subview(block, 0U, words);
    memory.vector = subview(block, words, words);
    memory.changes = subview(block, 2U * words, words);
    memory.values = subview(block, 3U * words, words);
    memory.next_mask = subview(block, 4U * words, words);
    memory.next_vector = subview(block, 5U * words, words);
    return memory;
}

/// Cuts one block of memory into the vectors of a Decoder.
///
/// @param[in] block at least decoder_memory_words(length) words.
/// @param[in] length the largest F to be decoded, 1 to kMaxVectorLength.
/// @return the views.
[[nodiscard]] inline DecoderMemory make_decoder_memory(VectorView block,
                                                       std::uint32_t length) noexcept {
    const std::size_t words = word_count(length);
    // The vectors of the history follow those that both decoders have.
    const std::size_t first = std::size_t{internal::kPlainDecoderVectors} * words;
    DecoderMemory memory;
    static_cast<PlainDecoderMemory &>(memory) = make_plain_decoder_memory(block, length);
    memory.select = subview(block, first, words);
    memory.last_changes = subview(block, first + words, words);
    memory.last_values = subview(block, first + 2U * words, words);
    memory.build = subview(block, first + 3U * words, words);
    memory.change_ring = subview(block, first + 4U * words, std::size_t{kHistoryRingSlots} * words);
    memory.input_lags = subview(block, first + (4U + kHistoryRingSlots) * words,
                                std::size_t{kHistoryLagPlanes} * words);
    return memory;
}

/// How many output vectors were lost just before this one. The stream does not say it (2.2). It
/// counts only the output vectors that were not given to Decoder::decode: the decoder itself
/// counts those that it was given and could not use or refused. A count that is too low can make
/// the decoder deliver wrong data without noticing.
///
/// For the first output vector that a decoder is given, the count is the number of output vectors
/// of the stream before it, that is, its time index t. A decoder that starts in the middle of a
/// stream and does not know t says so with `known = false`; a count of 0 there says that this is
/// o_0, and output vectors that cannot be o_0 are then refused.
struct LossCount {
    bool known = false;      ///< false: any number may have been lost
    std::uint32_t lost = 0U; ///< the number, when known
};

/// What decoding one output vector gave. The whole of o_t was read exactly when the mask or the
/// vector was obtained.
struct DecodeResult {
    std::uint8_t effective_robustness = 0U; ///< V_t
    bool vector_delivered = false;          ///< the input vector I_t was reconstructed
    bool mask_synchronized = false;         ///< the decoder holds the mask M_t
    std::uint64_t bits_consumed = 0U;       ///< bits of o_t that were read
};

class RecoveringDecoder;

/// Decompressor of one stream. Use it as Decoder or PlainDecoder.
///
/// @tparam kChecksHistory whether output vectors are also held against what the accepted ones
///         before them said (N-11 to N-21).
template <bool kChecksHistory> class BasicDecoder {
  public:
    /// The memory that init() takes.
    using Memory = std::conditional_t<kChecksHistory, DecoderMemory, PlainDecoderMemory>;

    /// @req 3.2 Starts a stream, with no mask and no vector.
    ///
    /// @param[in] vector_length F, or 0 to learn it from the first output vector that carries it
    ///            and is accepted (one with r_t = 1).
    /// @param[in] memory the memory of the decoder; it must outlive the decoder. With F given,
    ///            each view needs word_count(F) words; change_ring of a Decoder needs
    ///            kHistoryRingSlots times and input_lags kHistoryLagPlanes times as many. With F
    ///            unknown, the smallest view bounds the accepted vector lengths: 32 per word, at
    ///            most kMaxVectorLength; those two count as a seventh and a quarter of their size.
    /// @return Status::Ok; Status::InvalidParameter for a length above 2^16 - 1; or
    ///         Status::InsufficientMemory. With a refusal the decoder is as before the call.
    [[nodiscard]] Status init(std::uint32_t vector_length, const Memory &memory) noexcept {
        if (vector_length > kMaxVectorLength) {
            return Status::InvalidParameter;
        }
        const std::size_t words = smallest_view(memory);
        const std::uint32_t needed = vector_length != 0U ? word_count(vector_length) : 1U;
        if (words < needed) {
            return Status::InsufficientMemory;
        }
        memory_ = memory;
        length_ = vector_length;
        capacity_ = vector_length != 0U ? vector_length : length_held(words);
        mask_age_ = internal::kStateTooOld;
        vector_age_ = internal::kStateTooOld;
        before_ = 0U;
        if constexpr (kChecksHistory) {
            history_.at_least = 0U;
            HistoryMemory history;
            history.change_ring = memory.change_ring;
            history.input_lags = memory.input_lags;
            history.changes = memory.last_changes;
            history.values = memory.last_values;
            history.build = memory.build;
            history_.stream.init(history, word_count(capacity_));
        }
        return Status::Ok;
    }

    /// @req 5.3.1 Decodes one output vector. DERIVED (see the top of this file).
    ///
    /// @param[in,out] source the stream, at the first bit of o_t (core/stream_interface.hpp).
    ///                When o_t was read whole (see DecodeResult), it is left just after it. Bits
    ///                after o_t are never used. Where o_t ends is only known to a decoder that
    ///                has its mask, or when the vector is sent (2.2 leaves delimiting to others).
    /// @param[in] loss the output vectors lost just before this one.
    /// @param[out] result what was obtained. With a refusal only bits_consumed is meaningful and
    ///             the rest is zero.
    /// @return Status::Ok, also when this output vector cannot be decoded;
    ///         Status::InvalidCodedData for bits that no compressor writes, at all or after what
    ///         was decoded before (N-1 to N-21; a PlainDecoder: N-1 to N-10);
    ///         Status::TruncatedData when the stream ends before the part of o_t that is read; or
    ///         Status::InsufficientMemory when F, learned from o_t, is above capacity(). With
    ///         these refusals F, the mask and the vector stay as they were, and o_t counts as one
    ///         more output vector since they were current: the caller must not need to add it to
    ///         a later loss count. While F is unknown, capacity() also bounds the positions of
    ///         h_t and q_t, which come before COUNT(F): a position of capacity() or above gives
    ///         Status::InvalidCodedData, also in a valid o_t of a stream with F above
    ///         capacity().
    template <typename Source>
    [[nodiscard]] Status decode(Source &source, const LossCount &loss,
                                DecodeResult &result) noexcept {
        return step(source, Unit{}, loss, ConstVectorView{}, result);
    }

    /// @req 5.3.1 As decode(), for a transport that delimits output vectors (2.2): what it gives
    /// is one unit, which holds o_t and after it fewer than 8 bits, all '0' (so both a unit of
    /// exactly o_t and one filled with zeros to whole octets). the informative report (draft), section 3.3.6,
    /// items a to c.
    ///
    /// @param[in,out] source the unit, at the first bit of o_t; it holds at least unit_bits bits,
    ///                or ends before them.
    /// @param[in] unit_bits the length of the unit in bits.
    /// @param[in] loss as in decode(); a unit is one output vector.
    /// @param[out] result as in decode().
    /// @return as decode(); also Status::TruncatedData when o_t is longer than the unit, and
    ///         Status::InvalidCodedData when the unit goes on for 8 bits or more after o_t, or
    ///         with a bit at '1'. Where the end of o_t is not read (see DecodeResult), only what
    ///         is read can be held against the length.
    template <typename Source>
    [[nodiscard]] Status decode_unit(Source &source, std::uint64_t unit_bits, const LossCount &loss,
                                     DecodeResult &result) noexcept {
        return step(source, delimited(unit_bits), loss, ConstVectorView{}, result);
    }

    /// @return F, or 0 while it is unknown.
    [[nodiscard]] std::uint32_t vector_length() const noexcept { return length_; }

    /// @return the largest vector length that this decoder accepts.
    [[nodiscard]] std::uint32_t capacity() const noexcept { return capacity_; }

    /// @return the kept mask, word_count(F) words, or an empty view while F is unknown. It is M_t
    ///         after a result with mask_synchronized, until the next call of decode(); otherwise
    ///         it is the mask of an earlier output vector, or has no meaning.
    [[nodiscard]] ConstVectorView mask() const noexcept { return committed(memory_.mask); }

    /// @return the kept vector, word_count(F) words, or an empty view while F is unknown. It is
    ///         I_t after a result with vector_delivered, until the next call of decode();
    ///         otherwise it is the vector of an earlier output vector, or has no meaning.
    [[nodiscard]] ConstVectorView vector() const noexcept { return committed(memory_.vector); }

  private:
    // The recovering decoder runs decoders again over output vectors that it has kept.
    friend class RecoveringDecoder;

    /// What the transport says about the length of what holds an output vector.
    struct Unit {
        bool delimited = false;  ///< false: nothing is said
        std::uint64_t bits = 0U; ///< the length of the unit
    };

    /// @param[in] bits the length of a unit.
    /// @return a unit of that length.
    [[nodiscard]] static Unit delimited(std::uint64_t bits) noexcept {
        Unit unit;
        unit.delimited = true;
        unit.bits = bits;
        return unit;
    }

    /// What an output vector is decoded against.
    struct Reference {
        ConstVectorView mask;        ///< a mask, as many words as the capacity or as F
        std::uint32_t mask_age = 0U; ///< how many output vectors lie between its time and t
        std::uint32_t index = 0U;    ///< t, or kStateTooOld when it is large or unknown
    };

    /// What one output vector gave, before it is committed.
    struct Obtained {
        std::uint32_t length = 0U;  ///< F, as used for this output vector
        bool mask = false;          ///< next_mask holds M_t
        bool vector = false;        ///< next_vector holds I_t
        bool read = false;          ///< the output vector is accepted
        bool previous_mask = false; ///< the kept mask is M_(t-1)
        NewMaskFlags flags;         ///< what is known of p, of all lags
    };

    /// decode(), decode_unit() and a decode against a mask that is given.
    ///
    /// @param[in,out] source the stream, at the first bit of o_t.
    /// @param[in] unit what the transport says about its length.
    /// @param[in] loss the output vectors lost just before.
    /// @param[in] given empty, or the mask of the output vector just before this one, or this
    ///            one's own when V_t > 0. It replaces the kept mask before o_t is read. Only a
    ///            PlainDecoder is given one, by the backward decoder.
    /// @param[out] result as in decode().
    /// @return as decode_unit().
    template <typename Source>
    [[nodiscard]] Status step(Source &source, const Unit &unit, const LossCount &loss,
                              ConstVectorView given, DecodeResult &result) noexcept {
        static_assert(is_bit_source<Source>::value, "Decoder needs a bit source");
        internal::assert_precondition(capacity_ != 0U); // init() succeeded
        const std::uint32_t lost = loss.known ? loss.lost : internal::kStateTooOld;
        mask_age_ = older(mask_age_, lost);
        vector_age_ = older(vector_age_, lost);
        before_ = older(before_, lost);
        if constexpr (kChecksHistory) {
            if (loss.known) {
                history_.at_least = older(history_.at_least, lost);
                history_.stream.advance(older(1U, lost));
            } else {
                history_.stream.forget();
                history_.stream.advance(1U);
            }
        } else if (given.size() != 0U) {
            internal::assert_precondition(length_ != 0U);
            copy_vector(given, part(memory_.mask, length_));
            mask_age_ = 0U;
        }

        const std::uint64_t start = source.bit_count();
        PacketPrefix prefix;
        Obtained obtained;
        Reference kept;
        kept.mask = read_only(memory_.mask);
        kept.mask_age = mask_age_;
        kept.index = before_;
        Status status = read_output_vector(source, kept, prefix, obtained);
        const std::uint64_t consumed = source.bit_count() - start;
        if (status == Status::Ok && unit.delimited) {
            status = check_unit(source, unit.bits, consumed, obtained.mask || obtained.vector);
        }
        if constexpr (kChecksHistory) {
            if (status == Status::Ok) {
                obtained.read = true;
                obtained.previous_mask = mask_age_ == 0U;
                status = check_history(prefix, obtained);
            }
        }
        result = DecodeResult{};
        result.bits_consumed = consumed;
        if (status != Status::Ok) {
            obtained = Obtained{};
        } else {
            result.effective_robustness = prefix.effective_robustness;
            result.mask_synchronized = obtained.mask;
            result.vector_delivered = obtained.vector;
        }
        commit(prefix, obtained);
        return status;
    }

    /// The two masks that confirms() takes: word_count(F) words each, apart from the work space.
    struct MaskStep {
        ConstVectorView prior;    ///< the mask to read the output vector with
        ConstVectorView expected; ///< the mask that it is known to have, M_t
    };

    /// Reads o_t as it would be read with `prior` as the mask of the output vector just before it
    /// (or as its own mask, with V_t > 0), and holds the outcome against the mask that o_t is
    /// known to have. It commits nothing: only the work space changes. Needs F to be known.
    ///
    /// @param[in,out] source the unit that holds o_t, at its first bit.
    /// @param[in] unit_bits the length of the unit.
    /// @param[in] masks the mask to read it with and M_t.
    /// @return whether o_t is accepted and its mask is M_t.
    template <typename Source>
    [[nodiscard]] bool confirms(Source &source, std::uint64_t unit_bits,
                                const MaskStep &masks) noexcept {
        internal::assert_precondition(length_ != 0U);
        const std::uint64_t start = source.bit_count();
        PacketPrefix prefix;
        Obtained obtained;
        Reference reference;
        reference.mask = masks.prior;
        reference.mask_age = 0U;
        reference.index = internal::kStateTooOld; // t was checked when o_t arrived
        // The history is not asked: what is read here is not at the place where it stands.
        if (read_output_vector(source, reference, prefix, obtained) != Status::Ok) {
            return false;
        }
        const Status length_status =
            check_unit(source, unit_bits, source.bit_count() - start, obtained.mask);
        // With F and a mask of age 0, an output vector that is accepted gives its mask.
        return length_status == Status::Ok &&
               equal(read_only(part(memory_.next_mask, length_)), masks.expected);
    }

    /// @param[in] prefix the values of h_t; the work space holds <X_t> and y_t.
    /// @param[in] length F, or 0 while it is unknown.
    /// @return what the history needs of h_t.
    [[nodiscard]] StreamHeader header_of(const PacketPrefix &prefix,
                                         std::uint32_t length) noexcept {
        StreamHeader header;
        header.level = prefix.effective_robustness;
        header.values_present = prefix.values_present;
        header.new_mask_twice = prefix.new_mask_twice;
        // While F is unknown, the positions of h_t are bounded by the capacity.
        const std::uint32_t limit = length != 0U ? length : capacity_;
        header.any_change = internal::has_one(read_only(part(memory_.changes, limit)));
        if (length != 0U) {
            header.changes = read_only(part(memory_.changes, length));
            header.values = read_only(part(memory_.values, length));
        }
        return header;
    }

    /// D_t, as far as it is known: from M_t and M_(t-1), or <X_t> when the other D of the window
    /// are zero, as with V_t = 0 (equations 8 and 16).
    ///
    /// @param[in] prefix the values of h_t.
    /// @param[in] obtained what the work space holds.
    /// @return D_t in work space, or an empty view.
    [[nodiscard]] ConstVectorView change_of(const PacketPrefix &prefix,
                                            const Obtained &obtained) noexcept {
        if (obtained.length == 0U) {
            return {};
        }
        if (obtained.mask && obtained.previous_mask) {
            const VectorView change = select_vector(obtained.length);
            for (std::size_t w = 0; w < change.size(); ++w) {
                change[w] = memory_.next_mask[w] ^ memory_.mask[w];
            }
            return read_only(change);
        }
        if (history_.stream.only_change(prefix.effective_robustness, before_)) {
            return read_only(part(memory_.changes, obtained.length));
        }
        return {};
    }

    /// @param[in] obtained what the work space holds, with F.
    /// @return of M_t, M_(t-1), I_(t-1) and I_t what is known.
    [[nodiscard]] MaskUpdateSeen update_seen(const Obtained &obtained) const noexcept {
        if (obtained.length == 0U) {
            return {};
        }
        const std::uint32_t words = word_count(obtained.length);
        MaskUpdateSeen seen;
        if (obtained.mask) {
            seen.mask = ConstVectorView(memory_.next_mask.data(), words);
        }
        if (obtained.previous_mask) {
            seen.previous_mask = ConstVectorView(memory_.mask.data(), words);
        }
        if (obtained.vector && vector_age_ == 0U) {
            seen.previous_vector = ConstVectorView(memory_.vector.data(), words);
            seen.vector = ConstVectorView(memory_.next_vector.data(), words);
        }
        return seen;
    }

    /// @req 5.3.3.3 A kept vector that is recent enough differs from I_t only where u_t holds
    /// bits when it is not sent: at M_t, or <X_t> OR M_t when c_t is '1' (the proof is in
    /// comments above). That holds as well for a vector that is sent.
    ///
    /// @param[in] prefix the values of h_t; the work space holds their vectors.
    /// @param[in] obtained what the work space holds, with a mask and a vector.
    /// @return whether I_t fits the kept vector.
    [[nodiscard]] bool fits_kept_vector(const PacketPrefix &prefix,
                                        const Obtained &obtained) const noexcept {
        if (vector_age_ > prefix.effective_robustness) {
            return true;
        }
        std::uint32_t wrong = 0U;
        for (std::uint32_t w = 0U; w < word_count(obtained.length); ++w) {
            const std::uint32_t changes = prefix.new_mask_twice ? memory_.changes[w] : 0U;
            wrong |=
                (memory_.next_vector[w] ^ memory_.vector[w]) & ~(memory_.next_mask[w] | changes);
        }
        return wrong == 0U;
    }

    /// @req 4.2 5.3.2.2 5.3.3 Holds an output vector that was read against what came before it
    /// (core/stream_history.hpp). It changes nothing of the committed state.
    ///
    /// @param[in] prefix the values of h_t and q_t; the work space holds their vectors.
    /// @param[in,out] obtained what the work space holds; the flags p are filled in.
    /// @return Status::Ok, or Status::InvalidCodedData for what no compressor writes after what
    ///         was decoded before.
    [[nodiscard]] Status check_history(const PacketPrefix &prefix, Obtained &obtained) noexcept {
        const StreamHeader header = header_of(prefix, obtained.length);
        NewMaskFlags flag;
        flag.may_be_set = 1U;
        bool allowed = history_.stream.allows_level(header);
        if (allowed && obtained.length != 0U) {
            const ConstVectorView change = change_of(prefix, obtained);
            const MaskUpdateSeen seen = update_seen(obtained);
            allowed = history_.stream.allows_changes(header, before_) &&
                      history_.stream.allows_window(header, change, seen.mask);
            if (allowed && obtained.mask) {
                allowed = history_.stream.allows_mask(header, seen.mask, change, before_);
                if (allowed && before_ != 0U &&
                    (seen.previous_mask.size() != 0U || seen.previous_vector.size() != 0U ||
                     change.size() != 0U)) {
                    allowed = history_.stream.allows_update(seen, change, before_, flag);
                }
                if (allowed && obtained.vector) {
                    allowed = fits_kept_vector(prefix, obtained);
                }
            }
        }
        allowed = allowed && history_.stream.allows_flags(header, flag, before_, obtained.flags);
        return allowed ? Status::Ok : Status::InvalidCodedData;
    }

    /// the informative report (draft), section 3.3.6, items a to c.
    ///
    /// @param[in,out] source the stream, just after what was read of o_t.
    /// @param[in] unit_bits the length of the unit.
    /// @param[in] consumed the bits of o_t that were read.
    /// @param[in] whole whether that is all of o_t.
    /// @return Status::Ok, Status::TruncatedData or Status::InvalidCodedData.
    template <typename Source>
    [[nodiscard]] static Status check_unit(Source &source, std::uint64_t unit_bits,
                                           std::uint64_t consumed, bool whole) noexcept {
        if (consumed > unit_bits) {
            return Status::TruncatedData;
        }
        if (!whole) {
            return Status::Ok;
        }
        const std::uint64_t rest = unit_bits - consumed;
        if (rest >= internal::kUnitFillLimit) {
            return Status::InvalidCodedData;
        }
        const std::uint32_t fill = source.peek_bits(static_cast<unsigned>(rest));
        return fill == 0U ? Status::Ok : Status::InvalidCodedData;
    }

    /// @param[in] a a vector.
    /// @param[in] b as many words.
    /// @return whether they are equal.
    [[nodiscard]] static bool equal(ConstVectorView a, ConstVectorView b) noexcept {
        std::uint32_t any = 0U;
        for (std::size_t w = 0; w < a.size(); ++w) {
            any |= a[w] ^ b[w];
        }
        return any == 0U;
    }

    /// @param[in] vector a vector of word_count(length) words.
    /// @param[in] length F.
    /// @return whether every one of its F bits is '1'.
    [[nodiscard]] static bool all_positions(ConstVectorView vector, std::uint32_t length) noexcept {
        std::uint32_t missing = 0U;
        for (std::uint32_t w = 0; w < word_count(length); ++w) {
            missing |= word_mask(length, w) & ~vector[w];
        }
        return missing == 0U;
    }

    /// Takes over the committed state of another decoder: F, the mask and the vector with their
    /// ages, and the count of output vectors. The memory and the capacity stay. Only for a
    /// PlainDecoder: the history of a Decoder is not copied.
    ///
    /// @param[in] other a decoder with the same capacity.
    void restore_from(const BasicDecoder &other) noexcept {
        static_assert(!kChecksHistory, "the history is not copied");
        internal::assert_precondition(capacity_ == other.capacity_);
        length_ = other.length_;
        mask_age_ = other.mask_age_;
        vector_age_ = other.vector_age_;
        before_ = other.before_;
        if (length_ != 0U) {
            const std::uint32_t words = word_count(length_);
            copy_vector(ConstVectorView(other.memory_.mask.data(), words),
                        part(memory_.mask, length_));
            copy_vector(ConstVectorView(other.memory_.vector.data(), words),
                        part(memory_.vector, length_));
        }
    }

    /// Tells F to a decoder that does not know it. It has no mask and no vector then.
    ///
    /// @param[in] length F, 1 to the capacity.
    void learn_length(std::uint32_t length) noexcept {
        internal::assert_learnable_length(length, length_, capacity_);
        length_ = length;
    }

    /// @param[in] memory the views.
    /// @return the words of the smallest one.
    [[nodiscard]] static std::size_t smallest_view(const Memory &memory) noexcept {
        const std::size_t committed_words = smaller(memory.mask.size(), memory.vector.size());
        const std::size_t value_words = smaller(memory.changes.size(), memory.values.size());
        const std::size_t next_words = smaller(memory.next_mask.size(), memory.next_vector.size());
        const std::size_t words = smaller(committed_words, smaller(value_words, next_words));
        if constexpr (kChecksHistory) {
            const std::size_t last_words =
                smaller(memory.last_changes.size(), memory.last_values.size());
            const std::size_t history_words =
                smaller(last_words, smaller(memory.build.size(), memory.select.size()));
            const std::size_t ring_words = smaller(memory.change_ring.size() / kHistoryRingSlots,
                                                   memory.input_lags.size() / kHistoryLagPlanes);
            return smaller(words, smaller(history_words, ring_words));
        } else {
            return words;
        }
    }

    /// @param[in] length F.
    /// @return the work space of the mask of u_t, and of D_t: a PlainDecoder, which needs
    ///         <X_t> no more by then, uses the vector `changes` for it.
    [[nodiscard]] VectorView select_vector(std::uint32_t length) noexcept {
        if constexpr (kChecksHistory) {
            return part(memory_.select, length);
        } else {
            return part(memory_.changes, length);
        }
    }

    /// @param[in] a a number of words.
    /// @param[in] b another one.
    /// @return the smaller one.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): either order gives the same
    [[nodiscard]] static std::size_t smaller(std::size_t a, std::size_t b) noexcept {
        return a < b ? a : b;
    }

    /// @param[in] words the words of a vector, at least 1.
    /// @return the largest vector length that they hold, at most kMaxVectorLength.
    [[nodiscard]] static std::uint32_t length_held(std::size_t words) noexcept {
        if (words >= word_count(kMaxVectorLength)) {
            return kMaxVectorLength;
        }
        return static_cast<std::uint32_t>(words) * kVectorWordBits;
    }

    /// @param[in] age an age, at most kStateTooOld.
    /// @param[in] more output vectors that went by.
    /// @return the new age, at most kStateTooOld.
    [[nodiscard]] static std::uint32_t older(std::uint32_t age, std::uint32_t more) noexcept {
        return more >= internal::kStateTooOld - age ? internal::kStateTooOld : age + more;
    }

    /// @param[in] view a committed view.
    /// @return its first word_count(F) words, or an empty view while F is unknown.
    [[nodiscard]] ConstVectorView committed(VectorView view) const noexcept {
        if (length_ == 0U) {
            return {};
        }
        return {view.data(), word_count(length_)};
    }

    /// @param[in] view a view of the memory.
    /// @param[in] length F, 1 to the capacity.
    /// @return its first word_count(length) words.
    [[nodiscard]] static VectorView part(VectorView view, std::uint32_t length) noexcept {
        return subview(view, 0U, word_count(length));
    }

    /// Reads o_t and builds M_t and I_t in the work space, as far as they can be known. It
    /// changes nothing of the committed state.
    ///
    /// @param[in,out] source the stream, at the first bit of o_t.
    /// @param[in] reference the mask, its age and t.
    /// @param[out] prefix the single values of h_t and q_t.
    /// @param[out] obtained what the work space holds; meaningful only with Status::Ok.
    /// @return the status of decode().
    template <typename Source>
    [[nodiscard]] Status read_output_vector(Source &source, const Reference &reference,
                                            PacketPrefix &prefix, Obtained &obtained) noexcept {
        const std::uint32_t limit = length_ != 0U ? length_ : capacity_;
        PrefixVectors vectors;
        vectors.changes = part(memory_.changes, limit);
        vectors.values = part(memory_.values, limit);
        vectors.transform = part(memory_.next_mask, limit); // the mask is built where it arrives
        const Status prefix_status = parse_prefix(source, limit, vectors, prefix);
        if (prefix_status != Status::Ok) {
            return prefix_status;
        }
        bool uncompressed = false;
        const Status flag_status = read_uncompressed_flag(source, prefix, uncompressed);
        if (flag_status != Status::Ok) {
            return flag_status;
        }
        const Status time_status =
            check_time(prefix, read_only(vectors.changes), uncompressed, reference.index);
        if (time_status != Status::Ok) {
            return time_status;
        }
        obtained.length = length_;
        if (uncompressed) {
            const Status length_status = read_vector_length(source, vectors, obtained.length);
            if (length_status != Status::Ok) {
                return length_status;
            }
        }
        if (obtained.length == 0U) {
            return Status::Ok; // without F, nothing after h_t and q_t can be used
        }
        const Status mask_status = build_mask(prefix, reference, obtained.length, obtained.mask);
        if (mask_status != Status::Ok) {
            return mask_status;
        }
        if (uncompressed) {
            obtained.vector = true;
            return read_raw_vector(source, obtained.length);
        }
        if (!obtained.mask) {
            return Status::Ok; // without M_t the length of u_t is not known
        }
        return read_unpredictable_bits(source, prefix, obtained.length, obtained.vector);
    }

    /// @req 3.3.2 5.3.2.2 5.3.3.1 Refuses what no compressor writes at time t (N-8 and N-9, and
    /// in a Decoder N-11 and N-12; such checks are the subject of the informative report (draft), section 3.3.6).
    ///
    /// Equation 14 gives V_t = R_t <= 7 while t <= R_t, and V_t <= min(t, 15) after that, so
    /// V_t is never above both t and 7. At t = 0, f_0 = r_0 = 1 (3.3.2) and X_0 = 0
    /// (equation 16: D_0 = 0, and the OR of no vector is taken as zero), so e_0, k_0 and c_0 are
    /// empty.
    ///
    /// @param[in] prefix the values of h_t and q_t.
    /// @param[in] changes <X_t>.
    /// @param[in] uncompressed r_t.
    /// @param[in] index t, or kStateTooOld when it is large or unknown.
    /// @return Status::Ok or Status::InvalidCodedData.
    [[nodiscard]] static Status check_time(const PacketPrefix &prefix, ConstVectorView changes,
                                           bool uncompressed, std::uint32_t index) noexcept {
        const std::uint32_t level = prefix.effective_robustness;
        if (level > index && level > kMaxRobustness) {
            return Status::InvalidCodedData; // N-8
        }
        const bool whole = prefix.mask_sent && uncompressed;
        if (index == 0U && (!whole || internal::has_one(changes))) {
            return Status::InvalidCodedData; // N-9
        }
        if constexpr (kChecksHistory) {
            if (index < internal::kStateTooOld) {
                // V_t > t only while t <= R_t, and then f_t = r_t = 1 (3.3.2 c and d).
                if (level > index && !whole) {
                    return Status::InvalidCodedData; // N-11
                }
                // V_t = t - 1 is never the largest: D_0 is zero too (equations 8 and 14). Only 15
                // could be, and t is below 16 here, so V_t = t - 1 is below 15.
                static_assert(internal::kStateTooOld == kMaxEffectiveRobustness + 1U);
                if (level + 1U == index) {
                    return Status::InvalidCodedData; // N-12
                }
            }
        }
        return Status::Ok;
    }

    /// @req 5.3.3.3 Reads the bit r_t at the start of u_t, which is there when d_t = 0.
    ///
    /// @param[in,out] source the stream, at the first bit of u_t.
    /// @param[in] prefix the values of h_t and q_t.
    /// @param[out] uncompressed r_t.
    /// @return Status::Ok; Status::TruncatedData; or Status::InvalidCodedData when d_t = 0 says
    ///         that f_t and r_t are not both 0, but q_t and u_t say that they are (equation 13,
    ///         N-5).
    template <typename Source>
    [[nodiscard]] static Status read_uncompressed_flag(Source &source, const PacketPrefix &prefix,
                                                       bool &uncompressed) noexcept {
        uncompressed = false;
        if (prefix.no_flags) {
            return Status::Ok; // equation 13: r_t = 0
        }
        uncompressed = internal::read_flag(source);
        if (source.overrun()) {
            return Status::TruncatedData;
        }
        const bool some_flag = prefix.mask_sent || uncompressed;
        return some_flag ? Status::Ok : Status::InvalidCodedData;
    }

    /// @param[in] vector a vector of at least word_count(length) words.
    /// @param[in] length a vector length, at least 1.
    /// @return whether it has a '1' at a position of `length` or above.
    [[nodiscard]] static bool has_position_from(ConstVectorView vector,
                                                std::uint32_t length) noexcept {
        const std::uint32_t top = word_count(length) - 1U;
        std::uint32_t any = vector[top] & ~word_mask(length, top);
        for (std::size_t w = std::size_t{top} + 1U; w < vector.size(); ++w) {
            any |= vector[w];
        }
        return any != 0U;
    }

    /// @req 3.2 5.3.3.3 Reads COUNT(F) of an uncompressed u_t and holds it against what is known.
    ///
    /// @param[in,out] source the stream, just after the bit r_t.
    /// @param[in] vectors the vectors of the prefix, which were read with the capacity as limit
    ///            while F was unknown.
    /// @param[in,out] length the known F, or 0; with Status::Ok the F of this output vector.
    /// @return Status::Ok; Status::TruncatedData; Status::InvalidCodedData for bits that are no
    ///         code of COUNT (N-1), an F other than the known one (N-3), or, while F was unknown,
    ///         a position of F or above in h_t or q_t (N-2); or Status::InsufficientMemory for an
    ///         F above the capacity.
    template <typename Source>
    [[nodiscard]] Status read_vector_length(Source &source, const PrefixVectors &vectors,
                                            std::uint32_t &length) const noexcept {
        std::uint32_t sent = 0U;
        const Status status = read_count(source, sent);
        if (status != Status::Ok) {
            return status;
        }
        if (sent == kRunTerminator) {
            return Status::InvalidCodedData; // '10' is no code of COUNT
        }
        if (length != 0U) {
            // 3.2: F is one value. With F given at init, it is also the capacity.
            return sent == length ? Status::Ok : Status::InvalidCodedData;
        }
        if (sent > capacity_) {
            return Status::InsufficientMemory;
        }
        const bool changes_outside = has_position_from(read_only(vectors.changes), sent);
        const bool mask_outside = has_position_from(read_only(vectors.transform), sent);
        length = sent;
        return changes_outside || mask_outside ? Status::InvalidCodedData : Status::Ok;
    }

    /// @req 5.3.3.1 5.3.3.2 Builds M_t in next_mask: from q_t when it was sent, else from h_t
    /// and, where h_t does not say, from the mask of the reference.
    ///
    /// With a reference whose age is at most V_t, every position where M_t differs from it is in
    /// <X_t> (equations 8, 14 and 16). With V_t > 0, k_t = y_t gives the inverse of M_t at the
    /// positions of <X_t>, and without k_t every one of them has M_t = 1 (equations 17 to 19),
    /// whatever the reference is; so when <X_t> holds every position, none is needed. With
    /// V_t = 0 no value is sent: then R_t = 0, <X_t> = D_t, the age is 0, and
    /// M_t = M_(t-1) XOR D_t (equation 8).
    ///
    /// A sent mask is held against everything else that gives M_t: against y_t at the positions
    /// of <X_t> (N-7), and, with a reference that is recent enough, against all of the mask that
    /// h_t gives from it (N-10; the informative report (draft), section 3.3.6, item i).
    ///
    /// @param[in] prefix the values of h_t and q_t; the work space holds their vectors.
    /// @param[in] reference the mask and its age.
    /// @param[in] length F.
    /// @param[out] known whether next_mask holds M_t.
    /// @return Status::Ok, or Status::InvalidCodedData for a sent mask that h_t contradicts.
    [[nodiscard]] Status build_mask(const PacketPrefix &prefix, const Reference &reference,
                                    std::uint32_t length, bool &known) noexcept {
        const VectorView next = part(memory_.next_mask, length);
        const bool recent = reference.mask_age <= prefix.effective_robustness;
        if (prefix.mask_sent) {
            invert_mask_transform(next, length);
            std::uint32_t wrong = 0U;
            if (prefix.values_flag_present) {
                for (std::size_t w = 0; w < next.size(); ++w) {
                    // y_t is the inverse of M_t at the positions of <X_t>.
                    wrong |= (next[w] ^ ~memory_.values[w]) & memory_.changes[w];
                }
            }
            if (recent) {
                for (std::size_t w = 0; w < next.size(); ++w) {
                    wrong |= next[w] ^ updated_mask_word(prefix, reference.mask[w], w);
                }
            }
            known = wrong == 0U;
            return known ? Status::Ok : Status::InvalidCodedData;
        }
        if (recent) {
            for (std::size_t w = 0; w < next.size(); ++w) {
                next[w] = updated_mask_word(prefix, reference.mask[w], w);
            }
            known = true;
            return Status::Ok;
        }
        known = prefix.effective_robustness > 0U &&
                all_positions(read_only(part(memory_.changes, length)), length);
        if (known) {
            // Every position is in <X_t>: M_t is the inverse of y_t, with no reference.
            for (std::size_t w = 0; w < next.size(); ++w) {
                next[w] = memory_.changes[w] & ~memory_.values[w];
            }
        }
        return Status::Ok;
    }

    /// @param[in] prefix the values of h_t; the work space holds <X_t> and y_t.
    /// @param[in] kept a word of a mask whose age is at most V_t.
    /// @param[in] w the number of the word.
    /// @return that word of M_t.
    [[nodiscard]] std::uint32_t updated_mask_word(const PacketPrefix &prefix, std::uint32_t kept,
                                                  std::size_t w) const noexcept {
        const std::uint32_t changes = memory_.changes[w];
        if (prefix.effective_robustness > 0U) {
            return (kept & ~changes) | (changes & ~memory_.values[w]);
        }
        return kept ^ changes;
    }

    /// @req 1.6.1 5.3.3.3 Reads I_t as it was sent, bit F-1 first, into next_vector. The last
    /// word is read with its own number of bits, so nothing is set above bit F-1.
    ///
    /// @param[in,out] source the stream, just after COUNT(F).
    /// @param[in] length F.
    /// @return Status::Ok, or Status::TruncatedData.
    template <typename Source>
    [[nodiscard]] Status read_raw_vector(Source &source, std::uint32_t length) noexcept {
        const VectorView next = part(memory_.next_vector, length);
        std::size_t w = next.size() - 1U;
        next[w] = source.peek_bits(top_word_bits(length));
        source.skip_bits(top_word_bits(length));
        while (w != 0U) {
            --w;
            next[w] = source.peek_bits(kVectorWordBits);
            source.skip_bits(kVectorWordBits);
        }
        return source.overrun() ? Status::TruncatedData : Status::Ok;
    }

    /// @req 5.3.3.3 Reads a u_t that holds the bits of I_t at the positions of M_t, or of <X_t>
    /// OR M_t when c_t is '1' (equation 22), and builds I_t in next_vector.
    ///
    /// With an age of the kept vector of at most V_t, every position that u_t does not hold has
    /// had the same value since the kept vector (it needs
    /// what c_t says). With an older one, u_t is read all the same, to reach the end of o_t, and
    /// I_t stays unknown.
    ///
    /// @param[in,out] source the stream, at the first bit of BE(I_t, ...).
    /// @param[in] prefix the values of h_t; next_mask holds M_t. The vector select_vector() of the
    ///            work space is overwritten.
    /// @param[in] length F.
    /// @param[out] known whether next_vector holds I_t.
    /// @return Status::Ok, or Status::TruncatedData.
    template <typename Source>
    [[nodiscard]] Status read_unpredictable_bits(Source &source, const PacketPrefix &prefix,
                                                 std::uint32_t length, bool &known) noexcept {
        const VectorView select = select_vector(length);
        const VectorView next = part(memory_.next_vector, length);
        known = vector_age_ <= prefix.effective_robustness;
        for (std::size_t w = 0; w < select.size(); ++w) {
            const std::uint32_t changes = prefix.new_mask_twice ? memory_.changes[w] : 0U;
            select[w] = changes | memory_.next_mask[w];
            next[w] = known ? memory_.vector[w] : 0U; // a vector that may not exist is not read
        }
        read_bit_deposit(source, read_only(select), next);
        return source.overrun() ? Status::TruncatedData : Status::Ok;
    }

    /// Takes over what an output vector gave, and counts it for what it did not give.
    ///
    /// @param[in] prefix the values of h_t and q_t, when the output vector is accepted.
    /// @param[in] obtained what the work space holds; nothing after a refusal.
    void commit(const PacketPrefix &prefix, const Obtained &obtained) noexcept {
        if constexpr (kChecksHistory) {
            if (obtained.read) {
                record(prefix, obtained);
            } else {
                history_.stream.pass();
            }
        }
        if (obtained.mask) {
            copy_vector(read_only(part(memory_.next_mask, obtained.length)),
                        part(memory_.mask, obtained.length));
        }
        if (obtained.vector) {
            copy_vector(read_only(part(memory_.next_vector, obtained.length)),
                        part(memory_.vector, obtained.length));
            length_ = obtained.length; // F is learned from a vector that is sent
        }
        mask_age_ = obtained.mask ? 0U : older(mask_age_, 1U);
        vector_age_ = obtained.vector ? 0U : older(vector_age_, 1U);
        before_ = older(before_, 1U);
        if constexpr (kChecksHistory) {
            history_.at_least = older(history_.at_least, 1U);
        }
    }

    /// Puts an accepted output vector into the history, before the mask and the vector are
    /// replaced.
    ///
    /// @param[in] prefix the values of h_t and q_t; the work space holds their vectors.
    /// @param[in] obtained what the work space holds.
    void record(const PacketPrefix &prefix, const Obtained &obtained) noexcept {
        history_.stream.record(header_of(prefix, obtained.length), change_of(prefix, obtained),
                               update_seen(obtained), obtained.flags, before_, history_.at_least);
    }

    Memory memory_;
    std::uint32_t length_ = 0U;                         ///< F; 0 while unknown
    std::uint32_t capacity_ = 0U;                       ///< 0 before a successful init
    std::uint32_t mask_age_ = internal::kStateTooOld;   ///< see the top of this file
    std::uint32_t vector_age_ = internal::kStateTooOld; ///< see the top of this file
    std::uint32_t before_ = 0U; ///< output vectors before the next one, up to kStateTooOld
    std::conditional_t<kChecksHistory, internal::HistoryState, internal::NoHistoryState> history_;
};

/// The forward decompressor: refuses all that it can tell no compliant compressor wrote.
using Decoder = BasicDecoder<true>;
/// The decoder without the history, what RecoveringDecoder is built on.
using PlainDecoder = BasicDecoder<false>;

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_DECODER_HPP
