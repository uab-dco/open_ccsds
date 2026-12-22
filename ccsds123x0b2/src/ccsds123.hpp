// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CCSDS123_HPP
#define CCSDS123X0B2_CCSDS123_HPP

// The public interface of the library: CCSDS 123.0-B-2 compression and decompression of raw images
// in memory (C++23). All memory is the caller's; errors are values (std::expected).
//
// Compression:
//   1. fill a Parameters (image, predictor, encoding, header; the per-band tables that it points
//      to are the caller's);
//   2. compression_sizes() says how large the workspace, the output and, with periodic error limit
//      updating, the tables of limit values must be;
//   3. compress() writes the compressed image and returns its size.
//
// Decompression:
//   1. read_sizes() says how large the memory for the header tables must be;
//   2. read_parameters() reads the header into that memory;
//   3. raw_image_size() and decompression_sizes() say how large the output and the workspace must
//      be;
//   4. decompress() reconstructs the image.
//
// Information that the compressed image does not carry. A header may omit the weight
// initialization table (5.3.3.3.2.1), the weight exponent offset table (5.3.3.3.3.1), the damping
// table (5.3.3.5.2.1), the offset table (5.3.3.5.3.1) and the accumulator initialization table
// (5.3.4.2.2.1). The decompressor's caller supplies an omitted table: it puts the values into
// HeaderMemory::bands or HeaderMemory::accumulator_table and sets the matching member of
// HeaderMemory::supplied before read_parameters() and decompress(). A table that the header does
// carry replaces what the caller put there. Nothing else of the compressor's parameters is needed:
// the hybrid initial accumulator values (5.4.3.3.4.3) and the sample representative resolution of
// a header without the Sample Representative subpart do not change the reconstructed image.

#include <ccsds123x0b2/bit_stream_adapters.hpp>
#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/block_adaptive_coder.hpp>
#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/header_params.hpp>
#include <ccsds123x0b2/core/header_reader.hpp>
#include <ccsds123x0b2/core/header_writer.hpp>
#include <ccsds123x0b2/core/hybrid_decoder.hpp>
#include <ccsds123x0b2/core/hybrid_encoder.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/pipeline.hpp>
#include <ccsds123x0b2/core/predictor.hpp>
#include <ccsds123x0b2/core/predictor_memory.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/sample_adaptive_coder.hpp>
#include <ccsds123x0b2/core/sequence.hpp>
#include <ccsds123x0b2/core/status.hpp>
#include <ccsds123x0b2/raw_image.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace ccsds123 {

/// Why an operation of the library failed.
enum class Error : std::uint8_t {
    InvalidImageParameter,     ///< an image parameter is outside its range (section 3)
    InvalidPredictorParameter, ///< a predictor parameter is invalid (section 4)
    InvalidEncodingParameter,  ///< an encoder parameter is invalid (section 5)
    InvalidHeaderParameter,    ///< a header option or supplementary table is invalid (3.5, 5.3)
    MissingSideInformation,    ///< the header omits a table that the caller did not supply
    InsufficientMemory,        ///< an array given by the caller is too small
    /// The raw format cannot hold D bits, or the raw image is not exactly the size of the image.
    InvalidRawImage,
    InvalidSample, ///< an input sample is outside the dynamic range (3.3)
    /// A table of periodic error limit values has the wrong number of entries, or one of its
    /// values does not fit in DA or DR bits (4.8.2).
    InvalidErrorLimit,
    OutputOverflow, ///< the output buffer is too small for the compressed image
    /// The input is not a compressed image: no compressor writes it, or bytes follow its end.
    InvalidCodedData,
    TruncatedData, ///< the compressed image ends too early
};

/// Everything that a compressed image is made with. The default values of the members are those of
/// the core structures; the views point to memory of the caller (or, after decompression, of the
/// HeaderMemory).
struct Parameters {
    ImageParams image;
    PredictorParams predictor;
    EncodingParams encoding;
    HeaderParams header;
};

/// The periodic error limit values of the compressor (4.8.2.4), used only when
/// predictor.fidelity.periodic_update is set. Each table holds the values of one kind of limit in
/// the order of the compressed image (5.4.2.2.2): for update period 0, 1, ... one value (A* or
/// R*) with band-independent assignment, or NZ values (az or rz, increasing z) with band-dependent
/// assignment. The size of a table is exactly what compression_sizes() gives; it is 0 for a kind
/// that is not used.
struct PeriodicLimits {
    std::span<const std::uint16_t> absolute;
    std::span<const std::uint16_t> relative;
};

/// Where decompress() puts the periodic error limit values that the compressed image holds, in the
/// order of PeriodicLimits. A table may be left empty when its values are not wanted; else its
/// size is exactly what decompression_sizes() gives.
struct PeriodicLimitsOutput {
    std::span<std::uint16_t> absolute;
    std::span<std::uint16_t> relative;
};

/// Numbers of periodic error limit values of the whole image; both 0 without periodic updating.
struct LimitCounts {
    std::uint64_t absolute = 0;
    std::uint64_t relative = 0;
};

/// Numbers of elements of the arrays of a Workspace.
struct WorkspaceSizes {
    std::uint64_t representatives = 0;
    std::uint64_t central_differences = 0;
    std::uint64_t weights = 0;
    std::uint64_t error_limits = 0;
    std::uint64_t sample_adaptive_states = 0; ///< sample-adaptive coder only
    std::uint64_t hybrid_encoder_states = 0;  ///< hybrid compression only
    std::uint64_t hybrid_accumulators = 0;    ///< hybrid decompression only
    std::uint64_t hybrid_values = 0;          ///< hybrid decompression only
};

/// The working memory of compress() and decompress(), owned by the caller. Each array has at least
/// the number of elements of the matching member of WorkspaceSizes; the contents need no
/// initialization.
struct Workspace {
    std::span<Sample> representatives;
    std::span<Sample> central_differences;
    std::span<WeightVector> weights;
    std::span<ErrorLimitPair> error_limits;
    std::span<SampleAdaptiveBandState> sample_adaptive_states;
    std::span<HybridEncoderState> hybrid_encoder_states;
    /// After a successful hybrid decompression, element z holds the initial high-resolution
    /// accumulator value of band z that the compressor used.
    std::span<std::uint64_t> hybrid_accumulators;
    /// One entry per element of the entropy coder input sequence: the hybrid decoder reads the
    /// whole body backwards before the first sample can be reconstructed.
    std::span<std::uint32_t> hybrid_values;
};

/// What compress() needs.
struct CompressionSizes {
    WorkspaceSizes workspace;
    std::uint64_t compressed_bytes = 0; ///< an upper bound of the size of the compressed image
    LimitCounts limits;                 ///< the sizes of the tables of PeriodicLimits
};

/// What decompress() needs besides the raw image of raw_image_size() bytes.
struct DecompressionSizes {
    WorkspaceSizes workspace;
    LimitCounts limits; ///< the sizes of the tables of PeriodicLimitsOutput
};

namespace internal {

/// @param[in] status a status of the core other than Status::Ok, Status::UnsupportedByConfiguration
///            and Status::OutputOverflow.
/// @return the matching error.
[[nodiscard]] inline Error to_error(Status status) noexcept {
    assert_precondition(status != Status::Ok); // the callers handle it before
    assert_precondition(status != Status::UnsupportedByConfiguration); // every feature is built
    assert_precondition(status != Status::OutputOverflow);             // the core never gives it
    switch (status) {
    case Status::InvalidImageParameter:
        return Error::InvalidImageParameter;
    case Status::InvalidPredictorParameter:
        return Error::InvalidPredictorParameter;
    case Status::InvalidEncodingParameter:
        return Error::InvalidEncodingParameter;
    case Status::InvalidHeaderParameter:
        return Error::InvalidHeaderParameter;
    case Status::InsufficientMemory:
        return Error::InsufficientMemory;
    case Status::InvalidSample:
        return Error::InvalidSample;
    case Status::InvalidErrorLimit:
        return Error::InvalidErrorLimit;
    case Status::TruncatedData:
        return Error::TruncatedData;
    case Status::MissingSideInformation:
        return Error::MissingSideInformation;
    default: // Status::InvalidCodedData
        break;
    }
    return Error::InvalidCodedData;
}

/// Runs every validation function in the order that they require.
///
/// @param[in] parameters parameters with any values.
/// @param[in] compressing whether the values that only compression needs are validated too.
/// @return Status::Ok or the status of the first validation that fails.
[[nodiscard]] inline Status validate_parameters(const Parameters &parameters,
                                                bool compressing) noexcept {
    const ImageParams &image = parameters.image;
    Status status = validate_image_params(image);
    if (status == Status::Ok) {
        status = validate_predictor_params(image, parameters.predictor);
    }
    if (status == Status::Ok) {
        status = validate_encoding_params(image, parameters.predictor, parameters.encoding);
    }
    if (status == Status::Ok && compressing &&
        parameters.encoding.coder == EntropyCoderType::Hybrid) {
        status = validate_hybrid_initial_accumulators(image, parameters.encoding.hybrid);
    }
    if (status == Status::Ok) {
        status = validate_header_params(image, parameters.predictor, parameters.encoding,
                                        parameters.header);
    }
    return status;
}

/// @param[in] parameters valid parameters.
/// @return the numbers of periodic error limit values of the whole image.
[[nodiscard]] inline LimitCounts limit_counts(const Parameters &parameters) noexcept {
    const SequenceParams sequence =
        make_sequence_params(parameters.image, parameters.predictor, parameters.encoding);
    LimitCounts counts;
    if (sequence.periodic_update) {
        const std::uint64_t periods = update_period_count(sequence);
        counts.absolute = periods * absolute_limits_per_period(sequence);
        counts.relative = periods * relative_limits_per_period(sequence);
    }
    return counts;
}

/// The sizes that both directions need.
///
/// @param[in] parameters valid parameters.
/// @return the sizes of the predictor memories and of the sample-adaptive states.
[[nodiscard]] inline WorkspaceSizes shared_sizes(const Parameters &parameters) noexcept {
    const PredictorMemoryLayout layout = make_predictor_memory_layout(
        parameters.image, parameters.predictor.prediction_bands, parameters.encoding.order);
    WorkspaceSizes sizes;
    sizes.representatives = window_size(layout.representatives, layout.nx);
    sizes.central_differences = window_size(layout.central_differences, layout.nx);
    sizes.weights = layout.weight_count;
    sizes.error_limits = layout.error_limit_count;
    if (parameters.encoding.coder == EntropyCoderType::SampleAdaptive) {
        sizes.sample_adaptive_states =
            sample_adaptive_state_count(parameters.image, parameters.encoding.order);
    }
    return sizes;
}

/// @param[in] workspace the arrays of the caller.
/// @param[in] sizes the sizes needed.
/// @return whether every array is large enough.
[[nodiscard]] inline bool workspace_suffices(const Workspace &workspace,
                                             const WorkspaceSizes &sizes) noexcept {
    return workspace.representatives.size() >= sizes.representatives &&
           workspace.central_differences.size() >= sizes.central_differences &&
           workspace.weights.size() >= sizes.weights &&
           workspace.error_limits.size() >= sizes.error_limits &&
           workspace.sample_adaptive_states.size() >= sizes.sample_adaptive_states &&
           workspace.hybrid_encoder_states.size() >= sizes.hybrid_encoder_states &&
           workspace.hybrid_accumulators.size() >= sizes.hybrid_accumulators &&
           workspace.hybrid_values.size() >= sizes.hybrid_values;
}

/// @param[in] span an array of the caller.
/// @return the same array as a view of the core.
template <typename T> [[nodiscard]] ArrayView<T> view_of(std::span<T> span) noexcept {
    return ArrayView<T>(span.data(), span.size());
}

/// @param[in] workspace the arrays of the caller.
/// @return the memories of the predictor.
[[nodiscard]] inline PredictorMemory predictor_memory(const Workspace &workspace) noexcept {
    PredictorMemory memory;
    memory.representatives = view_of(workspace.representatives);
    memory.central_differences = view_of(workspace.central_differences);
    memory.weights = view_of(workspace.weights);
    memory.error_limits = view_of(workspace.error_limits);
    return memory;
}

/// An upper bound of the bits of the body, without the fill bits.
///
/// @param[in] parameters valid parameters.
/// @return the bound, below 2^56.
[[nodiscard]] inline std::uint64_t max_body_bits(const Parameters &parameters) noexcept {
    const ImageParams &image = parameters.image;
    const EncodingParams &encoding = parameters.encoding;
    const std::uint64_t length =
        sequence_length(make_sequence_params(image, parameters.predictor, encoding));
    const std::uint64_t depth = image.dynamic_range;
    if (encoding.coder == EntropyCoderType::SampleAdaptive) {
        // A codeword takes at most Umax + D bits (5.4.3.2.2.2); an error limit value fewer
        // than D (4.8.2.2).
        return length * (encoding.sample_adaptive.unary_length_limit + depth);
    }
    if (encoding.coder == EntropyCoderType::Hybrid) {
        // Per element at most the rescaling bit, one codeword of at most Umax + D bits and one
        // output codeword of a low-entropy code; then the tail (5.4.3.3.5).
        const std::uint64_t element =
            1U + encoding.hybrid.unary_length_limit + depth + kLongestOutputCodeword;
        const std::uint64_t accumulator = 2U + depth + encoding.hybrid.rescaling_counter_size;
        return length * element + std::uint64_t{kLowEntropyCodeCount} * kLongestFlushWord +
               image.nz * accumulator + 1U;
    }
    // A coded data set is never longer than the one without compression: an identifier of at most
    // 6 bits and J samples (CCSDS 121.0-B-2, 3.6.1 and 5.1).
    const std::uint64_t block = encoding.block_adaptive.block_size;
    return ((length + block - 1U) / block) * (6U + block * depth);
}

/// @param[in] bits a length in bits.
/// @param[in] output_word_size B in bytes.
/// @return the length in bytes of the smallest whole number of output words that holds them.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): bits, then the word, as in the text
[[nodiscard]] inline std::uint64_t whole_words_in_bytes(std::uint64_t bits,
                                                        unsigned output_word_size) noexcept {
    const std::uint64_t word_bits = std::uint64_t{8U} * output_word_size;
    return ((bits + word_bits - 1U) / word_bits) * output_word_size;
}

/// The periodic error limit values of the caller as the limit source of the compression pipeline.
class LimitTables {
  public:
    /// @param[in] sequence the sequence parameters.
    /// @param[in] limits tables of the sizes that limit_counts() gives.
    LimitTables(const SequenceParams &sequence, const PeriodicLimits &limits) noexcept
        : limits_(limits), per_period_absolute_(absolute_limits_per_period(sequence)),
          per_period_relative_(relative_limits_per_period(sequence)),
          period_exponent_(sequence.update_period_exponent) {}

    /// @param[in] slot an error limit slot of the sequence.
    /// @return its value.
    [[nodiscard]] std::uint32_t read(const Slot &slot) const noexcept {
        const bool is_absolute = slot.kind == SlotKind::AbsoluteErrorLimit;
        const std::uint64_t period = slot.at.y >> period_exponent_;
        const std::uint64_t index =
            period * (is_absolute ? per_period_absolute_ : per_period_relative_) + slot.at.z;
        const std::span<const std::uint16_t> table =
            is_absolute ? limits_.absolute : limits_.relative;
        return table[static_cast<std::size_t>(index)];
    }

  private:
    PeriodicLimits limits_;
    std::uint64_t per_period_absolute_;
    std::uint64_t per_period_relative_;
    unsigned period_exponent_;
};

/// The predictor, with the periodic error limit values that pass through it written to the
/// caller's tables. They arrive in the order of those tables (5.4.2.2.2).
class LimitRecorder {
  public:
    /// @param[in,out] predictor an initialized predictor; it must outlive this object.
    /// @param[out] output tables that are empty or hold one entry for every value of their kind.
    LimitRecorder(Predictor<> &predictor, const PeriodicLimitsOutput &output) noexcept
        : predictor_(predictor), output_(output) {}

    /// As Predictor::decompress.
    ///
    /// @param[in] at coordinates of the sample.
    /// @param[in] mapped_index delta_z(t).
    /// @param[out] values what the predictor computed.
    /// @return the status of the predictor.
    [[nodiscard]] Status decompress(const Position &at, std::uint32_t mapped_index,
                                    SampleValues &values) noexcept {
        return predictor_.decompress(at, mapped_index, values);
    }

    /// As Predictor::set_error_limit, and records a value that is accepted.
    ///
    /// @param[in] kind the kind of limit.
    /// @param[in] z the band, or 0.
    /// @param[in] value the value.
    /// @return the status of the predictor.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the signature of the predictor
    [[nodiscard]] Status set_error_limit(SlotKind kind, std::uint32_t z,
                                         std::uint32_t value) noexcept {
        const Status status = predictor_.set_error_limit(kind, z, value);
        const bool is_absolute = kind == SlotKind::AbsoluteErrorLimit;
        const std::span<std::uint16_t> table = is_absolute ? output_.absolute : output_.relative;
        if (status == Status::Ok && !table.empty()) {
            std::size_t &next = is_absolute ? next_absolute_ : next_relative_;
            table[next] = static_cast<std::uint16_t>(value);
            ++next;
        }
        return status;
    }

  private:
    Predictor<> &predictor_;
    PeriodicLimitsOutput output_;
    std::size_t next_absolute_ = 0;
    std::size_t next_relative_ = 0;
};

/// Compresses the body with the entropy coder that the parameters name.
///
/// @param[in] parameters valid parameters.
/// @param[in] workspace arrays of sufficient size.
/// @param[in,out] predictor an initialized predictor.
/// @param[in] image the input samples.
/// @param[in] limits the periodic error limit values.
/// @param[in,out] sink the compressed image, after its header.
/// @return the status of the first part that failed, or Status::Ok.
[[nodiscard]] inline Status encode_body(const Parameters &parameters, const Workspace &workspace,
                                        Predictor<> &predictor, const RawImageSource &image,
                                        const LimitTables &limits, PackerSink &sink) noexcept {
    const EncodingParams &encoding = parameters.encoding;
    const FidelityParams &fidelity = parameters.predictor.fidelity;
    SequenceCursor cursor(make_sequence_params(parameters.image, parameters.predictor, encoding));
    if (encoding.coder == EntropyCoderType::SampleAdaptive) {
        SampleAdaptiveEncoder encoder;
        const Status started = encoder.init(parameters.image, fidelity, encoding,
                                            view_of(workspace.sample_adaptive_states));
        assert_precondition(started == Status::Ok); // valid parameters, arrays that suffice
        return compress_body(predictor, cursor, image, limits, encoder, sink);
    }
    if (encoding.coder == EntropyCoderType::Hybrid) {
        HybridEncoder encoder;
        const Status started = encoder.init(parameters.image, fidelity, encoding,
                                            view_of(workspace.hybrid_encoder_states));
        assert_precondition(started == Status::Ok); // valid parameters, arrays that suffice
        return compress_body(predictor, cursor, image, limits, encoder, sink);
    }
    BlockAdaptiveEncoder encoder;
    const Status started = encoder.init(parameters.image, encoding);
    assert_precondition(started == Status::Ok); // valid parameters
    return compress_body(predictor, cursor, image, limits, encoder, sink);
}

/// Checks what follows the body of the forward coders: the fill bits up to the next output word
/// boundary, all zeros (5.4.3.2.4.4, 5.4.3.4.3.2), and then the end of the compressed image.
///
/// @param[in,out] source the compressed image, after the last bit of the body.
/// @param[in] size the number of bytes of the input.
/// @param[in] output_word_size B in bytes.
/// @return Status::Ok, Status::TruncatedData when fill bytes are missing, or
///         Status::InvalidCodedData for a fill bit that is not zero or bytes after the end.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): bytes of the input, then the word
[[nodiscard]] inline Status check_end_of_image(UnpackerSource &source, std::uint64_t size,
                                               unsigned output_word_size) noexcept {
    const std::uint64_t used = source.bit_count();
    const std::uint64_t bytes = whole_words_in_bytes(used, output_word_size);
    if (size < bytes) {
        return Status::TruncatedData;
    }
    if (size > bytes) {
        return Status::InvalidCodedData;
    }
    auto fill = static_cast<unsigned>(8U * bytes - used); // below 64
    std::uint32_t seen = 0;
    while (fill > 0U) { // at most two turns
        const unsigned count = fill < 32U ? fill : 32U;
        seen |= source.peek_bits(count);
        source.skip_bits(count);
        fill -= count;
    }
    return seen == 0U ? Status::Ok : Status::InvalidCodedData;
}

/// Decompresses the body of a hybrid-coded image, which is read from its end (5.4.3.3.1).
///
/// @param[in] parameters the parameters of the header.
/// @param[in] workspace arrays of sufficient size.
/// @param[in] body the bytes after the header.
/// @param[in,out] predictor the predictor, with the periodic limit recorder.
/// @param[in,out] image the output samples.
/// @return the status of the first part that failed, or Status::Ok.
[[nodiscard]] inline Status decode_hybrid_body(const Parameters &parameters,
                                               const Workspace &workspace,
                                               std::span<const std::uint8_t> body,
                                               LimitRecorder &predictor,
                                               RawImageSink &image) noexcept {
    HybridDecoder decoder;
    const Status started =
        decoder.init(parameters.image, parameters.predictor.fidelity, parameters.encoding,
                     view_of(workspace.hybrid_accumulators));
    assert_precondition(started == Status::Ok); // valid parameters, arrays that suffice
    SequenceCursor cursor(
        make_sequence_params(parameters.image, parameters.predictor, parameters.encoding));
    UnpackerBackwardSource source(body);
    const Status status =
        decode_body_backward(cursor, decoder, source, view_of(workspace.hybrid_values));
    if (status != Status::Ok) {
        return status;
    }
    if (source.bits_before_position() != 0U) {
        return Status::InvalidCodedData; // something between the header and the first codeword
    }
    const ArrayView<const std::uint32_t> values(workspace.hybrid_values.data(),
                                                workspace.hybrid_values.size());
    return reconstruct_body(predictor, cursor, values, image);
}

/// Decompresses the body of a compressed image, whatever its coder, and checks its end.
///
/// @param[in] parameters the parameters of the header.
/// @param[in] workspace arrays of sufficient size.
/// @param[in] compressed the whole compressed image.
/// @param[in,out] source the compressed image, positioned at the first bit of the body.
/// @param[in,out] predictor the predictor, with the periodic limit recorder.
/// @param[in,out] image the output samples.
/// @return the status of the first part that failed, or Status::Ok.
[[nodiscard]] inline Status decode_body(const Parameters &parameters, const Workspace &workspace,
                                        std::span<const std::uint8_t> compressed,
                                        UnpackerSource &source, LimitRecorder &predictor,
                                        RawImageSink &image) noexcept {
    const EncodingParams &encoding = parameters.encoding;
    if (encoding.coder == EntropyCoderType::Hybrid) {
        if (compressed.size() % encoding.output_word_size != 0U) { // 5.4.3.3.5.4.5
            return Status::InvalidCodedData;
        }
        // The header is a whole number of bytes (5.3.1.1).
        const auto header_bytes = static_cast<std::size_t>(source.bit_count() / 8U);
        return decode_hybrid_body(parameters, workspace, compressed.subspan(header_bytes),
                                  predictor, image);
    }
    const SequenceParams sequence =
        make_sequence_params(parameters.image, parameters.predictor, encoding);
    SequenceCursor cursor(sequence);
    Status status = Status::Ok;
    if (encoding.coder == EntropyCoderType::SampleAdaptive) {
        SampleAdaptiveDecoder decoder;
        const Status started = decoder.init(parameters.image, parameters.predictor.fidelity,
                                            encoding, view_of(workspace.sample_adaptive_states));
        assert_precondition(started == Status::Ok); // valid parameters, arrays that suffice
        status = decompress_body(predictor, cursor, decoder, source, image);
    } else {
        BlockAdaptiveDecoder decoder;
        const Status started = decoder.init(parameters.image, encoding, sequence_length(sequence));
        assert_precondition(started == Status::Ok); // valid parameters
        status = decompress_body(predictor, cursor, decoder, source, image);
    }
    return status != Status::Ok
               ? status
               : check_end_of_image(source, compressed.size(), encoding.output_word_size);
}

/// @param[in] parameters valid parameters.
/// @return the sizes that decompression needs.
[[nodiscard]] inline DecompressionSizes sizes_to_decompress(const Parameters &parameters) noexcept {
    DecompressionSizes sizes;
    sizes.workspace = shared_sizes(parameters);
    if (parameters.encoding.coder == EntropyCoderType::Hybrid) {
        sizes.workspace.hybrid_accumulators = parameters.image.nz;
        sizes.workspace.hybrid_values = sequence_length(
            make_sequence_params(parameters.image, parameters.predictor, parameters.encoding));
    }
    sizes.limits = limit_counts(parameters);
    return sizes;
}

} // namespace internal

/// Validates the parameters for compression and says how much memory compression needs.
///
/// @param[in] parameters parameters with any values. The views they hold must be readable.
/// @return the sizes; or Error::InvalidImageParameter, InvalidPredictorParameter,
///         InvalidEncodingParameter (also for hybrid initial accumulator values that are missing
///         or out of range) or InvalidHeaderParameter.
[[nodiscard]] inline std::expected<CompressionSizes, Error>
compression_sizes(const Parameters &parameters) noexcept {
    const Status status = internal::validate_parameters(parameters, true);
    if (status != Status::Ok) {
        return std::unexpected(internal::to_error(status));
    }
    CompressionSizes sizes;
    sizes.workspace = internal::shared_sizes(parameters);
    if (parameters.encoding.coder == EntropyCoderType::Hybrid) {
        sizes.workspace.hybrid_encoder_states = parameters.image.nz;
    }
    sizes.limits = internal::limit_counts(parameters);
    PackerSink counter({});
    write_header(parameters.image, parameters.predictor, parameters.encoding, parameters.header,
                 counter);
    sizes.compressed_bytes =
        internal::whole_words_in_bytes(counter.bit_count() + internal::max_body_bits(parameters),
                                       parameters.encoding.output_word_size);
    return sizes;
}

/// Compresses a raw image. @req 5.2.1
///
/// @param[in] parameters the parameters, as for compression_sizes().
/// @param[in] raw the raw image: exactly raw_image_size() bytes, every sample inside
///            [smin, smax].
/// @param[in] format how raw stores the samples.
/// @param[in] workspace working memory of at least the sizes of compression_sizes().
/// @param[out] compressed receives the compressed image; its first bytes, as many as the result
///             says, are meaningful after success. compression_sizes() gives a size that always
///             suffices.
/// @param[in] limits the periodic error limit values; empty without periodic updating.
/// @return the size of the compressed image in bytes, a multiple of B; or an error of
///         compression_sizes(), Error::InvalidRawImage, InvalidErrorLimit, InsufficientMemory
///         (workspace), InvalidSample or OutputOverflow.
[[nodiscard]] inline std::expected<std::size_t, Error>
compress(const Parameters &parameters, std::span<const std::uint8_t> raw, const RawFormat &format,
         const Workspace &workspace, std::span<std::uint8_t> compressed,
         const PeriodicLimits &limits = {}) noexcept {
    const std::expected<CompressionSizes, Error> sizes = compression_sizes(parameters);
    if (!sizes.has_value()) {
        return std::unexpected(sizes.error());
    }
    if (!is_valid_raw_format(parameters.image, format) ||
        raw.size() != raw_image_size(parameters.image, format)) {
        return std::unexpected(Error::InvalidRawImage);
    }
    if (limits.absolute.size() != (*sizes).limits.absolute ||
        limits.relative.size() != (*sizes).limits.relative) {
        return std::unexpected(Error::InvalidErrorLimit);
    }
    if (!internal::workspace_suffices(workspace, (*sizes).workspace)) {
        return std::unexpected(Error::InsufficientMemory);
    }
    PackerSink sink(compressed);
    write_header(parameters.image, parameters.predictor, parameters.encoding, parameters.header,
                 sink);
    Predictor<> predictor;
    const Status started =
        predictor.init(parameters.image, parameters.predictor, parameters.encoding.order,
                       internal::predictor_memory(workspace));
    internal::assert_precondition(started == Status::Ok); // validated above, as the workspace
    const internal::RawImageSource image(parameters.image, format, raw);
    const internal::LimitTables tables(
        make_sequence_params(parameters.image, parameters.predictor, parameters.encoding), limits);
    const Status status =
        internal::encode_body(parameters, workspace, predictor, image, tables, sink);
    if (status != Status::Ok) {
        return std::unexpected(internal::to_error(status));
    }
    append_fill_bits(sink, parameters.encoding.output_word_size);
    sink.finish();
    if (sink.overflowed()) {
        return std::unexpected(Error::OutputOverflow);
    }
    return static_cast<std::size_t>(sink.bit_count() / 8U);
}

/// Reads as much of a compressed image as is needed to say how large the memory of the header
/// tables must be (see HeaderMemory). @req 5.3.2
///
/// @param[in] compressed a compressed image, or any bytes.
/// @return the image dimensions, the number of supplementary information tables and the number of
///         their elements; or Error::InvalidCodedData or TruncatedData.
[[nodiscard]] inline std::expected<HeaderSizes, Error>
read_sizes(std::span<const std::uint8_t> compressed) noexcept {
    UnpackerSource source(compressed);
    HeaderSizes sizes;
    const Status status = read_header_sizes(source, sizes);
    if (status != Status::Ok) {
        return std::unexpected(internal::to_error(status));
    }
    return sizes;
}

/// Reads the header of a compressed image. @req 5.3
///
/// @param[in] compressed a compressed image, or any bytes.
/// @param[in] memory arrays of at least the sizes that read_sizes() asks for (bands: NZ; the
///            accumulator table: NZ; tables: the table count; table_elements: the element
///            count), with the side information in them that memory.supplied declares.
/// @param[out] parameters on success, the parameters of the image, whose views refer to memory.
///             With Error::MissingSideInformation it holds what the header says, which tells
///             which tables are needed. Not meaningful after another error.
/// @return nothing; or Error::TruncatedData, InvalidCodedData, InsufficientMemory,
///         MissingSideInformation, or InvalidPredictorParameter or InvalidEncodingParameter for
///         side information that does not suit the header.
[[nodiscard]] inline std::expected<void, Error>
read_parameters(std::span<const std::uint8_t> compressed, const HeaderMemory &memory,
                Parameters &parameters) noexcept {
    parameters = Parameters{};
    UnpackerSource source(compressed);
    const Status status = read_header(source, memory, parameters.image, parameters.predictor,
                                      parameters.encoding, parameters.header);
    if (status != Status::Ok) {
        return std::unexpected(internal::to_error(status));
    }
    return {};
}

/// Says how much memory the decompression of an image needs.
///
/// @param[in] parameters parameters, as read_parameters() returns them.
/// @return the sizes; or the error of a parameter that is invalid.
[[nodiscard]] inline std::expected<DecompressionSizes, Error>
decompression_sizes(const Parameters &parameters) noexcept {
    const Status status = internal::validate_parameters(parameters, false);
    if (status != Status::Ok) {
        return std::unexpected(internal::to_error(status));
    }
    return internal::sizes_to_decompress(parameters);
}

/// Decompresses a compressed image into a raw image.
///
/// @param[in] compressed exactly one compressed image: its size is known to the caller, because
///            the hybrid coder is decoded from its end (5.4.3.3.1).
/// @param[in] header_memory the memory of the header tables with the side information, as for
///            read_parameters().
/// @param[in] format how to store the samples; the dynamic range that it must hold is that of
///            the header.
/// @param[in] workspace working memory of at least the sizes of decompression_sizes().
/// @param[out] raw the raw image: exactly raw_image_size() bytes. After an error its contents
///             are not meaningful.
/// @param[out] limits optionally, the periodic error limit values of the image.
/// @return the parameters of the image, whose views refer to header_memory; or an error of
///         read_parameters(), Error::InvalidRawImage, InsufficientMemory (workspace),
///         InvalidErrorLimit (the size of a table of limits), TruncatedData or InvalidCodedData.
[[nodiscard]] inline std::expected<Parameters, Error>
decompress(std::span<const std::uint8_t> compressed, const HeaderMemory &header_memory,
           const RawFormat &format, const Workspace &workspace, std::span<std::uint8_t> raw,
           const PeriodicLimitsOutput &limits = {}) noexcept {
    Parameters parameters;
    UnpackerSource source(compressed);
    Status status = read_header(source, header_memory, parameters.image, parameters.predictor,
                                parameters.encoding, parameters.header);
    if (status != Status::Ok) {
        return std::unexpected(internal::to_error(status));
    }
    // read_header() gives only parameters that pass the validation of decompression_sizes().
    internal::assert_precondition(internal::validate_parameters(parameters, false) == Status::Ok);
    const DecompressionSizes sizes = internal::sizes_to_decompress(parameters);
    if (!is_valid_raw_format(parameters.image, format) ||
        raw.size() != raw_image_size(parameters.image, format)) {
        return std::unexpected(Error::InvalidRawImage);
    }
    if ((!limits.absolute.empty() && limits.absolute.size() != sizes.limits.absolute) ||
        (!limits.relative.empty() && limits.relative.size() != sizes.limits.relative)) {
        return std::unexpected(Error::InvalidErrorLimit);
    }
    if (!internal::workspace_suffices(workspace, sizes.workspace)) {
        return std::unexpected(Error::InsufficientMemory);
    }
    Predictor<> predictor;
    const Status started =
        predictor.init(parameters.image, parameters.predictor, parameters.encoding.order,
                       internal::predictor_memory(workspace));
    internal::assert_precondition(started == Status::Ok); // as in compress()
    internal::LimitRecorder recorder(predictor, limits);
    internal::RawImageSink image(parameters.image, format, raw);
    status = internal::decode_body(parameters, workspace, compressed, source, recorder, image);
    if (status == Status::InvalidErrorLimit) {
        // A decoded value that does not fit in DA or DR bits: the data, not the caller, is wrong.
        return std::unexpected(Error::InvalidCodedData);
    }
    if (status != Status::Ok) {
        return std::unexpected(internal::to_error(status));
    }
    return parameters;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CCSDS123_HPP
