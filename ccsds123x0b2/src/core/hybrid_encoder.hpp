// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_HYBRID_ENCODER_HPP
#define CCSDS123X0B2_CORE_HYBRID_ENCODER_HPP

// Hardware-ready core (C++17). The hybrid entropy encoder (5.4.3.3), with the interface of an
// entropy encoder of entropy_interface.hpp.
//
// State: per band the high-resolution accumulator and the counter, in memory of the caller; and
// the active prefix of each of the 16 low-entropy codes, which all bands share (5.4.3.3.3.3.2).
//
// Bits written for one mapped quantizer index, in this order, each part only when it applies:
//   1. the least significant bit of the accumulator, when the statistics are rescaled;
//   2. delta itself (t = 0), or its reversed GPO2 codeword (high entropy), or the reversed GPO2
//      codeword of the part above the input symbol limit (low entropy, escape symbol);
//   3. the output codeword of a low-entropy code whose input codeword this index completes.
// That is at most 1 + (32 + 32) + 21 bits, in at most four calls of write_bits.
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
#include <cstdint>

namespace ccsds123 {

namespace internal {

/// Writes the reversed length-limited GPO2 codeword of j with code index k: the k low bits of j,
/// a one and floor(j / 2^k) zeros; or, when that quotient reaches Umax, the D bits of j and Umax
/// zeros. @req 5.4.3.3.3.2.1
///
/// @param[in] j the value, below 2^D.
/// @param[in] k code index, 0 to 30.
/// @param[in] params coder parameters (Umax and D).
/// @param[in,out] sink the compressed image.
template <typename Sink>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): j and k as in the standard
void write_reversed_gpo2(std::uint32_t j, unsigned k, const HybridCoderParams &params,
                         Sink &sink) noexcept {
    const std::uint32_t quotient = j >> k;
    if (quotient < params.unary_length_limit) {
        sink.write_bits(j & max_unsigned_of_width(k), k);
        // The one and the zeros after it are one number of quotient + 1 bits.
        sink.write_bits(std::uint32_t{1} << quotient, quotient + 1U);
    } else {
        sink.write_bits(j, params.dynamic_range);
        sink.write_bits(0U, params.unary_length_limit);
    }
}

} // namespace internal

/// The statistics of one band in the encoder.
struct HybridEncoderState {
    std::uint64_t accumulator = 0; ///< high-resolution accumulator (5.4.3.3.4.1)
    std::uint32_t counter = 0;     ///< Gamma
};

/// The hybrid entropy encoder. Call init() before the first symbol, then encode() with every
/// element of the entropy coder input sequence in its order, then finish(). @req 5.4.3.3
class HybridEncoder {
  public:
    /// Starts a compressed image body.
    /// @req 5.4.3.3.3.3.2 5.4.3.3.4.2 5.4.3.3.4.3
    ///
    /// @param[in] image a valid image.
    /// @param[in] fidelity the fidelity settings of valid predictor parameters; DA and DR are
    ///            used when the sequence holds error limits.
    /// @param[in] encoding valid encoder parameters with coder Hybrid. The initial accumulator
    ///            values are copied; the array need not outlive the call.
    /// @param[in] bands memory for the statistics, at least NZ elements; it must outlive the
    ///            encoder. Its contents need no initialization.
    /// @return Status::Ok; Status::InsufficientMemory when bands has fewer than NZ elements;
    ///         Status::InvalidEncodingParameter when there are fewer than NZ initial accumulator
    ///         values or one of them is not below 2^(D + gamma0). Unless Status::Ok is returned,
    ///         the encoder must not be used.
    [[nodiscard]] Status init(const ImageParams &image, const FidelityParams &fidelity,
                              const EncodingParams &encoding,
                              ArrayView<HybridEncoderState> bands) noexcept {
        params_ = internal::make_hybrid_coder_params(image, fidelity, encoding);
        if (bands.size() < image.nz) {
            return Status::InsufficientMemory;
        }
        const Status status = validate_hybrid_initial_accumulators(image, encoding.hybrid);
        if (status != Status::Ok) {
            return status;
        }
        bands_ = bands;
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            HybridEncoderState &band = bands_[z];
            band.accumulator = encoding.hybrid.initial_accumulators[z];
            band.counter = internal::initial_counter(params_);
        }
        active_prefix_ = {};
        return Status::Ok;
    }

    /// Consumes the next element of the entropy coder input sequence and writes the bits that are
    /// ready.
    ///
    /// @param[in] symbol the element: a mapped index below 2^D, or an error limit below 2^DA or
    ///            2^DR, of a band below NZ. The first mapped index of each band comes before the
    ///            others, which follow in increasing t.
    /// @param[in,out] sink the compressed image.
    template <typename Sink> void encode(const Symbol &symbol, Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
        if (symbol.slot.kind != SlotKind::MappedIndex) {
            const unsigned width = internal::error_limit_bits(params_, symbol.slot.kind);
            internal::assert_precondition(symbol.value <= max_unsigned_of_width(width));
            sink.write_bits(symbol.value, width); // 5.4.3.3.5.1.1; the statistics do not change
            return;
        }
        internal::assert_precondition(symbol.value <= max_unsigned_of_width(params_.dynamic_range));
        if (is_first_index_of_band(symbol.slot)) {
            sink.write_bits(symbol.value, params_.dynamic_range); // 5.4.3.3.5.1.3
            return;
        }
        encode_with_statistics(symbol.slot.at.z, symbol.value, sink);
    }

    /// Writes the compressed image tail up to its final one bit: the flush word of each of the 16
    /// low-entropy codes, the final accumulator of each band, and the one. The fill bits that
    /// follow are appended by append_fill_bits (pipeline.hpp).
    /// @req 5.4.3.3.5.4.1 5.4.3.3.5.4.2 5.4.3.3.5.4.3 5.4.3.3.5.4.4
    ///
    /// @param[in,out] sink the compressed image.
    template <typename Sink> void finish(Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
        for (unsigned code = 0; code < internal::kLowEntropyCodeCount; ++code) {
            const internal::Codeword &word =
                internal::kLowEntropyTables
                    .flush_words[internal::kLowEntropyLayouts[code].first_prefix +
                                 active_prefix_[code]];
            sink.write_bits(word.bits, word.length);
        }
        const unsigned width = internal::final_accumulator_bits(params_);
        for (std::uint32_t z = 0; z < params_.nz; ++z) {
            const std::uint64_t value = bands_[z].accumulator;
            if (width > 32U) { // up to 45 bits: the high part first
                sink.write_bits(static_cast<std::uint32_t>(value >> 32U), width - 32U);
                sink.write_bits(static_cast<std::uint32_t>(value & 0xFFFFFFFFU), 32U);
            } else {
                sink.write_bits(static_cast<std::uint32_t>(value), width);
            }
        }
        sink.write_bits(1U, 1U);
    }

  private:
    /// A mapped quantizer index with t > 0. @req 5.4.3.3.5.1.2 5.4.3.3.5.1.4 5.4.3.3.5.2
    ///
    /// @param[in] z band.
    /// @param[in] index delta_z(t).
    /// @param[in,out] sink the compressed image.
    template <typename Sink>
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): z and delta as in the standard
    void encode_with_statistics(std::uint32_t z, std::uint32_t index, Sink &sink) noexcept {
        HybridEncoderState &band = bands_[z];
        const bool rescale = band.counter == internal::largest_counter(params_);
        if (rescale) {
            sink.write_bits(static_cast<std::uint32_t>(band.accumulator & 1U), 1U);
        }
        band.accumulator = internal::next_accumulator(band.accumulator, index, rescale);
        band.counter = internal::next_counter(params_, band.counter);
        if (internal::is_high_entropy(band.accumulator, band.counter)) {
            const unsigned k =
                internal::high_entropy_parameter(params_, band.accumulator, band.counter);
            internal::write_reversed_gpo2(index, k, params_, sink);
        } else {
            encode_low_entropy(internal::low_entropy_code(band.accumulator, band.counter), index,
                               sink);
        }
    }

    /// @req 5.4.3.3.5.3.2 5.4.3.3.5.3.3 5.4.3.3.5.3.4 5.4.3.3.5.3.5 Equation (67).
    ///
    /// @param[in] code the low-entropy code index i.
    /// @param[in] index delta_z(t).
    /// @param[in,out] sink the compressed image.
    template <typename Sink>
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): i and delta as in the standard
    void encode_low_entropy(unsigned code, std::uint32_t index, Sink &sink) noexcept {
        const std::uint32_t limit = internal::kLowEntropyInputLimit[code];
        std::uint32_t input_symbol = index;
        if (index > limit) {
            input_symbol = limit + 1U; // the escape symbol X
            internal::write_reversed_gpo2(index - limit - 1U, 0U, params_, sink);
        }
        const internal::LowEntropyLayout &layout = internal::kLowEntropyLayouts[code];
        const internal::LowEntropyStep &step =
            internal::kLowEntropyTables
                .steps[layout.first_step + std::uint32_t{active_prefix_[code]} * layout.symbols +
                       input_symbol];
        if (step.output.length != 0U) {
            sink.write_bits(step.output.bits, step.output.length);
        }
        active_prefix_[code] = step.next_prefix;
    }

    internal::HybridCoderParams params_;
    ArrayView<HybridEncoderState> bands_;
    std::array<std::uint16_t, internal::kLowEntropyCodeCount> active_prefix_ = {};
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_HYBRID_ENCODER_HPP
