// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_HYBRID_DECODER_HPP
#define CCSDS123X0B2_CORE_HYBRID_DECODER_HPP

// Hardware-ready core (C++17). The hybrid entropy decoder, with the interface of a backward
// entropy decoder of entropy_interface.hpp: it reads the compressed image body from its end and
// gives the elements of the entropy coder input sequence from the last one to the first
// (5.4.3.3.1). The standard defines the encoder; everything here is its inverse, step by step in
// reverse order.
//
// State: per band the high-resolution accumulator, in memory of the caller (the counter follows
// from t); and for each of the 16 low-entropy codes the input symbols that were decoded and not
// yet given out. Those symbols are the front of one input codeword, that is, a proper prefix, so
// the state of a code is one prefix number, 0 when nothing is left.
//
// Bits read for one mapped quantizer index, backwards, each part only when it applies:
//   3. an output codeword, when the code of the index has no symbol left: the last symbol of its
//      input codeword is the one of this index, the others stay for earlier indices;
//   2. delta itself (t = 0), or its reversed GPO2 codeword (high entropy), or that of the part
//      above the input symbol limit (low entropy, escape symbol);
//   1. the least significant bit of the older accumulator, when the statistics were rescaled.
//
// Every bit string decodes to something or is rejected with Status::InvalidCodedData; nothing
// asserts and every loop is bounded. Rejected are exactly the bit strings that no encoder
// produces: a one bit that is missing among the last 8 B bits, a GPO2 codeword in its escape
// form whose value had a shorter form, a value of delta of 2^D or more, an accumulator that no
// older state leads to or that leaves its bounds, an initial accumulator of 2^(D + gamma0) or
// more, and symbols of a low-entropy code left over at the start. Running out of data shows in
// source.overrun(), which the pipeline checks.
//
// @req 5.4.3.3

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/entropy_interface.hpp>
#include <ccsds123x0b2/core/hybrid_statistics.hpp>
#include <ccsds123x0b2/core/hybrid_tables.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace ccsds123 {

namespace internal {

/// @param[in,out] source the compressed image.
/// @param[in] count 0 to 32.
/// @return the count bits before the position, which moves back past them.
template <typename Source>
[[nodiscard]] std::uint32_t read_backward(Source &source, unsigned count) noexcept {
    const std::uint32_t value = source.peek_bits_backward(count);
    source.skip_bits_backward(count);
    return value;
}

/// Reads, backwards, the reversed length-limited GPO2 codeword that write_reversed_gpo2 writes.
/// @req 5.4.3.3.3.2.1
///
/// @param[in] k code index, 0 to 30.
/// @param[in] params coder parameters (Umax and D).
/// @param[in,out] source the compressed image.
/// @param[out] j the value; it can be 2^D or more with invalid data, which the caller checks.
/// @return Status::Ok, or Status::InvalidCodedData for the form with Umax zeros and a value that
///         the other form encodes.
template <typename Source>
[[nodiscard]] Status read_reversed_gpo2(unsigned k, const HybridCoderParams &params, Source &source,
                                        std::uint64_t &j) noexcept {
    const std::uint32_t window = source.peek_bits_backward(params.unary_length_limit);
    unsigned zeros = 0; // zeros next to the position, at most Umax of them
    while (zeros < params.unary_length_limit && ((window >> zeros) & 1U) == 0U) {
        ++zeros;
    }
    if (zeros < params.unary_length_limit) {
        source.skip_bits_backward(zeros + 1U); // the zeros and the one before them
        j = (std::uint64_t{zeros} << k) | read_backward(source, k);
        return Status::Ok;
    }
    source.skip_bits_backward(zeros);
    j = read_backward(source, params.dynamic_range);
    return (j >> k) >= params.unary_length_limit ? Status::Ok : Status::InvalidCodedData;
}

/// Walks a binary tree of kLowEntropyTables from its root, one bit backwards at a time, until a
/// leaf. The trees are complete and no deeper than max_depth, so the walk ends at a leaf.
///
/// @param[in] branches the array that holds the tree.
/// @param[in] first the first branch of the tree.
/// @param[in] max_depth the length of the longest codeword of the array.
/// @param[in,out] source the compressed image.
/// @return the leaf.
template <std::size_t Size, typename Source>
[[nodiscard]] LowEntropyBranch walk_backward(const std::array<LowEntropyBranch, Size> &branches,
                                             std::uint32_t first, unsigned max_depth,
                                             Source &source) noexcept {
    LowEntropyBranch branch; // target 0 is the root
    for (unsigned depth = 0; depth < max_depth && !branch.leaf; ++depth) {
        branch = branches[first + 2U * std::uint32_t{branch.target} + read_backward(source, 1U)];
    }
    return branch;
}

} // namespace internal

/// The hybrid entropy decoder. Call init(), then begin() on a source whose position is after the
/// last bit of the compressed image, then decode_previous() for every slot of the entropy coder
/// input sequence from the last one to the first, then finish(). After the first error the
/// decoder must not be used further. @req 5.4.3.3
class HybridDecoder {
  public:
    /// Prepares the decoder. The initial accumulator values of the parameters are not used: the
    /// compressed image gives the final ones.
    ///
    /// @param[in] image a valid image.
    /// @param[in] fidelity the fidelity settings of valid predictor parameters; DA and DR are
    ///            used when the sequence holds error limits.
    /// @param[in] encoding valid encoder parameters with coder Hybrid.
    /// @param[in] accumulators memory for the statistics, at least NZ elements; it must outlive
    ///            the decoder. Its contents need no initialization. After a successful
    ///            decompression, element z holds the initial accumulator value of band z that the
    ///            compressor used.
    /// @return Status::Ok, or Status::InsufficientMemory when accumulators has fewer than NZ
    ///         elements, and then the decoder must not be used.
    [[nodiscard]] Status init(const ImageParams &image, const FidelityParams &fidelity,
                              const EncodingParams &encoding,
                              ArrayView<std::uint64_t> accumulators) noexcept {
        params_ = internal::make_hybrid_coder_params(image, fidelity, encoding);
        if (accumulators.size() < image.nz) {
            return Status::InsufficientMemory;
        }
        accumulators_ = accumulators;
        pending_prefix_ = {};
        return Status::Ok;
    }

    /// Reads the compressed image tail backwards: the fill bits, the one bit, the final
    /// accumulators from band NZ - 1 to band 0, and the flush words from code 15 to code 0.
    /// @req 5.4.3.3.5.4
    ///
    /// @param[in,out] source the compressed image, positioned after its last bit.
    /// @return Status::Ok, or Status::InvalidCodedData when the last 8 B bits hold no one, or a
    ///         final accumulator is out of its bounds.
    template <typename Source> [[nodiscard]] Status begin(Source &source) noexcept {
        static_assert(is_backward_bit_source<Source>::value, "see entropy_interface.hpp");
        if (!skip_fill_bits(source)) {
            return Status::InvalidCodedData;
        }
        const std::uint64_t last = std::uint64_t{params_.nx} * params_.ny - 1U;
        const std::uint64_t bound =
            internal::accumulator_bound(params_, internal::counter_at(params_, last));
        const unsigned width = internal::final_accumulator_bits(params_);
        for (std::uint32_t z = params_.nz; z > 0U; --z) {
            std::uint64_t value = internal::read_backward(source, width > 32U ? 32U : width);
            if (width > 32U) { // up to 45 bits: the high part comes second
                value |= std::uint64_t{internal::read_backward(source, width - 32U)} << 32U;
            }
            if (value >= bound) {
                return Status::InvalidCodedData;
            }
            accumulators_[z - 1U] = value;
        }
        for (unsigned code = internal::kLowEntropyCodeCount; code > 0U; --code) {
            pending_prefix_[code - 1U] =
                internal::walk_backward(internal::kLowEntropyTables.flush_trees,
                                        internal::kLowEntropyLayouts[code - 1U].first_flush_branch,
                                        internal::kLongestFlushWord, source)
                    .target;
        }
        return Status::Ok;
    }

    /// Decodes the element before the position.
    ///
    /// @param[in] slot its place in the sequence; the calls go from the last slot to the first.
    /// @param[in,out] source the compressed image.
    /// @param[out] value the element, below 2^D, 2^DA or 2^DR by the kind of the slot; valid
    ///             when Status::Ok is returned.
    /// @return Status::Ok or Status::InvalidCodedData.
    template <typename Source>
    [[nodiscard]] Status decode_previous(const Slot &slot, Source &source,
                                         std::uint32_t &value) noexcept {
        static_assert(is_backward_bit_source<Source>::value, "see entropy_interface.hpp");
        value = 0U;
        if (slot.kind != SlotKind::MappedIndex) {
            value = internal::read_backward(source, internal::error_limit_bits(params_, slot.kind));
            return Status::Ok; // 5.4.3.3.5.1.1
        }
        if (is_first_index_of_band(slot)) {
            return decode_first_index(slot.at.z, source, value);
        }
        return decode_with_statistics(slot.at.z, internal::sample_index(slot.at, params_.nx),
                                      source, value);
    }

    /// The check after the first element of the sequence: every low-entropy code was empty when
    /// compression began (5.4.3.3.3.3.2), so no decoded symbol may be left.
    ///
    /// @param[in,out] source the compressed image; nothing is read.
    /// @return Status::Ok or Status::InvalidCodedData.
    template <typename Source> [[nodiscard]] Status finish(Source &source) noexcept {
        static_assert(is_backward_bit_source<Source>::value, "see entropy_interface.hpp");
        static_cast<void>(source);
        bool empty = true;
        for (const std::uint16_t prefix : pending_prefix_) {
            empty = empty && prefix == 0U;
        }
        return empty ? Status::Ok : Status::InvalidCodedData;
    }

  private:
    /// Skips the fill bits and the one bit before them. @req 5.4.3.3.5.4.4 5.4.3.3.5.4.5
    ///
    /// @param[in,out] source the compressed image, positioned after its last bit.
    /// @return false when the last 8 B bits are all zeros: fill bits are fewer than that.
    template <typename Source> [[nodiscard]] bool skip_fill_bits(Source &source) const noexcept {
        bool found = false;
        for (unsigned i = 0; i < 8U * params_.output_word_size && !found; ++i) {
            found = internal::read_backward(source, 1U) != 0U;
        }
        return found;
    }

    /// delta_z(0), which is uncoded. What is left in the accumulator of the band is its initial
    /// value, which has to be in its range. @req 5.4.3.3.4.3 5.4.3.3.5.1.3
    ///
    /// @param[in] z band.
    /// @param[in,out] source the compressed image.
    /// @param[out] value delta_z(0).
    /// @return Status::Ok or Status::InvalidCodedData.
    template <typename Source>
    [[nodiscard]] Status decode_first_index(std::uint32_t z, Source &source,
                                            std::uint32_t &value) const noexcept {
        value = internal::read_backward(source, params_.dynamic_range);
        const std::uint64_t limit =
            std::uint64_t{1} << (unsigned{params_.dynamic_range} + params_.initial_count_exponent);
        return accumulators_[z] < limit ? Status::Ok : Status::InvalidCodedData;
    }

    /// A mapped quantizer index with t > 0: its code follows from the statistics at t, and with
    /// the index the statistics step back to t - 1. @req 5.4.3.3.4.4 5.4.3.3.5
    ///
    /// @param[in] z band.
    /// @param[in] t sample index, above 0.
    /// @param[in,out] source the compressed image.
    /// @param[out] value delta_z(t).
    /// @return Status::Ok or Status::InvalidCodedData.
    template <typename Source>
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): z and t as in the standard
    [[nodiscard]] Status decode_with_statistics(std::uint32_t z, std::uint64_t t, Source &source,
                                                std::uint32_t &value) noexcept {
        const std::uint64_t accumulator = accumulators_[z];
        const std::uint32_t counter = internal::counter_at(params_, t);
        std::uint64_t index = 0;
        Status status = Status::Ok;
        if (internal::is_high_entropy(accumulator, counter)) {
            const unsigned k = internal::high_entropy_parameter(params_, accumulator, counter);
            status = internal::read_reversed_gpo2(k, params_, source, index);
        } else {
            status =
                decode_low_entropy(internal::low_entropy_code(accumulator, counter), source, index);
        }
        if (status != Status::Ok || index > max_unsigned_of_width(params_.dynamic_range)) {
            return Status::InvalidCodedData;
        }
        value = static_cast<std::uint32_t>(index);

        const std::uint32_t older_counter = internal::counter_at(params_, t - 1U);
        const bool rescaled = older_counter == internal::largest_counter(params_);
        const std::uint32_t low_bit = rescaled ? internal::read_backward(source, 1U) : 0U;
        const std::int64_t older =
            internal::previous_accumulator(accumulator, value, rescaled, low_bit);
        if (older < 0 || static_cast<std::uint64_t>(older) >=
                             internal::accumulator_bound(params_, older_counter)) {
            return Status::InvalidCodedData;
        }
        accumulators_[z] = static_cast<std::uint64_t>(older);
        return Status::Ok;
    }

    /// Takes the last symbol that is left of low-entropy code `code`, reading an output codeword
    /// first when none is left; after the escape symbol it reads the rest of the value.
    /// @req 5.4.3.3.5.3 Equation (67).
    ///
    /// @param[in] code the low-entropy code index i.
    /// @param[in,out] source the compressed image.
    /// @param[out] index delta_z(t); it can be 2^D or more with invalid data.
    /// @return Status::Ok or Status::InvalidCodedData.
    template <typename Source>
    [[nodiscard]] Status decode_low_entropy(unsigned code, Source &source,
                                            std::uint64_t &index) noexcept {
        const internal::LowEntropyLayout &layout = internal::kLowEntropyLayouts[code];
        std::uint32_t input_symbol = 0;
        std::uint16_t &pending = pending_prefix_[code];
        if (pending == 0U) {
            const internal::LowEntropyBranch leaf = internal::walk_backward(
                internal::kLowEntropyTables.output_trees, layout.first_output_branch,
                internal::kLongestOutputCodeword, source);
            pending = leaf.target;
            input_symbol = leaf.symbol;
        } else {
            const internal::LowEntropyPrefix &prefix =
                internal::kLowEntropyTables.prefixes[layout.first_prefix + pending];
            pending = prefix.shorter;
            input_symbol = prefix.last_symbol;
        }
        const std::uint32_t limit = internal::kLowEntropyInputLimit[code];
        if (input_symbol <= limit) {
            index = input_symbol;
            return Status::Ok;
        }
        std::uint64_t residual = 0;
        const Status status = internal::read_reversed_gpo2(0U, params_, source, residual);
        index = residual + limit + 1U;
        return status;
    }

    internal::HybridCoderParams params_;
    ArrayView<std::uint64_t> accumulators_;
    /// Per code, the decoded symbols that earlier indices will take, as a prefix number.
    std::array<std::uint16_t, internal::kLowEntropyCodeCount> pending_prefix_ = {};
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_HYBRID_DECODER_HPP
