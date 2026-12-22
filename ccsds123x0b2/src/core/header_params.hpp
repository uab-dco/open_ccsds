// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_HEADER_PARAMS_HPP
#define CCSDS123X0B2_CORE_HEADER_PARAMS_HPP

// Hardware-ready core (C++17). What the compressed image header carries beyond the coding
// parameters: user-defined data, the supplementary information tables (3.5) and the choices of
// which optional header elements are present (5.3). Together with ImageParams, PredictorParams
// and EncodingParams this is everything the header has to encode. The header encoding itself is
// not here.

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/status.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds123 {

/// Type of the elements of a supplementary information table (code of table 5-4).
/// @req 3.5.2.3
enum class TableType : std::uint8_t {
    UnsignedInteger = 0,
    SignedInteger = 1,
    Float = 2,
};

/// Structure of a supplementary information table (code of table 5-4). @req 3.5.2.4
enum class TableStructure : std::uint8_t {
    ZeroDimensional = 0,  ///< one element
    OneDimensional = 1,   ///< one element per band z
    TwoDimensionalZx = 2, ///< one element per (z, x), z in the outer loop
    TwoDimensionalYx = 3, ///< one element per (y, x), y in the outer loop
};

/// One supplementary information table. @req 3.5.2 5.3.2.3
struct SupplementaryTable {
    TableType type = TableType::UnsignedInteger;
    std::uint8_t purpose = 0; ///< table 3-1: 0 to 4, or 10 to 15 (3.5.2.2)
    TableStructure structure = TableStructure::ZeroDimensional;
    std::uint8_t user_defined_data = 0;     ///< 4 bits, any value (table 5-4)
    std::uint8_t bit_depth = 1;             ///< DI of an integer table, 1 to 32 (3.5.2.3.1)
    std::uint8_t significand_bit_depth = 1; ///< DF of a float table, 1 to 23 (3.5.2.3.3)
    std::uint8_t exponent_bit_depth = 2;    ///< DE of a float table, 2 to 8 (3.5.2.3.3)
    std::uint8_t exponent_bias = 0;         ///< beta of a float table, 0 to 2^DE - 1
    /// The elements in the order in which the header encodes them (5.3.2.3.2), each as the bit
    /// pattern that the header holds, right aligned: for an unsigned integer the value itself;
    /// for a signed integer its DI-bit two's complement; for a float the sign bit, the DE-bit
    /// exponent and the DF-bit significand, in that order from the most significant end
    /// (1 + DE + DF bits). Exactly supplementary_element_count() entries. The caller owns the
    /// memory.
    ArrayView<const std::uint32_t> elements;
};

/// Header content that is not a coding parameter. @req 5.3
struct HeaderParams {
    std::uint8_t user_defined_data = 0; ///< 8 bits, any value (table 5-3)
    /// The tables; their number is tau, 0 to 15 (3.5.2.1). The caller owns the memory.
    ArrayView<const SupplementaryTable> supplementary_tables;
    /// Weight Exponent Offset Flag (table 5-6). When false, every weight exponent offset in use
    /// is zero.
    bool weight_exponent_offset_flag = false;
    /// Weight Exponent Offset Table Flag; only with weight_exponent_offset_flag (5.3.3.3.3.1).
    bool weight_exponent_offset_table_flag = false;
    /// Weight Initialization Table Flag; only with custom weight initialization (5.3.3.3.2.1).
    bool weight_init_table_flag = false;
    /// Sample Representative Flag: whether the Sample Representative subpart is present; only
    /// when Theta > 0 (5.3.3.5.1.1). When false, every damping and offset is zero (table 5-6),
    /// and the four flags that follow are false.
    bool sample_representative_flag = false;
    /// Band-Varying Damping Flag (table 5-12). When false, all bands have the same damping.
    bool band_varying_damping_flag = false;
    /// Damping Table Flag; only with band-varying damping (5.3.3.5.2.1).
    bool damping_table_flag = false;
    /// Band-Varying Offset Flag (table 5-12). When false, all bands have the same offset.
    bool band_varying_offset_flag = false;
    /// Offset Table Flag; only with band-varying offset (5.3.3.5.3.1).
    bool offset_table_flag = false;
    /// Accumulator Initialization Table Flag; only with the sample-adaptive coder when no
    /// accumulator initialization constant is specified (5.3.4.2.2.1).
    bool accumulator_init_table_flag = false;
};

/// @req 3.5.2.4
///
/// @param[in] image a valid image.
/// @param[in] structure a table structure.
/// @return the number of elements of a table of that structure.
[[nodiscard]] inline std::uint64_t supplementary_element_count(const ImageParams &image,
                                                               TableStructure structure) noexcept {
    switch (structure) {
    case TableStructure::ZeroDimensional:
        return 1U;
    case TableStructure::OneDimensional:
        return image.nz;
    case TableStructure::TwoDimensionalZx:
        return std::uint64_t{image.nz} * image.nx;
    case TableStructure::TwoDimensionalYx:
        return std::uint64_t{image.ny} * image.nx;
    }
    return 0U; // not one of the four codes
}

/// @param[in] table a table whose type and bit depths are valid.
/// @return the number of header bits of one element: DI, or 1 + DE + DF (5.3.2.3.2).
[[nodiscard]] inline unsigned
supplementary_element_width(const SupplementaryTable &table) noexcept {
    return table.type == TableType::Float
               ? 1U + table.exponent_bit_depth + table.significand_bit_depth
               : table.bit_depth;
}

namespace internal {

/// @req 3.5.2.3
///
/// @param[in] table a table with any values.
/// @return whether the type and the bit depths it uses are valid.
[[nodiscard]] inline bool valid_table_format(const SupplementaryTable &table) noexcept {
    if (table.type == TableType::UnsignedInteger || table.type == TableType::SignedInteger) {
        return table.bit_depth >= 1U && table.bit_depth <= kMaxTableBitDepth;
    }
    if (table.type != TableType::Float) {
        return false;
    }
    return table.significand_bit_depth >= 1U &&
           table.significand_bit_depth <= kMaxSignificandBitDepth &&
           table.exponent_bit_depth >= kMinExponentBitDepth &&
           table.exponent_bit_depth <= kMaxExponentBitDepth &&
           table.exponent_bias <= max_unsigned_of_width(table.exponent_bit_depth);
}

/// @req 3.5.2
///
/// @param[in] image a valid image.
/// @param[in] table a table with any values.
/// @return whether the table is valid.
[[nodiscard]] inline bool valid_table(const ImageParams &image,
                                      const SupplementaryTable &table) noexcept {
    const bool reserved =
        table.purpose >= kFirstReservedTablePurpose && table.purpose <= kLastReservedTablePurpose;
    if (reserved || table.purpose > kMaxTablePurpose || table.user_defined_data > 15U ||
        static_cast<unsigned>(table.structure) >
            static_cast<unsigned>(TableStructure::TwoDimensionalYx) ||
        !valid_table_format(table)) {
        return false;
    }
    if (table.elements.size() != supplementary_element_count(image, table.structure)) {
        return false;
    }
    const std::uint32_t largest = max_unsigned_of_width(supplementary_element_width(table));
    for (std::size_t i = 0; i < table.elements.size(); ++i) {
        if (table.elements[i] > largest) {
            return false;
        }
    }
    return true;
}

/// @param[in] image a valid image.
/// @param[in] header header parameters with any values.
/// @return whether the supplementary information tables are valid (3.5).
[[nodiscard]] inline bool valid_tables(const ImageParams &image,
                                       const HeaderParams &header) noexcept {
    if (header.supplementary_tables.size() > kMaxSupplementaryTables) {
        return false;
    }
    for (std::size_t i = 0; i < header.supplementary_tables.size(); ++i) {
        if (!valid_table(image, header.supplementary_tables[i])) {
            return false;
        }
    }
    return true;
}

/// @param[in] predictor valid predictor parameters.
/// @param[in] encoding valid encoder parameters.
/// @param[in] header header parameters with any values.
/// @return whether each table flag is set only where the standard allows it.
[[nodiscard]] inline bool valid_table_flags(const PredictorParams &predictor,
                                            const EncodingParams &encoding,
                                            const HeaderParams &header) noexcept {
    if (header.weight_exponent_offset_table_flag && !header.weight_exponent_offset_flag) {
        return false;
    }
    if (header.weight_init_table_flag && predictor.weight_init_method != WeightInitMethod::Custom) {
        return false;
    }
    if (header.accumulator_init_table_flag && (encoding.coder != EntropyCoderType::SampleAdaptive ||
                                               encoding.sample_adaptive.use_accumulator_constant)) {
        return false;
    }
    if (header.sample_representative_flag && predictor.representative_resolution == 0U) {
        return false;
    }
    if (!header.sample_representative_flag &&
        (header.band_varying_damping_flag || header.band_varying_offset_flag)) {
        return false;
    }
    return (!header.damping_table_flag || header.band_varying_damping_flag) &&
           (!header.offset_table_flag || header.band_varying_offset_flag);
}

/// @param[in] predictor valid predictor parameters.
/// @param[in] header header parameters.
/// @param[in] z band index, below NZ.
/// @return whether the values of band z agree with what the header flags declare.
[[nodiscard]] inline bool band_matches_header(const PredictorParams &predictor,
                                              const HeaderParams &header,
                                              std::uint32_t z) noexcept {
    const BandParams &band = predictor.bands[z];
    const BandParams &first = predictor.bands[0];
    if (!header.sample_representative_flag && (band.damping != 0U || band.offset != 0U)) {
        return false;
    }
    if (!header.band_varying_damping_flag && band.damping != first.damping) {
        return false;
    }
    if (!header.band_varying_offset_flag && band.offset != first.offset) {
        return false;
    }
    if (header.weight_exponent_offset_flag) {
        return true;
    }
    bool all_zero = predictor.mode != PredictionMode::Full || band.intra_band_offset == 0;
    const unsigned previous = previous_bands(predictor.prediction_bands, z);
    for (unsigned i = 0; i < kMaxPredictionBands; ++i) {
        all_zero = all_zero && (i >= previous || band.inter_band_offset[i] == 0);
    }
    return all_zero;
}

} // namespace internal

/// Validates the header content and its consistency with the coding parameters.
/// @req 3.5 5.3
///
/// @param[in] image a valid image.
/// @param[in] predictor valid predictor parameters.
/// @param[in] encoding valid encoder parameters.
/// @param[in] header header parameters with any values.
/// @return Status::Ok or Status::InvalidHeaderParameter.
[[nodiscard]] inline Status validate_header_params(const ImageParams &image,
                                                   const PredictorParams &predictor,
                                                   const EncodingParams &encoding,
                                                   const HeaderParams &header) noexcept {
    if (!internal::valid_tables(image, header) ||
        !internal::valid_table_flags(predictor, encoding, header)) {
        return Status::InvalidHeaderParameter;
    }
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        if (!internal::band_matches_header(predictor, header, z)) {
            return Status::InvalidHeaderParameter;
        }
    }
    return Status::Ok;
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_HEADER_PARAMS_HPP
