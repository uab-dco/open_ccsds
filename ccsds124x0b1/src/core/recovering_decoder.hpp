// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS124X0B1_CORE_RECOVERING_DECODER_HPP
#define CCSDS124X0B1_CORE_RECOVERING_DECODER_HPP

// Hardware-ready core (C++17). Decompression with recovery after losses: the forward decoder of
// core/decoder.hpp, and backward decoding of the output vectors that could not be decoded when
// they arrived (1.2, 2.1; the informative report (draft), section 3.3.5).
//
// DERIVED, all of it: the standard specifies the compressor, and its informative text describes
// what a decompressor needs without giving a method.
//
// What travels backwards is the mask and F, never an input vector.
//
// Mask. With M_t known, o_t gives M_(t-1) when V_t = 0 or X_t = 0: then every position in which
// the two masks differ is in <X_t> and M_(t-1) = M_t XOR <X_t> (equations 8, 14 and 16; with
// V_t = 0, R_t = 0 and X_t is <D_t>). This is repeated over output vectors that were received one
// after the other; it stops at a lost one, whose V and X are not known.
//
// Input vectors. With the masks known, the output vectors that are kept are decoded forwards
// again: from an r_t = 1 among them, or from the vector that the decoder had before them, the
// forward rules give the ones that follow. So the decoder keeps:
//   - the received output vectors whose mask it does not have, each with the number of output
//     vectors missing before it;
//   - the state of a decoder as it was before the oldest of them.
// To decode them again, it takes that state, puts the mask that was proven into it just before
// the earliest output vector that got one, and runs the forward decoder over all of them. The
// mask that is put in is that of the output vector before it, M_(k-1), when o_k gives it, else
// M_k: with V_k > 0 the forward rules give M_k from M_k as well.
//
// Once an output vector gives its mask, forwards or backwards, nothing that arrives later can add
// anything about the output vectors before it: the same mask would travel back along the same
// path. So the decoder forgets them then.
//
// F travels backwards too. It can only make masks of earlier output vectors known (those with
// f_t = 1): no input vector before the first r_t = 1 can ever be known. While F is unknown the
// decoder therefore keeps what it receives, also across losses, and decodes it again when F
// arrives. With F known, a loss makes what is kept useless, because no mask can pass it.
//
// Memory is the caller's and bounded: the number of kept output vectors is chosen at the start.
// When more would be needed, the oldest one is given up and can no longer be recovered. What is
// delivered stays right, with any number, also none.
//
// Loss counts add up to more than 32 bits. A count that is held in 32 bits stops at 2^32 - 1,
// which then stands for that many or more. How far back an earlier input vector lies is worked
// out in 64 bits, and one that lies more than 2^32 - 1 back is not delivered.
//
// A transport that delimits output vectors is needed: the end of an output vector whose mask is
// unknown cannot be found in the stream (2.2).

#include <ccsds124x0b1/core/bit_vector.hpp>
#include <ccsds124x0b1/core/contracts.hpp>
#include <ccsds124x0b1/core/decoder.hpp>
#include <ccsds124x0b1/core/encoder.hpp>
#include <ccsds124x0b1/core/limits.hpp>
#include <ccsds124x0b1/core/packet_parser.hpp>
#include <ccsds124x0b1/core/status.hpp>
#include <ccsds124x0b1/core/stream_interface.hpp>
#include <ccsds124x0b1/core/word_source.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds124 {

/// The most output vectors that a recovering decoder can keep. Not from the standard.
inline constexpr std::uint32_t kMaxKeptOutputVectors = 65535U;

/// What the recovering decoder remembers of one output vector that it keeps. The caller provides
/// an array of them and does not touch them.
struct KeptOutputVector {
    std::uint32_t unit_bits = 0U; ///< the length of its unit
    /// Output vectors missing before it, after the one before; 2^32 - 1 stands for that many or
    /// more.
    std::uint32_t lost_before = 0U;
    bool delivered = false; ///< its input vector has been delivered
};

/// An input vector that is obtained after later output vectors have arrived.
struct RecoveredVector {
    /// How many output vectors, lost ones counted, lie between its own and the one that is being
    /// decoded, plus 1: the vector of time t - back. It is exact: an input vector for which this
    /// number does not fit in 32 bits is not delivered.
    std::uint32_t back = 0U;
    ConstVectorView vector; ///< I_(t-back), word_count(F) words, valid during the call only
};

/// The memory of a recovering decoder. The contents need no initialization. The views must not
/// overlap.
struct RecoveringMemory {
    PlainDecoderMemory current;          ///< of the decoder of what arrives
    PlainDecoderMemory past;             ///< of the state before the oldest kept output vector
    VectorView mask;                     ///< work space: a mask that travels backwards
    VectorView prior;                    ///< work space: the next one
    VectorView bits;                     ///< the kept output vectors, one equal part each
    ArrayView<KeptOutputVector> records; ///< one for each output vector that can be kept
};

namespace internal {
/// Vectors of a RecoveringMemory beside those of its two decoders.
inline constexpr std::uint32_t kRecoveryVectors = 2U;

/// @param[in] length 1 to kMaxVectorLength.
/// @return the largest vector length that the words of `length` bits hold: what a decoder that
///         has to learn F accepts with such a memory (Decoder::init).
[[nodiscard]] constexpr std::uint32_t held_length(std::uint32_t length) noexcept {
    const std::uint32_t held = word_count(length) * kVectorWordBits;
    return held < kMaxVectorLength ? held : kMaxVectorLength;
}
} // namespace internal

/// @param[in] length the largest F to be decoded, 1 to kMaxVectorLength.
/// @return the words that keep one output vector: max_packet_bits() of core/encoder.hpp and the
///         fill of a unit, for the longest F that the words of `length` bits hold, so that the
///         size also serves a decoder that has to learn F.
[[nodiscard]] constexpr std::size_t kept_vector_words(std::uint32_t length) noexcept {
    return kept_words(std::uint64_t{max_packet_bits(internal::held_length(length))} +
                      internal::kUnitFillLimit - 1U);
}

/// @param[in] length the largest F to be decoded, 1 to kMaxVectorLength.
/// @param[in] records how many output vectors can be kept, at most kMaxKeptOutputVectors.
/// @return the words of all the vectors of a RecoveringMemory.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): length and number are conventional
[[nodiscard]] constexpr std::size_t recovering_memory_words(std::uint32_t length,
                                                            std::size_t records) noexcept {
    return 2U * plain_decoder_memory_words(length) +
           std::size_t{internal::kRecoveryVectors} * word_count(length) +
           records * kept_vector_words(length);
}

/// Cuts one block of memory into the vectors of a recovering decoder.
///
/// @param[in] block at least recovering_memory_words(length, records.size()) words.
/// @param[in] length the largest F to be decoded, 1 to kMaxVectorLength.
/// @param[in] records one for each output vector that can be kept; may be empty.
/// @return the views.
[[nodiscard]] inline RecoveringMemory
make_recovering_memory(VectorView block, std::uint32_t length,
                       ArrayView<KeptOutputVector> records) noexcept {
    const std::size_t decoder = plain_decoder_memory_words(length);
    const std::size_t words = word_count(length);
    RecoveringMemory memory;
    memory.current = make_plain_decoder_memory(subview(block, 0U, decoder), length);
    memory.past = make_plain_decoder_memory(subview(block, decoder, decoder), length);
    memory.mask = subview(block, 2U * decoder, words);
    memory.prior = subview(block, 2U * decoder + words, words);
    memory.bits =
        subview(block, 2U * decoder + 2U * words, records.size() * kept_vector_words(length));
    memory.records = records;
    return memory;
}

/// Decompressor of one stream that also decodes backwards.
///
/// What it delivers is right when: every unit that it is given holds one output vector of one
/// stream, exactly as the compressor wrote it; the units come in the order of the stream, none
/// twice; and every loss count is the true number of output vectors missing, or says that it is
/// unknown. A lost output vector, and one that the transport knows to be damaged and keeps back,
/// is missing. The compressed data holds no check data: a unit that was changed on the way, or a
/// wrong loss count, can make the decoder deliver wrong vectors without noticing.
class RecoveringDecoder {
  public:
    /// @req 3.2 Starts a stream, with no mask, no vector and nothing kept.
    ///
    /// @param[in] vector_length F, or 0 to learn it from the first output vector that carries it
    ///            and is accepted (one with r_t = 1).
    /// @param[in] memory the memory; it must outlive the decoder. memory.current and
    ///            memory.past have the same sizes, see Decoder::init; the two work vectors need
    ///            word_count(C) words and memory.bits needs
    ///            records.size() * kept_vector_words(C), where C is capacity().
    /// @return Status::Ok; Status::InvalidParameter for a length above 2^16 - 1 or more than
    ///         kMaxKeptOutputVectors records; or Status::InsufficientMemory. With a refusal the
    ///         decoder must not be used.
    [[nodiscard]] Status init(std::uint32_t vector_length,
                              const RecoveringMemory &memory) noexcept {
        if (memory.records.size() > kMaxKeptOutputVectors) {
            return Status::InvalidParameter;
        }
        const Status status = current_.init(vector_length, memory.current);
        if (status != Status::Ok) {
            return status;
        }
        const Status past_status = past_.init(vector_length, memory.past);
        if (past_status != Status::Ok) {
            return past_status;
        }
        const std::uint32_t capacity = current_.capacity();
        const std::size_t words = word_count(capacity);
        const bool enough =
            past_.capacity() == capacity && memory.mask.size() >= words &&
            memory.prior.size() >= words &&
            memory.bits.size() / kept_vector_words(capacity) >= memory.records.size();
        if (!enough) {
            return Status::InsufficientMemory;
        }
        memory_ = memory;
        slot_words_ = kept_vector_words(capacity);
        oldest_ = 0U;
        count_ = 0U;
        skipped_ = 0U;
        return Status::Ok;
    }

    /// @req 5.3.1 Decodes the output vector of one unit, and then, backwards, what it makes
    /// possible among the output vectors that are kept. DERIVED (see the top of this file).
    ///
    /// Call only after a successful init() (caller contract, asserted).
    ///
    /// @param[in] unit a bit source at the first bit of the unit, holding unit_bits bits. It is
    ///            copied, more than once, and not moved; a copy must read the same bits.
    /// @param[in] unit_bits the length of the unit, see Decoder::decode_unit.
    /// @param[in] loss the output vectors missing just before this unit (see LossCount).
    /// @param[out] result what was obtained for this output vector, what backward decoding added
    ///             included.
    /// @param[in] earlier called as earlier(const RecoveredVector &) once for every input vector
    ///            of an earlier output vector that this call obtains, oldest first, before the
    ///            call returns. It must not call this decoder, except vector_length(). No input
    ///            vector is delivered twice, and none that lies more than 2^32 - 1 back (see
    ///            RecoveredVector::back).
    /// @return as Decoder::decode_unit. A refused unit counts as a missing output vector for what
    ///         follows; the caller must not add it to a later loss count.
    template <typename Source, typename Sink>
    [[nodiscard]] Status decode(const Source &unit, std::uint32_t unit_bits, const LossCount &loss,
                                DecodeResult &result, Sink &&earlier) noexcept {
        static_assert(is_bit_source<Source>::value, "RecoveringDecoder needs a bit source");
        const bool length_was_known = current_.vector_length() != 0U;
        const std::uint32_t lost = loss.known ? loss.lost : internal::kStateTooOld;
        const std::uint32_t gap = add(skipped_, lost);
        // Nothing can travel back across an unknown number of output vectors. With F known,
        // nothing can travel back across any missing one.
        if (!loss.known || (gap != 0U && length_was_known)) {
            count_ = 0U;
        }
        if (count_ == 0U) {
            past_.restore_from(current_);
        }
        // Missing since the newest kept output vector, or else since the state of `past_`.
        const std::uint32_t missing = count_ == 0U ? lost : gap;

        Source first = unit;
        Status status = current_.decode_unit(first, unit_bits, loss, result);
        if (status != Status::Ok) {
            skipped_ = add(gap, 1U);
            return status;
        }
        if (current_.vector_length() != 0U) {
            // F is one value (3.2): the state of the past may know it too.
            past_.learn_length(current_.vector_length());
            if (!length_was_known && count_ != 0U) {
                // F travels backwards: decode all that is kept again, knowing it.
                status =
                    replay(unit, incoming_unit(unit_bits, missing), kNoRestart, result, earlier);
            }
        }
        if (status == Status::Ok && result.mask_synchronized && count_ != 0U) {
            const std::uint32_t restart = travel_back(unit, missing);
            if (restart != count_) {
                status = replay(unit, incoming_unit(unit_bits, missing), restart, result, earlier);
            }
        }
        skipped_ = 0U;
        if (status != Status::Ok) {
            count_ = 0U; // only data outside what the decoder is made for comes here
            skipped_ = 1U;
        } else if (result.mask_synchronized) {
            count_ = 0U;
        } else {
            keep(unit, incoming_unit(unit_bits, missing), result.vector_delivered);
        }
        return status;
    }

    /// @return F, or 0 while it is unknown.
    [[nodiscard]] std::uint32_t vector_length() const noexcept { return current_.vector_length(); }

    /// @return the largest vector length that this decoder accepts.
    [[nodiscard]] std::uint32_t capacity() const noexcept { return current_.capacity(); }

    /// @return as Decoder::mask, for the last output vector.
    [[nodiscard]] ConstVectorView mask() const noexcept { return current_.mask(); }

    /// @return as Decoder::vector, for the last output vector.
    [[nodiscard]] ConstVectorView vector() const noexcept { return current_.vector(); }

    /// @return how many output vectors are kept for backward decoding.
    [[nodiscard]] std::uint32_t kept() const noexcept { return count_; }

  private:
    /// The largest value of RecoveredVector::back.
    static constexpr std::uint64_t kLargestBack = 0xFFFFFFFFU;

    /// A value of `restart` that names no output vector.
    static constexpr std::uint32_t kNoRestart = 0xFFFFFFFFU;

    /// The unit that is being decoded, beside its bits.
    struct Incoming {
        std::uint32_t unit_bits = 0U; ///< its length
        std::uint32_t missing = 0U;   ///< see KeptOutputVector::lost_before
    };

    /// @param[in] unit_bits the length of the unit that is being decoded.
    /// @param[in] missing what is missing before it.
    /// @return both.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the members
    [[nodiscard]] static Incoming incoming_unit(std::uint32_t unit_bits,
                                                std::uint32_t missing) noexcept {
        Incoming incoming;
        incoming.unit_bits = unit_bits;
        incoming.missing = missing;
        return incoming;
    }

    /// @param[in] lost a number of output vectors.
    /// @return that number as a known loss count.
    [[nodiscard]] static LossCount counted(std::uint32_t lost) noexcept {
        LossCount loss;
        loss.known = true;
        loss.lost = lost;
        return loss;
    }

    /// @param[in] a a number of output vectors.
    /// @param[in] b another one.
    /// @return their sum, or the largest value when it does not fit. A result of the largest
    ///         value stands for that many or more: it is never to be used as an exact number.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): either order gives the same
    [[nodiscard]] static std::uint32_t add(std::uint32_t a, std::uint32_t b) noexcept {
        return b > 0xFFFFFFFFU - a ? 0xFFFFFFFFU : a + b;
    }

    /// @param[in] age a kept output vector, 0 the oldest, below count_.
    /// @return the number of its slot.
    [[nodiscard]] std::size_t slot(std::uint32_t age) const noexcept {
        const std::size_t number = std::size_t{oldest_} + age;
        return number < memory_.records.size() ? number : number - memory_.records.size();
    }

    /// @param[in] number a slot.
    /// @return its words.
    [[nodiscard]] VectorView words_of(std::size_t number) const noexcept {
        return subview(memory_.bits, number * slot_words_, slot_words_);
    }

    /// @param[in] number a slot in use.
    /// @return a source over its unit.
    [[nodiscard]] WordSource source_of(std::size_t number) const noexcept {
        return {read_only(words_of(number)), memory_.records[number].unit_bits};
    }

    /// One step of the mask backwards: reads h_t of an output vector and gives, from M_t, the
    /// mask to decode it with.
    ///
    /// @param[in,out] source its unit.
    /// @param[in] mask M_t, word_count(F) words.
    /// @param[out] prior M_(t-1) when o_t gives it (V_t = 0 or X_t = 0), else M_t.
    /// @return whether o_t gives M_(t-1). False also for bits that are no h_t and q_t.
    template <typename Source>
    [[nodiscard]] bool mask_before(Source &source, ConstVectorView mask,
                                   VectorView prior) noexcept {
        const std::uint32_t length = current_.vector_length();
        PrefixVectors vectors;
        vectors.changes = PlainDecoder::part(current_.memory_.changes, length);
        vectors.values = PlainDecoder::part(current_.memory_.values, length);
        vectors.transform = PlainDecoder::part(current_.memory_.next_mask, length);
        PacketPrefix prefix;
        if (parse_prefix(source, length, vectors, prefix) != Status::Ok) {
            copy_vector(mask, prior);
            return false;
        }
        const bool unsent_values = prefix.effective_robustness == 0U;
        for (std::size_t w = 0; w < prior.size(); ++w) {
            prior[w] = unsent_values ? mask[w] ^ vectors.changes[w] : mask[w];
        }
        return unsent_values || !internal::has_one(read_only(vectors.changes));
    }

    /// Takes the mask of the output vector that is being decoded back over the kept ones, as far
    /// as it goes. Every output vector that it passes is read with that mask and must be
    /// accepted with it.
    ///
    /// @param[in] unit the unit that is being decoded; its mask is current_.mask().
    /// @param[in] missing output vectors missing before it.
    /// @return the oldest kept output vector that gets a mask, or count_ when none does. When it
    ///         is below count_, memory_.mask holds the mask to decode it with.
    template <typename Source>
    [[nodiscard]] std::uint32_t travel_back(const Source &unit, std::uint32_t missing) noexcept {
        const std::uint32_t length = current_.vector_length();
        const VectorView carried = PlainDecoder::part(memory_.mask, length);
        const VectorView prior = PlainDecoder::part(memory_.prior, length);
        Source again = unit;
        bool further = mask_before(again, current_.mask(), carried);
        std::uint32_t reached = count_;
        std::uint32_t lost = missing;
        while (further && reached != 0U && lost == 0U) {
            const std::size_t number = slot(reached - 1U);
            const KeptOutputVector &record = memory_.records[number];
            WordSource head = source_of(number);
            const bool beyond = mask_before(head, read_only(carried), prior);
            WordSource whole = source_of(number);
            PlainDecoder::MaskStep masks;
            masks.prior = read_only(prior);
            masks.expected = read_only(carried);
            if (!current_.confirms(whole, record.unit_bits, masks)) {
                break; // not an output vector with that mask: nothing passes it
            }
            copy_vector(read_only(prior), carried);
            further = beyond;
            lost = record.lost_before;
            --reached;
        }
        return reached;
    }

    /// Decodes again, from the state before the oldest kept output vector, all that is kept and
    /// then the unit that is being decoded. Of the input vectors that this gives for kept output
    /// vectors, it delivers those not delivered before that lie at most 2^32 - 1 back.
    ///
    /// @param[in] unit the unit that is being decoded.
    /// @param[in] incoming its length and what is missing before it.
    /// @param[in] restart the kept output vector before which memory_.mask is put into the
    ///            decoder, or kNoRestart.
    /// @param[out] result what the unit that is being decoded gives now.
    /// @param[in] earlier see decode().
    /// @return the status for that unit.
    template <typename Source, typename Sink>
    [[nodiscard]] Status replay(const Source &unit, const Incoming &incoming, std::uint32_t restart,
                                DecodeResult &result, Sink &&earlier) noexcept {
        current_.restore_from(past_);
        // F is known to both decoders whenever something is decoded again.
        const VectorView carried = PlainDecoder::part(memory_.mask, current_.vector_length());
        // How far the oldest kept output vector lies before the one that is being decoded, in 64
        // bits: at most kMaxKeptOutputVectors counts of 32 bits. A count that stands for
        // 2^32 - 1 or more brings the sum above kLargestBack, so a sum up to there is exact.
        std::uint64_t back = std::uint64_t{incoming.missing} + 1U;
        for (std::uint32_t age = 1U; age < count_; ++age) {
            back += std::uint64_t{memory_.records[slot(age)].lost_before} + 1U;
        }
        for (std::uint32_t age = 0U; age < count_; ++age) {
            const std::size_t number = slot(age);
            KeptOutputVector &record = memory_.records[number];
            if (age != 0U) {
                back -= std::uint64_t{record.lost_before} + 1U;
            }
            WordSource source = source_of(number);
            DecodeResult kept_result;
            const Status status = current_.step(
                source, PlainDecoder::delimited(record.unit_bits), counted(record.lost_before),
                age == restart ? read_only(carried) : ConstVectorView{}, kept_result);
            // A refused one counts as missing from here on, which the decoder sees to itself.
            if (status == Status::Ok && kept_result.vector_delivered && !record.delivered) {
                // Only those from `restart` on give what they did not give before, and nothing
                // is missing between them and the incoming one (travel_back).
                internal::assert_precondition(back <= kLargestBack);
                record.delivered = true;
                RecoveredVector found;
                found.back = static_cast<std::uint32_t>(back);
                found.vector = current_.vector();
                earlier(static_cast<const RecoveredVector &>(found));
            }
        }
        Source again = unit;
        return current_.step(again, PlainDecoder::delimited(incoming.unit_bits),
                             counted(incoming.missing), ConstVectorView{}, result);
    }

    /// Keeps an output vector whose mask is unknown. With no room for it, nothing is kept; with
    /// all records in use, the oldest one is given up, and the state of `past_` moves over it.
    ///
    /// @param[in] unit its unit.
    /// @param[in] incoming its length and what is missing before it.
    /// @param[in] delivered whether its input vector has been delivered.
    template <typename Source>
    void keep(const Source &unit, const Incoming &incoming, bool delivered) noexcept {
        if (memory_.records.size() == 0U || kept_words(incoming.unit_bits) > slot_words_) {
            count_ = 0U;
            return;
        }
        if (count_ == memory_.records.size()) {
            const KeptOutputVector &record = memory_.records[slot(0U)];
            WordSource source = source_of(slot(0U));
            DecodeResult ignored;
            // The outcome only matters for the state; a refusal counts there as a missing one.
            static_cast<void>(past_.step(source, PlainDecoder::delimited(record.unit_bits),
                                         counted(record.lost_before), ConstVectorView{}, ignored));
            oldest_ = static_cast<std::uint32_t>(slot(1U));
            --count_;
        }
        const std::size_t number = slot(count_);
        Source again = unit;
        keep_bits(again, incoming.unit_bits, words_of(number));
        KeptOutputVector &record = memory_.records[number];
        record.unit_bits = incoming.unit_bits;
        record.lost_before = incoming.missing;
        record.delivered = delivered;
        ++count_;
    }

    PlainDecoder current_; ///< has been given everything
    PlainDecoder past_;    ///< has been given what is older than the kept output vectors
    RecoveringMemory memory_;
    std::size_t slot_words_ = 0U; ///< words of one kept output vector
    std::uint32_t oldest_ = 0U;   ///< the slot of the oldest kept output vector
    std::uint32_t count_ = 0U;    ///< kept output vectors
    std::uint32_t skipped_ = 0U;  ///< missing since the newest kept one: the refused units
};

} // namespace ccsds124

#endif // CCSDS124X0B1_CORE_RECOVERING_DECODER_HPP
