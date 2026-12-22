// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_HEADER_WRITER_HPP
#define CCSDS123X0B2_CORE_HEADER_WRITER_HPP

// Hardware-ready core (C++17). Writes the header of a compressed image (5.3) to a bit sink
// (core/entropy_interface.hpp). The functions follow the clauses of 5.3 in the order of the
// header, and each writes its fields in the order and with the widths of its table.

#include <ccsds123x0b2/core/contracts.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/entropy_interface.hpp>
#include <ccsds123x0b2/core/header_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds123 {

namespace internal {

/// "value encoded mod 2^width": the field that holds an unsigned integer modulo 2^width.
///
/// @param[in] value any number.
/// @param[in] width the width of the field in bits, 1 to 32.
/// @return value mod 2^width.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] inline std::uint32_t modular_field(std::uint32_t value, unsigned width) noexcept {
    return value & max_unsigned_of_width(width);
}

/// The field that holds a signed integer in two's complement.
///
/// @param[in] value a width-bit signed integer.
/// @param[in] width the width of the field in bits, 1 to 32.
/// @return the width-bit two's complement of value, right aligned.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] inline std::uint32_t signed_field(std::int32_t value, unsigned width) noexcept {
    // The conversion to unsigned is reduction modulo 2^32.
    return modular_field(static_cast<std::uint32_t>(value), width);
}

/// @param[in] value a flag.
/// @return the 1-bit field: 1 when the flag is set.
[[nodiscard]] inline std::uint32_t flag_field(bool value) noexcept { return value ? 1U : 0U; }

/// Fill bits up to the next byte boundary, all zeros. @req 5.3.1.2
///
/// @param[in,out] sink the sink; the header started at a multiple of 8 of its bit count.
template <typename Sink> void write_header_fill_bits(Sink &sink) noexcept {
    const auto used = static_cast<unsigned>(sink.bit_count() % 8U);
    if (used != 0U) {
        sink.write_bits(0U, 8U - used);
    }
}

/// The Essential subpart, 12 bytes. @req 5.3.2.2 (table 5-3)
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters.
/// @param[in] encoding valid encoder parameters.
/// @param[in] header valid header parameters.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_essential_subpart(const ImageParams &image, const PredictorParams &predictor,
                             const EncodingParams &encoding, const HeaderParams &header,
                             Sink &sink) noexcept {
    const bool band_interleaved = encoding.order == SampleOrder::BandInterleaved;
    sink.write_bits(header.user_defined_data, 8U);
    sink.write_bits(modular_field(image.nx, 16U), 16U);              // X Size
    sink.write_bits(modular_field(image.ny, 16U), 16U);              // Y Size
    sink.write_bits(modular_field(image.nz, 16U), 16U);              // Z Size
    sink.write_bits(flag_field(image.signed_samples), 1U);           // Sample Type
    sink.write_bits(0U, 1U);                                         // Reserved
    sink.write_bits(flag_field(image.dynamic_range > 16U), 1U);      // Large D Flag
    sink.write_bits(modular_field(image.dynamic_range, 4U), 4U);     // Dynamic Range
    sink.write_bits(static_cast<std::uint32_t>(encoding.order), 1U); // Encoding Order
    sink.write_bits(                                                 // Interleaving Depth
        band_interleaved ? modular_field(encoding.interleaving_depth, 16U) : 0U, 16U);
    sink.write_bits(0U, 2U);                                           // Reserved
    sink.write_bits(modular_field(encoding.output_word_size, 3U), 3U); // Output Word Size
    sink.write_bits(static_cast<std::uint32_t>(encoding.coder), 2U);   // Entropy Coder Type
    sink.write_bits(0U, 1U);                                           // Reserved
    // Quantizer Fidelity Control Method
    sink.write_bits(static_cast<std::uint32_t>(predictor.fidelity.method), 2U);
    sink.write_bits(0U, 2U); // Reserved
    // Supplementary Information Table Count, tau
    sink.write_bits(static_cast<std::uint32_t>(header.supplementary_tables.size()), 4U);
}

/// One supplementary information table: its description and its Table Data subblock.
/// @req 5.3.2.3.1.2 (table 5-4) 5.3.2.3.2.1 5.3.2.3.2.2 5.3.2.3.2.3
///
/// @param[in] table a valid table.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_supplementary_table(const SupplementaryTable &table, Sink &sink) noexcept {
    sink.write_bits(static_cast<std::uint32_t>(table.type), 2U);      // Table Type
    sink.write_bits(0U, 2U);                                          // Reserved
    sink.write_bits(table.purpose, 4U);                               // Table Purpose
    sink.write_bits(0U, 1U);                                          // Reserved
    sink.write_bits(static_cast<std::uint32_t>(table.structure), 2U); // Table Structure
    sink.write_bits(0U, 1U);                                          // Reserved
    sink.write_bits(table.user_defined_data, 4U);

    if (table.type == TableType::Float) {
        sink.write_bits(table.significand_bit_depth, 5U);                 // DF
        sink.write_bits(modular_field(table.exponent_bit_depth, 3U), 3U); // DE
        sink.write_bits(table.exponent_bias, table.exponent_bit_depth);   // beta
    } else {
        sink.write_bits(modular_field(table.bit_depth, 5U), 5U); // DI
    }
    // The elements are held in header order and as their header bit patterns (header_params.hpp),
    // which covers the loop nests of 5.3.2.3.2.2 b) and 5.3.2.3.2.3 d).
    const unsigned width = supplementary_element_width(table);
    for (std::size_t i = 0; i < table.elements.size(); ++i) {
        sink.write_bits(table.elements[i], width);
    }
    write_header_fill_bits(sink);
}

/// The Image Metadata part. @req 5.3.2.1 (table 5-2) 5.3.2.3.1.1
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters.
/// @param[in] encoding valid encoder parameters.
/// @param[in] header valid header parameters.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_image_metadata(const ImageParams &image, const PredictorParams &predictor,
                          const EncodingParams &encoding, const HeaderParams &header,
                          Sink &sink) noexcept {
    write_essential_subpart(image, predictor, encoding, header, sink);
    for (std::size_t i = 0; i < header.supplementary_tables.size(); ++i) {
        write_supplementary_table(header.supplementary_tables[i], sink);
    }
}

/// The Primary subpart of the Predictor Metadata, 5 bytes. @req 5.3.3.2 (table 5-6)
///
/// @param[in] predictor valid predictor parameters.
/// @param[in] header valid header parameters.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_primary_subpart(const PredictorParams &predictor, const HeaderParams &header,
                           Sink &sink) noexcept {
    const bool custom = predictor.weight_init_method == WeightInitMethod::Custom;
    sink.write_bits(0U, 1U);                                             // Reserved
    sink.write_bits(flag_field(header.sample_representative_flag), 1U);  // Sample Repr. Flag
    sink.write_bits(predictor.prediction_bands, 4U);                     // P
    sink.write_bits(static_cast<std::uint32_t>(predictor.mode), 1U);     // Prediction Mode
    sink.write_bits(flag_field(header.weight_exponent_offset_flag), 1U); // WEO Flag
    sink.write_bits(static_cast<std::uint32_t>(predictor.local_sum_type), 2U);
    sink.write_bits(modular_field(predictor.register_size, 6U), 6U); // R
    sink.write_bits(predictor.weight_resolution - kMinWeightResolution, 4U);
    sink.write_bits(predictor.update_interval_log2 - kMinUpdateIntervalLog2, 4U);
    sink.write_bits(
        static_cast<std::uint32_t>(predictor.update_exponent_initial - kMinUpdateScalingExponent),
        4U);
    sink.write_bits(
        static_cast<std::uint32_t>(predictor.update_exponent_final - kMinUpdateScalingExponent),
        4U);
    sink.write_bits(flag_field(header.weight_exponent_offset_table_flag), 1U);
    sink.write_bits(static_cast<std::uint32_t>(predictor.weight_init_method), 1U);
    sink.write_bits(flag_field(header.weight_init_table_flag), 1U);
    sink.write_bits(custom ? predictor.weight_init_resolution : 0U, 5U); // Q
}

/// The Weight Initialization Table: the components of Lambda_z in the order of the weight vector
/// (4.6.2), each a Q-bit two's complement integer, then fill bits.
/// @req 5.3.3.3.2.2 5.3.3.3.2.3
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters with custom weight initialization.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_weight_init_table(const ImageParams &image, const PredictorParams &predictor,
                             Sink &sink) noexcept {
    const unsigned q = predictor.weight_init_resolution;
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        const BandParams &band = predictor.bands[z];
        if (predictor.mode == PredictionMode::Full) {
            for (unsigned j = 0; j < kDirectionalDifferences; ++j) {
                sink.write_bits(signed_field(band.directional_weight_init[j], q), q);
            }
        }
        const unsigned previous = previous_bands(predictor.prediction_bands, z);
        for (unsigned i = 0; i < previous; ++i) {
            sink.write_bits(signed_field(band.central_weight_init[i], q), q);
        }
    }
    write_header_fill_bits(sink);
}

/// Width of an element of the Weight Exponent Offset Table. @req 5.3.3.3.3.2
inline constexpr unsigned kWeightExponentOffsetWidth = 4U;

/// The Weight Exponent Offset Table: 4-bit two's complement integers, then fill bits.
/// @req 5.3.3.3.3.2 5.3.3.3.3.3
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_weight_exponent_offset_table(const ImageParams &image, const PredictorParams &predictor,
                                        Sink &sink) noexcept {
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        const BandParams &band = predictor.bands[z];
        if (predictor.mode == PredictionMode::Full) {
            sink.write_bits(signed_field(band.intra_band_offset, kWeightExponentOffsetWidth),
                            kWeightExponentOffsetWidth);
        }
        const unsigned previous = previous_bands(predictor.prediction_bands, z);
        for (unsigned i = 0; i < previous; ++i) {
            sink.write_bits(signed_field(band.inter_band_offset[i], kWeightExponentOffsetWidth),
                            kWeightExponentOffsetWidth);
        }
    }
    write_header_fill_bits(sink);
}

/// The Error Limit Update Period block, 1 byte. @req 5.3.3.4.2.2 (table 5-9)
///
/// @param[in] fidelity valid fidelity settings.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_update_period_block(const FidelityParams &fidelity, Sink &sink) noexcept {
    sink.write_bits(0U, 1U); // Reserved
    sink.write_bits(flag_field(fidelity.periodic_update), 1U);
    sink.write_bits(0U, 2U); // Reserved
    sink.write_bits(fidelity.periodic_update ? fidelity.update_period_exponent : 0U, 4U);
}

/// The first byte of the Absolute and of the Relative Error Limit block, whose structures are
/// the same. @req 5.3.3.4.3.1.2 (table 5-10) 5.3.3.4.4.1.2 (table 5-11)
///
/// @param[in] limits valid settings of that kind of error limit.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_error_limit_description(const ErrorLimitParams &limits, Sink &sink) noexcept {
    sink.write_bits(0U, 1U);                                            // Reserved
    sink.write_bits(static_cast<std::uint32_t>(limits.assignment), 1U); // Assignment Method
    sink.write_bits(0U, 2U);                                            // Reserved
    sink.write_bits(modular_field(limits.bit_depth, 4U), 4U);           // DA or DR
}

/// The Absolute Error Limit block. @req 5.3.3.4.3
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters that use absolute error limits.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_absolute_error_limit_block(const ImageParams &image, const PredictorParams &predictor,
                                      Sink &sink) noexcept {
    const ErrorLimitParams &limits = predictor.fidelity.absolute;
    write_error_limit_description(limits, sink);
    if (predictor.fidelity.periodic_update) {
        return; // no Values Subblock (5.3.3.4.3.2.1)
    }
    if (limits.assignment == ErrorLimitAssignment::BandIndependent) {
        sink.write_bits(limits.constant, limits.bit_depth); // A* (5.3.3.4.3.2.2)
    } else {
        for (std::uint32_t z = 0; z < image.nz; ++z) { // az (5.3.3.4.3.2.3)
            sink.write_bits(predictor.bands[z].absolute_error_limit, limits.bit_depth);
        }
    }
    write_header_fill_bits(sink);
}

/// The Relative Error Limit block. @req 5.3.3.4.4
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters that use relative error limits.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_relative_error_limit_block(const ImageParams &image, const PredictorParams &predictor,
                                      Sink &sink) noexcept {
    const ErrorLimitParams &limits = predictor.fidelity.relative;
    write_error_limit_description(limits, sink);
    if (predictor.fidelity.periodic_update) {
        return; // no Values Subblock (5.3.3.4.4.2.1)
    }
    if (limits.assignment == ErrorLimitAssignment::BandIndependent) {
        sink.write_bits(limits.constant, limits.bit_depth); // R* (5.3.3.4.4.2.2)
    } else {
        for (std::uint32_t z = 0; z < image.nz; ++z) { // rz (5.3.3.4.4.2.3)
            sink.write_bits(predictor.bands[z].relative_error_limit, limits.bit_depth);
        }
    }
    write_header_fill_bits(sink);
}

/// The Quantization subpart; the caller has established that it is present.
/// @req 5.3.3.4.1.2 (table 5-8) 5.3.3.4.2.1 5.3.3.4.3.1.1 5.3.3.4.4.1.1
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters, not lossless.
/// @param[in] order the sample encoding order.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_quantization_subpart(const ImageParams &image, const PredictorParams &predictor,
                                SampleOrder order, Sink &sink) noexcept {
    if (order != SampleOrder::BandSequential) {
        write_update_period_block(predictor.fidelity, sink);
    }
    if (uses_absolute_limits(predictor.fidelity.method)) {
        write_absolute_error_limit_block(image, predictor, sink);
    }
    if (uses_relative_limits(predictor.fidelity.method)) {
        write_relative_error_limit_block(image, predictor, sink);
    }
}

/// The Sample Representative subpart; the caller has established that it is present.
/// @req 5.3.3.5.1.2 (table 5-12) 5.3.3.5.2 5.3.3.5.3
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters with Theta > 0.
/// @param[in] header valid header parameters with the Sample Representative Flag set.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_sample_representative_subpart(const ImageParams &image, const PredictorParams &predictor,
                                         const HeaderParams &header, Sink &sink) noexcept {
    const unsigned theta = predictor.representative_resolution;
    const BandParams &first = predictor.bands[0]; // holds the fixed values
    sink.write_bits(0U, 5U);                      // Reserved
    sink.write_bits(theta, 3U);                   // Sample Representative Resolution
    sink.write_bits(0U, 1U);                      // Reserved
    sink.write_bits(flag_field(header.band_varying_damping_flag), 1U);
    sink.write_bits(flag_field(header.damping_table_flag), 1U);
    sink.write_bits(0U, 1U); // Reserved
    sink.write_bits(header.band_varying_damping_flag ? 0U : first.damping, 4U);
    sink.write_bits(0U, 1U); // Reserved
    sink.write_bits(flag_field(header.band_varying_offset_flag), 1U);
    sink.write_bits(flag_field(header.offset_table_flag), 1U);
    sink.write_bits(0U, 1U); // Reserved
    sink.write_bits(header.band_varying_offset_flag ? 0U : first.offset, 4U);
    if (header.damping_table_flag) { // Damping Table Subblock (5.3.3.5.2.2)
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            sink.write_bits(predictor.bands[z].damping, theta);
        }
        write_header_fill_bits(sink);
    }
    if (header.offset_table_flag) { // Offset Table Subblock (5.3.3.5.3.2)
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            sink.write_bits(predictor.bands[z].offset, theta);
        }
        write_header_fill_bits(sink);
    }
}

/// The Predictor Metadata part.
/// @req 5.3.3.1 (table 5-5) 5.3.3.3.1.1 5.3.3.3.1.2 (table 5-7) 5.3.3.4.1.1 5.3.3.5.1.1
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters.
/// @param[in] order the sample encoding order.
/// @param[in] header valid header parameters.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_predictor_metadata(const ImageParams &image, const PredictorParams &predictor,
                              SampleOrder order, const HeaderParams &header, Sink &sink) noexcept {
    write_primary_subpart(predictor, header, sink);
    if (header.weight_init_table_flag) {
        write_weight_init_table(image, predictor, sink);
    }
    if (header.weight_exponent_offset_table_flag) {
        write_weight_exponent_offset_table(image, predictor, sink);
    }
    if (predictor.fidelity.method != FidelityMethod::Lossless) {
        write_quantization_subpart(image, predictor, order, sink);
    }
    if (header.sample_representative_flag) {
        write_sample_representative_subpart(image, predictor, header, sink);
    }
}

/// The code of the Block Size field (table 5-15).
///
/// @param[in] block_size J: 8, 16, 32 or 64.
/// @return 0 to 3.
[[nodiscard]] inline std::uint32_t block_size_code(unsigned block_size) noexcept {
    std::uint32_t code = 0;
    for (std::uint32_t candidate = 1; candidate <= 3U; ++candidate) {
        if (block_size == 8U << candidate) {
            code = candidate;
        }
    }
    return code;
}

/// Width of an element of the Accumulator Initialization Table. @req 5.3.4.2.2.2
inline constexpr unsigned kAccumulatorInitWidth = 4U;
/// The Accumulator Initialization Constant field when K is not specified: all ones. @req 5.3.4.2.1
inline constexpr std::uint32_t kNoAccumulatorConstant = 15U;

/// The three fields that the metadata of the sample-adaptive and of the hybrid coder share.
/// @req 5.3.4.2.1 (table 5-13) 5.3.4.3 (table 5-14)
///
/// @param[in] unary_limit Umax.
/// @param[in] counter_size gamma*.
/// @param[in] count_exponent gamma0.
/// @param[in,out] sink the sink.
template <typename Sink>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of tables 5-13 and 5-14
void write_adaptive_coding_fields(unsigned unary_limit, unsigned counter_size,
                                  unsigned count_exponent, Sink &sink) noexcept {
    sink.write_bits(modular_field(unary_limit, 5U), 5U);          // Unary Length Limit
    sink.write_bits(counter_size - kMinRescalingCounterSize, 3U); // Rescaling Counter Size
    sink.write_bits(modular_field(count_exponent, 3U), 3U);       // Initial Count Exponent
}

/// The Entropy Coder Metadata of the sample-adaptive coder. @req 5.3.4.2
///
/// @param[in] image a valid image.
/// @param[in] params valid parameters of the coder.
/// @param[in] table_flag the Accumulator Initialization Table Flag.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_sample_adaptive_metadata(const ImageParams &image, const SampleAdaptiveParams &params,
                                    bool table_flag, Sink &sink) noexcept {
    write_adaptive_coding_fields(params.unary_length_limit, params.rescaling_counter_size,
                                 params.initial_count_exponent, sink);
    sink.write_bits(
        params.use_accumulator_constant ? params.accumulator_constant : kNoAccumulatorConstant, 4U);
    sink.write_bits(flag_field(table_flag), 1U);
    if (table_flag) { // Accumulator Initialization Table (5.3.4.2.2.2, 5.3.4.2.2.3)
        for (std::uint32_t z = 0; z < image.nz; ++z) {
            sink.write_bits(params.accumulator_table[z], kAccumulatorInitWidth);
        }
        write_header_fill_bits(sink);
    }
}

/// The Entropy Coder Metadata part. @req 5.3.4.1 5.3.4.2 5.3.4.3 (table 5-14) 5.3.4.4
/// (table 5-15)
///
/// @param[in] image a valid image.
/// @param[in] encoding valid encoder parameters.
/// @param[in] header valid header parameters.
/// @param[in,out] sink the sink.
template <typename Sink>
void write_entropy_coder_metadata(const ImageParams &image, const EncodingParams &encoding,
                                  const HeaderParams &header, Sink &sink) noexcept {
    if (encoding.coder == EntropyCoderType::SampleAdaptive) {
        write_sample_adaptive_metadata(image, encoding.sample_adaptive,
                                       header.accumulator_init_table_flag, sink);
    } else if (encoding.coder == EntropyCoderType::Hybrid) {
        const HybridParams &hybrid = encoding.hybrid;
        write_adaptive_coding_fields(hybrid.unary_length_limit, hybrid.rescaling_counter_size,
                                     hybrid.initial_count_exponent, sink);
        sink.write_bits(0U, 5U); // Reserved
    } else {
        const BlockAdaptiveParams &block = encoding.block_adaptive;
        sink.write_bits(0U, 1U); // Reserved
        sink.write_bits(block_size_code(block.block_size), 2U);
        sink.write_bits(flag_field(block.restricted_code_options), 1U);
        sink.write_bits(modular_field(block.reference_sample_interval, 12U), 12U); // r
    }
}

} // namespace internal

/// Writes the whole header of a compressed image. It is a whole number of bytes.
/// @req 5.3.1.1 (table 5-1) 5.3.1.2
///
/// The parameters must have passed validate_image_params, validate_predictor_params,
/// validate_encoding_params and validate_header_params; the function does not check them again.
/// The hybrid initial accumulators are not part of the header and are not used.
///
/// @param[in] image the image parameters.
/// @param[in] predictor the predictor parameters.
/// @param[in] encoding the encoder parameters.
/// @param[in] header the header content that is not a coding parameter.
/// @param[in,out] sink a bit sink whose bit count is a multiple of 8 (0 at the start of a
///                compressed image). Running out of room is remembered by the sink.
template <typename Sink>
void write_header(const ImageParams &image, const PredictorParams &predictor,
                  const EncodingParams &encoding, const HeaderParams &header, Sink &sink) noexcept {
    static_assert(is_bit_sink<Sink>::value, "Sink must be a bit sink");
    internal::assert_precondition(sink.bit_count() % 8U == 0U);
    internal::write_image_metadata(image, predictor, encoding, header, sink);
    internal::write_predictor_metadata(image, predictor, encoding.order, header, sink);
    internal::write_entropy_coder_metadata(image, encoding, header, sink);
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_HEADER_WRITER_HPP
