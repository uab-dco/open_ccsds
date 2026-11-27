// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// What the harnesses of the header module share: exactly sized reader memory, outputs filled
// with marker values beforehand (so that a member that the reader must not write, or must write
// and does not, shows), comparisons of everything the reader may touch, and the side
// information that a header needs, worked out apart from the reader. Test code, not library
// code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_HEADER_SUPPORT_HPP
#define CCSDS123X0B2_FUZZ_HEADER_SUPPORT_HPP

#include <ccsds123x0b2/core/header_reader.hpp>
#include <ccsds123x0b2/core/header_writer.hpp>

#include "header_reference.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace testing123::header {

using ccsds123::ArrayView;
using ccsds123::BandParams;
using ccsds123::EncodingParams;
using ccsds123::EntropyCoderType;
using ccsds123::HeaderMemory;
using ccsds123::HeaderParams;
using ccsds123::ImageParams;
using ccsds123::PredictorParams;
using ccsds123::SideInformation;
using ccsds123::Status;
using ccsds123::SupplementaryTable;

inline constexpr std::uint8_t kMarker8 = 0xA5;
inline constexpr std::uint16_t kMarker16 = 0xA5A5;
inline constexpr std::int8_t kMarkerOffset = -91;
inline constexpr std::int32_t kMarkerWeight = 0x5A5A5A5A;

/// @return a band whose every member holds a marker, none of them a valid value.
[[nodiscard]] inline BandParams marker_band() {
    BandParams band;
    band.absolute_error_limit = kMarker16;
    band.relative_error_limit = kMarker16;
    band.damping = kMarker8;
    band.offset = kMarker8;
    band.intra_band_offset = kMarkerOffset;
    band.inter_band_offset.fill(kMarkerOffset);
    band.directional_weight_init.fill(kMarkerWeight);
    band.central_weight_init.fill(kMarkerWeight);
    return band;
}

/// The four structures that the reader fills.
struct Parsed {
    ImageParams image;
    PredictorParams predictor;
    EncodingParams encoding;
    HeaderParams header;
};

// Some markers are no value of their enumeration, on purpose; the enumerations have a fixed
// underlying type, so the conversion is defined.
// NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
inline void mark_limits(ccsds123::ErrorLimitParams &limits) {
    limits.bit_depth = kMarker8;
    limits.assignment = static_cast<ccsds123::ErrorLimitAssignment>(kMarker8);
    limits.constant = kMarker16;
}

/// @return structures whose members hold markers.
[[nodiscard]] inline Parsed marker_parsed() {
    Parsed p;
    p.image = ImageParams{
        .nx = 0U, .ny = 0U, .nz = 0U, .dynamic_range = kMarker8, .signed_samples = true};
    PredictorParams &q = p.predictor;
    q.prediction_bands = kMarker8;
    q.mode = static_cast<ccsds123::PredictionMode>(kMarker8);
    q.local_sum_type = static_cast<ccsds123::LocalSumType>(kMarker8);
    q.weight_resolution = kMarker8;
    q.register_size = kMarker8;
    q.update_interval_log2 = kMarker8;
    q.update_exponent_initial = kMarkerOffset;
    q.update_exponent_final = kMarkerOffset;
    q.weight_init_method = static_cast<ccsds123::WeightInitMethod>(kMarker8);
    q.weight_init_resolution = kMarker8;
    q.representative_resolution = kMarker8;
    q.fidelity.method = static_cast<ccsds123::FidelityMethod>(kMarker8);
    q.fidelity.periodic_update = true;
    q.fidelity.update_period_exponent = kMarker8;
    mark_limits(q.fidelity.absolute);
    mark_limits(q.fidelity.relative);
    EncodingParams &e = p.encoding;
    e.order = static_cast<ccsds123::SampleOrder>(kMarker8);
    e.interleaving_depth = kMarker16;
    e.output_word_size = kMarker8;
    e.coder = static_cast<EntropyCoderType>(kMarker8);
    e.sample_adaptive.unary_length_limit = kMarker8;
    e.sample_adaptive.rescaling_counter_size = kMarker8;
    e.sample_adaptive.initial_count_exponent = kMarker8;
    e.sample_adaptive.use_accumulator_constant = true;
    e.sample_adaptive.accumulator_constant = kMarker8;
    e.hybrid.unary_length_limit = kMarker8;
    e.hybrid.rescaling_counter_size = kMarker8;
    e.hybrid.initial_count_exponent = kMarker8;
    e.block_adaptive.block_size = kMarker8;
    e.block_adaptive.reference_sample_interval = kMarker16;
    e.block_adaptive.restricted_code_options = true;
    HeaderParams &h = p.header;
    h.user_defined_data = kMarker8;
    h.weight_exponent_offset_flag = true;
    h.weight_exponent_offset_table_flag = true;
    h.weight_init_table_flag = true;
    h.sample_representative_flag = true;
    h.band_varying_damping_flag = true;
    h.damping_table_flag = true;
    h.band_varying_offset_flag = true;
    h.offset_table_flag = true;
    h.accumulator_init_table_flag = true;
    return p;
}

// NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)

/// The sizes of the reader memory.
struct Capacity {
    std::size_t bands = 0;
    std::size_t accumulators = 0;
    std::size_t tables = 0;
    std::size_t elements = 0;
};

/// Reader memory of exactly the given sizes, so that the sanitizers see any access outside.
struct Storage {
    std::vector<BandParams> bands;
    std::vector<std::uint8_t> accumulators;
    std::vector<SupplementaryTable> tables;
    std::vector<std::uint32_t> elements;

    explicit Storage(const Capacity &capacity)
        : bands(capacity.bands, marker_band()), accumulators(capacity.accumulators, kMarker8),
          tables(capacity.tables), elements(capacity.elements, 0U) {}

    /// @param[in] supplied the side information to declare.
    /// @return the view that read_header takes.
    [[nodiscard]] HeaderMemory memory(const SideInformation &supplied) {
        return HeaderMemory{.bands = {bands.data(), bands.size()},
                            .accumulator_table = {accumulators.data(), accumulators.size()},
                            .tables = {tables.data(), tables.size()},
                            .table_elements = {elements.data(), elements.size()},
                            .supplied = supplied};
    }
};

/// Reads a header.
///
/// @param[in] bytes the input.
/// @param[in,out] storage the memory.
/// @param[in] supplied the side information to declare.
/// @param[in,out] parsed the outputs.
/// @param[out] bits_read the number of bits consumed.
/// @return the status of read_header.
inline Status read(std::span<const std::uint8_t> bytes, Storage &storage,
                   const SideInformation &supplied, Parsed &parsed,
                   std::int64_t *bits_read = nullptr) {
    SimpleBitSource source(bytes);
    const Status status = ccsds123::read_header(source, storage.memory(supplied), parsed.image,
                                                parsed.predictor, parsed.encoding, parsed.header);
    if (bits_read != nullptr) {
        *bits_read = source.position();
    }
    return status;
}

/// @return the header that the library writes for the parameters.
inline std::vector<std::uint8_t> write(const ImageParams &image, const PredictorParams &predictor,
                                       const EncodingParams &encoding, const HeaderParams &header) {
    SimpleBitSink sink;
    ccsds123::write_header(image, predictor, encoding, header, sink);
    require(sink.bit_count() % 8U == 0U);
    return sink.bytes();
}

/// @return whether all four validate functions accept the parameters.
inline bool valid(const ImageParams &image, const PredictorParams &predictor,
                  const EncodingParams &encoding, const HeaderParams &header) {
    return ccsds123::validate_image_params(image) == Status::Ok &&
           ccsds123::validate_predictor_params(image, predictor) == Status::Ok &&
           ccsds123::validate_encoding_params(image, predictor, encoding) == Status::Ok &&
           ccsds123::validate_header_params(image, predictor, encoding, header) == Status::Ok;
}

/// The side information that a header needs: a table in use that it does not carry. Weight
/// tables are in use only when some weight vector has a component.
inline SideInformation needed_side_information(const ImageParams &image,
                                               const PredictorParams &predictor,
                                               const EncodingParams &encoding,
                                               const HeaderParams &header) {
    bool components = false;
    for (std::uint32_t z = 0; z < image.nz && !components; ++z) {
        const unsigned previous = z < predictor.prediction_bands ? z : predictor.prediction_bands;
        components = previous > 0U || predictor.mode == ccsds123::PredictionMode::Full;
    }
    SideInformation need;
    need.weight_init = components &&
                       predictor.weight_init_method == ccsds123::WeightInitMethod::Custom &&
                       !header.weight_init_table_flag;
    need.weight_exponent_offsets = components && header.weight_exponent_offset_flag &&
                                   !header.weight_exponent_offset_table_flag;
    need.damping = header.band_varying_damping_flag && !header.damping_table_flag;
    need.offsets = header.band_varying_offset_flag && !header.offset_table_flag;
    need.accumulator_init = encoding.coder == EntropyCoderType::SampleAdaptive &&
                            !encoding.sample_adaptive.use_accumulator_constant &&
                            !header.accumulator_init_table_flag;
    return need;
}

/// The five members of SideInformation, for loops over them.
inline constexpr std::array<bool SideInformation::*, 5> kSideKinds = {
    &SideInformation::weight_init, &SideInformation::weight_exponent_offsets,
    &SideInformation::damping, &SideInformation::offsets, &SideInformation::accumulator_init};

/// @return whether supplied includes everything in need.
inline bool covers(const SideInformation &supplied, const SideInformation &need) {
    bool all = true;
    for (const auto kind : kSideKinds) {
        all = all && (!(need.*kind) || supplied.*kind);
    }
    return all;
}

inline bool same_band(const BandParams &a, const BandParams &b) {
    return a.absolute_error_limit == b.absolute_error_limit &&
           a.relative_error_limit == b.relative_error_limit && a.damping == b.damping &&
           a.offset == b.offset && a.intra_band_offset == b.intra_band_offset &&
           a.inter_band_offset == b.inter_band_offset &&
           a.directional_weight_init == b.directional_weight_init &&
           a.central_weight_init == b.central_weight_init;
}

inline bool same_limits(const ccsds123::ErrorLimitParams &a, const ccsds123::ErrorLimitParams &b) {
    return a.bit_depth == b.bit_depth && a.assignment == b.assignment && a.constant == b.constant;
}

inline void require_same_image(const ImageParams &a, const ImageParams &b) {
    require(a.nx == b.nx);
    require(a.ny == b.ny);
    require(a.nz == b.nz);
    require(a.dynamic_range == b.dynamic_range);
    require(a.signed_samples == b.signed_samples);
}

inline void require_same_predictor(const PredictorParams &a, const PredictorParams &b) {
    require(a.prediction_bands == b.prediction_bands);
    require(a.mode == b.mode);
    require(a.local_sum_type == b.local_sum_type);
    require(a.weight_resolution == b.weight_resolution);
    require(a.register_size == b.register_size);
    require(a.update_interval_log2 == b.update_interval_log2);
    require(a.update_exponent_initial == b.update_exponent_initial);
    require(a.update_exponent_final == b.update_exponent_final);
    require(a.weight_init_method == b.weight_init_method);
    require(a.weight_init_resolution == b.weight_init_resolution);
    require(a.representative_resolution == b.representative_resolution);
    require(a.fidelity.method == b.fidelity.method);
    require(a.fidelity.periodic_update == b.fidelity.periodic_update);
    require(a.fidelity.update_period_exponent == b.fidelity.update_period_exponent);
    require(same_limits(a.fidelity.absolute, b.fidelity.absolute));
    require(same_limits(a.fidelity.relative, b.fidelity.relative));
    require(a.bands.size() == b.bands.size());
    for (std::size_t z = 0; z < a.bands.size(); ++z) {
        require(same_band(a.bands[z], b.bands[z]));
    }
}

inline void require_same_encoding(const EncodingParams &a, const EncodingParams &b) {
    require(a.order == b.order);
    require(a.interleaving_depth == b.interleaving_depth);
    require(a.output_word_size == b.output_word_size);
    require(a.coder == b.coder);
    const ccsds123::SampleAdaptiveParams &s = a.sample_adaptive;
    const ccsds123::SampleAdaptiveParams &t = b.sample_adaptive;
    require(s.unary_length_limit == t.unary_length_limit);
    require(s.rescaling_counter_size == t.rescaling_counter_size);
    require(s.initial_count_exponent == t.initial_count_exponent);
    require(s.use_accumulator_constant == t.use_accumulator_constant);
    require(s.accumulator_constant == t.accumulator_constant);
    require(s.accumulator_table.size() == t.accumulator_table.size());
    for (std::size_t z = 0; z < s.accumulator_table.size(); ++z) {
        require(s.accumulator_table[z] == t.accumulator_table[z]);
    }
    require(a.hybrid.unary_length_limit == b.hybrid.unary_length_limit);
    require(a.hybrid.rescaling_counter_size == b.hybrid.rescaling_counter_size);
    require(a.hybrid.initial_count_exponent == b.hybrid.initial_count_exponent);
    require(a.hybrid.initial_accumulators.size() == b.hybrid.initial_accumulators.size());
    require(a.block_adaptive.block_size == b.block_adaptive.block_size);
    require(a.block_adaptive.reference_sample_interval ==
            b.block_adaptive.reference_sample_interval);
    require(a.block_adaptive.restricted_code_options == b.block_adaptive.restricted_code_options);
}

inline void require_same_header(const HeaderParams &a, const HeaderParams &b) {
    require(a.user_defined_data == b.user_defined_data);
    require(a.weight_exponent_offset_flag == b.weight_exponent_offset_flag);
    require(a.weight_exponent_offset_table_flag == b.weight_exponent_offset_table_flag);
    require(a.weight_init_table_flag == b.weight_init_table_flag);
    require(a.sample_representative_flag == b.sample_representative_flag);
    require(a.band_varying_damping_flag == b.band_varying_damping_flag);
    require(a.damping_table_flag == b.damping_table_flag);
    require(a.band_varying_offset_flag == b.band_varying_offset_flag);
    require(a.offset_table_flag == b.offset_table_flag);
    require(a.accumulator_init_table_flag == b.accumulator_init_table_flag);
    require(a.supplementary_tables.size() == b.supplementary_tables.size());
    for (std::size_t i = 0; i < a.supplementary_tables.size(); ++i) {
        const SupplementaryTable &s = a.supplementary_tables[i];
        const SupplementaryTable &t = b.supplementary_tables[i];
        require(s.type == t.type && s.purpose == t.purpose && s.structure == t.structure);
        require(s.user_defined_data == t.user_defined_data);
        require(s.bit_depth == t.bit_depth);
        require(s.significand_bit_depth == t.significand_bit_depth);
        require(s.exponent_bit_depth == t.exponent_bit_depth);
        require(s.exponent_bias == t.exponent_bias);
        require(s.elements.size() == t.elements.size());
        for (std::size_t n = 0; n < s.elements.size(); ++n) {
            require(s.elements[n] == t.elements[n]);
        }
    }
}

/// Aborts unless the two results agree in everything.
inline void require_same(const Parsed &a, const Parsed &b) {
    require_same_image(a.image, b.image);
    require_same_predictor(a.predictor, b.predictor);
    require_same_encoding(a.encoding, b.encoding);
    require_same_header(a.header, b.header);
}

} // namespace testing123::header

#endif // CCSDS123X0B2_FUZZ_HEADER_SUPPORT_HPP
