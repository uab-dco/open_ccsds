// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_SAMPLE_ADAPTIVE_CODER_HPP
#define CCSDS123X0B2_CORE_SAMPLE_ADAPTIVE_CODER_HPP

// Hardware-ready core (C++17). The sample-adaptive entropy coder of 5.4.3.2, in both directions,
// with the interfaces of entropy_interface.hpp.
//
// The first part holds the calculations, one function per rule of the standard. The second part
// holds the statistics of the bands, which both directions keep in the same way. The encoder and
// the decoder come last.
//
// The coder follows the entropy coder input sequence slot by slot (core/sequence.hpp). It works
// with every sample order and interleaving depth, because its statistics are per band and the
// codeword of a mapped index depends only on the earlier mapped indices of the same band.

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/entropy_interface.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/core/symbol.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds123 {

/// The adaptive code selection statistics of one band (5.4.3.2.3.1): what the coder keeps from
/// one mapped index of a band to the next one. The caller provides the memory (see
/// sample_adaptive_state_count); its contents need no initialization.
struct SampleAdaptiveBandState {
    /// Sigma_z(t). With valid parameters it never exceeds (2^D - 1) Gamma(t), so it is below
    /// 2^(D + gamma*), at most 2^43.
    std::uint64_t accumulator = 0;
    /// Gamma(t), 2 to 2^gamma* - 1, at most 2047. It depends on t only, not on the band.
    std::uint32_t counter = 0;
};

/// @param[in] image a valid image.
/// @param[in] order the order of the entropy coder input sequence.
/// @return the number of elements of state memory that the sample-adaptive encoder and decoder
///         need: one per band in BI order; one in BSQ order, where a band ends before the next one
///         starts.
[[nodiscard]] inline std::size_t sample_adaptive_state_count(const ImageParams &image,
                                                             SampleOrder order) noexcept {
    return order == SampleOrder::BandSequential ? std::size_t{1}
                                                : static_cast<std::size_t>(image.nz);
}

namespace internal {

// Calculations.

/// k'_z, the value of the code parameter that the initial statistics of a band give.
/// @req 5.4.3.2.3.3 Equation (59).
///
/// @param[in] init_value k''_z, 0 to min(D - 2, 14).
/// @param[in] dynamic_range D, 2 to 32.
/// @return k'_z, 0 to D - 2.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline unsigned initial_code_parameter(unsigned init_value,
                                                     unsigned dynamic_range) noexcept {
    // k''z <= 30 - D, written so that no unsigned value goes below zero
    if (init_value + dynamic_range <= 30U) {
        return init_value;
    }
    return init_value + (init_value + dynamic_range - 30U);
}

/// The statistics of a band at t = 1. @req 5.4.3.2.3.2 5.4.3.2.3.3 Equations (57) and (58).
///
/// @param[in] code_parameter k'_z, 0 to 30.
/// @param[in] count_exponent gamma0, 1 to 8.
/// @return Gamma(1) and Sigma_z(1).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline SampleAdaptiveBandState initial_statistics(unsigned code_parameter,
                                                                unsigned count_exponent) noexcept {
    assert_precondition(code_parameter <= 30U);
    assert_precondition(count_exponent <= kMaxInitialCountExponent);
    SampleAdaptiveBandState state;
    state.counter = std::uint32_t{1} << count_exponent;
    const std::uint64_t scaled = (std::uint64_t{3} << (code_parameter + 6U)) - 49U;
    state.accumulator = (scaled * state.counter) >> 7U;
    return state;
}

/// k_z(t), the code parameter of the mapped index delta_z(t), t > 0. @req 5.4.3.2.4.3
/// Equation (62).
///
/// @param[in] state Sigma_z(t) and Gamma(t).
/// @param[in] dynamic_range D, 2 to 32.
/// @return the largest k from 1 to D - 2 with Gamma(t) 2^k <= Sigma_z(t) + floor(49 Gamma(t) /
///         2^7), or 0 when there is none, which includes 2 Gamma(t) above that bound.
[[nodiscard]] inline unsigned code_parameter(const SampleAdaptiveBandState &state,
                                             unsigned dynamic_range) noexcept {
    assert_precondition(dynamic_range >= kMinDynamicRange);
    assert_precondition(dynamic_range <= kMaxDynamicRange);
    const std::uint64_t bound = state.accumulator + ((std::uint64_t{49} * state.counter) >> 7U);
    unsigned largest = 0;
    for (unsigned k = 1; k + 2U <= dynamic_range; ++k) { // at most 30 turns
        if ((std::uint64_t{state.counter} << k) <= bound) {
            largest = k;
        }
    }
    return largest;
}

/// Takes the statistics of a band from t - 1 to t, for t > 1. @req 5.4.3.2.3.4
/// Equations (60) and (61).
///
/// @param[in,out] state Sigma_z(t - 1) and Gamma(t - 1) on entry, Sigma_z(t) and Gamma(t) on
///                return.
/// @param[in] mapped_index delta_z(t - 1), below 2^D.
/// @param[in] counter_size gamma*, 4 to 11; Gamma(t - 1) is at most 2^gamma* - 1.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
inline void update_statistics(SampleAdaptiveBandState &state, std::uint32_t mapped_index,
                              unsigned counter_size) noexcept {
    const std::uint32_t last_count = (std::uint32_t{1} << counter_size) - 1U;
    assert_precondition(state.counter <= last_count);
    if (state.counter < last_count) {
        state.accumulator += mapped_index;
        state.counter += 1U;
    } else {
        state.accumulator = (state.accumulator + mapped_index + 1U) >> 1U;
        state.counter = (state.counter + 1U) >> 1U;
    }
}

/// A codeword as the two fields in which it is written, the first one first. Each field is an
/// unsigned integer written most significant bit first.
struct Gpo2Codeword {
    std::uint32_t unary_value = 0;  ///< the unary part: 0, or 1 when it ends with a 'one'
    unsigned unary_length = 0;      ///< 1 to 32 bits
    std::uint32_t binary_value = 0; ///< the binary part
    unsigned binary_length = 0;     ///< 0 to 32 bits
};

/// The length-limited Golomb-power-of-2 codeword R_k(j). @req 5.4.3.2.2.1 5.4.3.2.2.2
///
/// @param[in] j the integer to encode, below 2^D.
/// @param[in] k the code index, 0 to D - 2.
/// @param[in] unary_limit Umax, 8 to 32.
/// @param[in] dynamic_range D, 2 to 32.
/// @return the codeword, at most Umax + D bits.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] inline Gpo2Codeword gpo2_codeword(std::uint32_t j, unsigned k, unsigned unary_limit,
                                                unsigned dynamic_range) noexcept {
    assert_precondition(k + 2U <= dynamic_range);
    assert_precondition(j <= max_unsigned_of_width(dynamic_range));
    Gpo2Codeword codeword;
    const std::uint32_t quotient = j >> k; // floor(j / 2^k)
    if (quotient < unary_limit) {
        codeword.unary_value = 1U; // `quotient` zeros, then a one
        codeword.unary_length = static_cast<unsigned>(quotient) + 1U;
        codeword.binary_value = j & max_unsigned_of_width(k);
        codeword.binary_length = k;
    } else {
        codeword.unary_value = 0U; // Umax zeros
        codeword.unary_length = unary_limit;
        codeword.binary_value = j;
        codeword.binary_length = dynamic_range;
    }
    return codeword;
}

/// @param[in] window an unsigned integer below 2^width.
/// @param[in] width 1 to 32.
/// @return the number of zeros before the first one among the width bits of the window, taken
///         from the most significant one; width when all are zero.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] inline unsigned count_leading_zeros(std::uint32_t window, unsigned width) noexcept {
    assert_precondition(width >= 1U);
    assert_precondition(width <= 32U);
    unsigned zeros = 0;
    while (zeros < width && ((window >> (width - 1U - zeros)) & 1U) == 0U) { // at most 32 turns
        ++zeros;
    }
    return zeros;
}

/// Reads one codeword R_k(j) and gives back j. It accepts exactly the codewords that
/// gpo2_codeword makes for a j below 2^D. @req 5.4.3.2.2.1
///
/// @param[in,out] source the compressed image, at the start of the codeword.
/// @param[in] k the code index, 0 to D - 2.
/// @param[in] unary_limit Umax, 8 to 32.
/// @param[in] dynamic_range D, 2 to 32.
/// @param[out] value j; 0 when the codeword is refused.
/// @return Status::Ok, or Status::InvalidCodedData for a unary form that gives a j of more than D
///         bits, and for an escape form (Umax zeros) with a j that has to be written in the unary
///         form, because floor(j / 2^k) is below Umax.
template <typename Source>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): named after the standard's symbols
[[nodiscard]] Status read_gpo2_codeword(Source &source, unsigned k, unsigned unary_limit,
                                        unsigned dynamic_range, std::uint32_t &value) noexcept {
    assert_precondition(k + 2U <= dynamic_range);
    value = 0U;
    const unsigned zeros = count_leading_zeros(source.peek_bits(unary_limit), unary_limit);
    if (zeros < unary_limit) {
        source.skip_bits(zeros + 1U);
        const std::uint32_t remainder = source.peek_bits(k);
        source.skip_bits(k);
        const std::uint64_t j = (std::uint64_t{zeros} << k) | remainder;
        if (j > max_unsigned_of_width(dynamic_range)) {
            return Status::InvalidCodedData;
        }
        value = static_cast<std::uint32_t>(j);
        return Status::Ok;
    }
    source.skip_bits(unary_limit);
    const std::uint32_t j = source.peek_bits(dynamic_range);
    source.skip_bits(dynamic_range);
    if ((j >> k) < unary_limit) {
        return Status::InvalidCodedData;
    }
    value = j;
    return Status::Ok;
}

// Statistics of the bands.

/// The parameters of the coder and the statistics of every band: all that the encoder and the
/// decoder share. @req 5.4.3.2.3
class SampleAdaptiveModel {
  public:
    /// Checks the parameters and takes the memory. On any error the model stays unusable.
    ///
    /// @param[in] image image parameters, with any values.
    /// @param[in] fidelity fidelity settings, with any values. They give the widths DA and DR of
    ///            the periodic error limit values.
    /// @param[in] encoding encoder parameters, with any values. Only order and sample_adaptive are
    ///            read. When no accumulator initialization constant is specified, the memory of
    ///            the table must stay valid and unchanged while the model is used.
    /// @param[in] state memory for the statistics, at least sample_adaptive_state_count()
    ///            elements, with any contents; it must stay valid while the model is used.
    /// @return Status::Ok, Status::InvalidImageParameter, Status::InvalidPredictorParameter (the
    ///         fidelity settings), Status::InvalidEncodingParameter (the order, periodic error
    ///         limit updating with BSQ order, or a parameter of the coder) or
    ///         Status::InsufficientMemory; the first of these that applies.
    [[nodiscard]] Status init(const ImageParams &image, const FidelityParams &fidelity,
                              const EncodingParams &encoding,
                              ArrayView<SampleAdaptiveBandState> state) noexcept {
        ready_ = false;
        const Status status = check_parameters(image, fidelity, encoding);
        if (status != Status::Ok) {
            return status;
        }
        if (state.size() < sample_adaptive_state_count(image, encoding.order)) {
            return Status::InsufficientMemory;
        }
        const SampleAdaptiveParams &params = encoding.sample_adaptive;
        state_ = state;
        accumulator_table_ = params.accumulator_table;
        use_accumulator_constant_ = params.use_accumulator_constant;
        accumulator_constant_ = params.accumulator_constant;
        band_sequential_ = encoding.order == SampleOrder::BandSequential;
        dynamic_range_ = image.dynamic_range;
        unary_limit_ = params.unary_length_limit;
        count_exponent_ = params.initial_count_exponent;
        counter_size_ = params.rescaling_counter_size;
        const bool periodic = fidelity.periodic_update;
        absolute_width_ =
            periodic && uses_absolute_limits(fidelity.method) ? fidelity.absolute.bit_depth : 0U;
        relative_width_ =
            periodic && uses_relative_limits(fidelity.method) ? fidelity.relative.bit_depth : 0U;
        ready_ = true;
        return Status::Ok;
    }

    /// @return whether the last call of init returned Status::Ok.
    [[nodiscard]] bool ready() const noexcept { return ready_; }

    /// @return D.
    [[nodiscard]] unsigned dynamic_range() const noexcept { return dynamic_range_; }

    /// @return Umax.
    [[nodiscard]] unsigned unary_limit() const noexcept { return unary_limit_; }

    /// @req 5.4.3.2.4.1
    ///
    /// @param[in] kind one of the two error limit kinds, of a kind that the sequence holds.
    /// @return DA or DR, the number of bits of an error limit value of that kind.
    [[nodiscard]] unsigned error_limit_width(SlotKind kind) const noexcept {
        const unsigned width =
            kind == SlotKind::AbsoluteErrorLimit ? absolute_width_ : relative_width_;
        assert_precondition(width != 0U);
        return width;
    }

    /// Sets the statistics of a band to their initial values. Called at its first mapped index,
    /// delta_z(0), which does not enter them. @req 5.4.3.2.3.2 5.4.3.2.3.3
    ///
    /// @param[in] z the band, below NZ.
    void start_band(std::uint32_t z) noexcept {
        const unsigned init_value = use_accumulator_constant_ ? unsigned{accumulator_constant_}
                                                              : unsigned{accumulator_table_[z]};
        state_[index_of(z)] =
            initial_statistics(initial_code_parameter(init_value, dynamic_range_), count_exponent_);
    }

    /// @param[in] z a band whose statistics were started and are those of the current t > 0.
    /// @return k_z(t).
    [[nodiscard]] unsigned parameter_of(std::uint32_t z) const noexcept {
        return code_parameter(state_[index_of(z)], dynamic_range_);
    }

    /// Takes the statistics of a band to the next t, after delta_z(t), t > 0, was coded.
    ///
    /// @param[in] z the band.
    /// @param[in] mapped_index delta_z(t), below 2^D.
    void update(std::uint32_t z, std::uint32_t mapped_index) noexcept {
        update_statistics(state_[index_of(z)], mapped_index, counter_size_);
    }

  private:
    /// The checks of init that do not involve the memory.
    ///
    /// @param[in] image image parameters, with any values.
    /// @param[in] fidelity fidelity settings, with any values.
    /// @param[in] encoding encoder parameters, with any values.
    /// @return Status::Ok, Status::InvalidImageParameter, Status::InvalidPredictorParameter or
    ///         Status::InvalidEncodingParameter.
    [[nodiscard]] static Status check_parameters(const ImageParams &image,
                                                 const FidelityParams &fidelity,
                                                 const EncodingParams &encoding) noexcept {
        if (validate_image_params(image) != Status::Ok) {
            return Status::InvalidImageParameter;
        }
        if (!valid_fidelity_params(image, fidelity)) {
            return Status::InvalidPredictorParameter;
        }
        // BI order, or BSQ order without periodic error limit updating (4.8.2.4.4)
        const bool order_allowed =
            encoding.order == SampleOrder::BandInterleaved ||
            (encoding.order == SampleOrder::BandSequential && !fidelity.periodic_update);
        if (!order_allowed || !valid_sample_adaptive(image, encoding.sample_adaptive)) {
            return Status::InvalidEncodingParameter;
        }
        return Status::Ok;
    }

    /// @param[in] z the band.
    /// @return where the statistics of the band are.
    [[nodiscard]] std::size_t index_of(std::uint32_t z) const noexcept {
        return band_sequential_ ? std::size_t{0} : static_cast<std::size_t>(z);
    }

    ArrayView<SampleAdaptiveBandState> state_;
    ArrayView<const std::uint8_t> accumulator_table_;
    bool ready_ = false;
    bool use_accumulator_constant_ = true;
    bool band_sequential_ = false;
    std::uint8_t accumulator_constant_ = 0;
    unsigned dynamic_range_ = 0;
    unsigned unary_limit_ = 0;
    unsigned count_exponent_ = 0;
    unsigned counter_size_ = 0;
    unsigned absolute_width_ = 0; ///< DA, or 0 when the sequence holds no absolute limits
    unsigned relative_width_ = 0; ///< DR, or 0 when the sequence holds no relative limits
};

} // namespace internal

// Encoder and decoder.

/// The sample-adaptive entropy encoder: an entropy encoder of entropy_interface.hpp. Each symbol
/// is written out completely as soon as it is consumed. @req 5.4.3.2
class SampleAdaptiveEncoder {
  public:
    /// Must return Status::Ok before the first symbol. It can be called again to start another
    /// compressed image.
    ///
    /// @param[in] image image parameters, with any values.
    /// @param[in] fidelity fidelity settings, with any values.
    /// @param[in] encoding encoder parameters, with any values; only order and sample_adaptive are
    ///            read. A table of accumulator initialization values must stay valid and
    ///            unchanged while the encoder is used.
    /// @param[in] state memory for the statistics, at least
    ///            sample_adaptive_state_count(image, encoding.order) elements, with any contents;
    ///            it must stay valid while the encoder is used.
    /// @return Status::Ok, Status::InvalidImageParameter, Status::InvalidPredictorParameter,
    ///         Status::InvalidEncodingParameter or Status::InsufficientMemory.
    [[nodiscard]] Status init(const ImageParams &image, const FidelityParams &fidelity,
                              const EncodingParams &encoding,
                              ArrayView<SampleAdaptiveBandState> state) noexcept {
        return model_.init(image, fidelity, encoding, state);
    }

    /// Encodes the next element of the entropy coder input sequence. It writes at most Umax + D
    /// bits for a mapped index, and DA or DR bits for an error limit value.
    /// @req 5.4.3.2.1 5.4.3.2.4.1 5.4.3.2.4.2 5.4.3.2.4.3
    ///
    /// @param[in] symbol the element, in the order of the sequence: a band less than NZ, and for
    ///            a mapped index of a band its t = 0 before any other. Its value fits in D bits
    ///            (mapped index) or in DA or DR bits (error limit, only with periodic updating).
    /// @param[in,out] sink the compressed image.
    template <typename Sink> void encode(const Symbol &symbol, Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
        internal::assert_precondition(model_.ready());
        const unsigned dynamic_range = model_.dynamic_range();
        if (symbol.slot.kind != SlotKind::MappedIndex) {
            // the statistics are not touched by error limit values
            const unsigned width = model_.error_limit_width(symbol.slot.kind);
            internal::assert_precondition(symbol.value <= max_unsigned_of_width(width));
            sink.write_bits(symbol.value, width);
            return;
        }
        internal::assert_precondition(symbol.value <= max_unsigned_of_width(dynamic_range));
        const std::uint32_t z = symbol.slot.at.z;
        if (is_first_index_of_band(symbol.slot)) {
            sink.write_bits(symbol.value, dynamic_range); // uncoded
            model_.start_band(z);
            return;
        }
        const internal::Gpo2Codeword codeword = internal::gpo2_codeword(
            symbol.value, model_.parameter_of(z), model_.unary_limit(), dynamic_range);
        sink.write_bits(codeword.unary_value, codeword.unary_length);
        sink.write_bits(codeword.binary_value, codeword.binary_length);
        model_.update(z, symbol.value);
    }

    /// Ends the body. Nothing is pending after the last codeword, so nothing is written; the fill
    /// bits that follow (5.4.3.2.4.4) are added by append_fill_bits of pipeline.hpp.
    ///
    /// @param[in,out] sink the compressed image.
    template <typename Sink> static void finish([[maybe_unused]] Sink &sink) noexcept {
        static_assert(is_bit_sink<Sink>::value, "see entropy_interface.hpp");
    }

  private:
    internal::SampleAdaptiveModel model_;
};

/// The sample-adaptive entropy decoder: a forward entropy decoder of entropy_interface.hpp. It
/// takes any input: whatever the source holds, each call consumes at most Umax + D bits and
/// returns. @req 5.4.3.2
class SampleAdaptiveDecoder {
  public:
    /// Must return Status::Ok before the first value is decoded. It can be called again to start
    /// another compressed image.
    ///
    /// @param[in] image image parameters, with any values.
    /// @param[in] fidelity fidelity settings, with any values.
    /// @param[in] encoding encoder parameters, with any values; only order and sample_adaptive are
    ///            read. A table of accumulator initialization values must stay valid and
    ///            unchanged while the decoder is used.
    /// @param[in] state memory for the statistics, at least
    ///            sample_adaptive_state_count(image, encoding.order) elements, with any contents;
    ///            it must stay valid while the decoder is used.
    /// @return Status::Ok, Status::InvalidImageParameter, Status::InvalidPredictorParameter,
    ///         Status::InvalidEncodingParameter or Status::InsufficientMemory.
    [[nodiscard]] Status init(const ImageParams &image, const FidelityParams &fidelity,
                              const EncodingParams &encoding,
                              ArrayView<SampleAdaptiveBandState> state) noexcept {
        return model_.init(image, fidelity, encoding, state);
    }

    /// Decodes the value of the next element of the entropy coder input sequence.
    /// @req 5.4.3.2.1 5.4.3.2.4.1 5.4.3.2.4.2 5.4.3.2.4.3
    ///
    /// @param[in] slot the place of the element, in the order of the sequence (as for the
    ///            symbols of SampleAdaptiveEncoder::encode).
    /// @param[in,out] source the compressed image. Whether it ran out is for the caller to check
    ///                with source.overrun(), before it looks at the status.
    /// @param[out] value the value, which fits in D, DA or DR bits; 0 when the data is refused.
    /// @return Status::Ok, or Status::InvalidCodedData for bits that the encoder never writes at
    ///         this place. After an error the decoder must not be used again before a new init.
    template <typename Source>
    [[nodiscard]] Status decode(const Slot &slot, Source &source, std::uint32_t &value) noexcept {
        static_assert(is_bit_source<Source>::value, "see entropy_interface.hpp");
        internal::assert_precondition(model_.ready());
        const unsigned dynamic_range = model_.dynamic_range();
        if (slot.kind != SlotKind::MappedIndex) {
            const unsigned width = model_.error_limit_width(slot.kind);
            value = source.peek_bits(width);
            source.skip_bits(width);
            return Status::Ok;
        }
        const std::uint32_t z = slot.at.z;
        if (is_first_index_of_band(slot)) {
            value = source.peek_bits(dynamic_range);
            source.skip_bits(dynamic_range);
            model_.start_band(z);
            return Status::Ok;
        }
        const Status status = internal::read_gpo2_codeword(
            source, model_.parameter_of(z), model_.unary_limit(), dynamic_range, value);
        if (status == Status::Ok) {
            model_.update(z, value);
        }
        return status;
    }

    /// After the last element. Nothing of the body follows the last codeword but the fill bits
    /// (5.4.3.2.4.4), which are not looked at here.
    ///
    /// @param[in,out] source the compressed image.
    /// @return Status::Ok.
    template <typename Source>
    [[nodiscard]] static Status finish([[maybe_unused]] Source &source) noexcept {
        static_assert(is_bit_source<Source>::value, "see entropy_interface.hpp");
        return Status::Ok;
    }

  private:
    internal::SampleAdaptiveModel model_;
};

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_SAMPLE_ADAPTIVE_CODER_HPP
