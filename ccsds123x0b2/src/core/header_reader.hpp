// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS123X0B2_CORE_HEADER_READER_HPP
#define CCSDS123X0B2_CORE_HEADER_READER_HPP

// Hardware-ready core (C++17). Reads the header of a compressed image (5.3) from a forward bit
// source (core/entropy_interface.hpp). The input is untrusted: every input leads to a status.
//
// The reader accepts exactly the headers that the standard describes: reserved fields and fill
// bits must be zero (5.3.1.2), fields that a table of 5.3 says to be all zeros (or all ones)
// must be so, and every value must be in its range. So the header of accepted input is the one
// that write_header writes for the parameters that are returned.
//
// Every fixed-size group of fields is read completely, then checked for truncation, and only
// then interpreted, so that bits past the end of the input are never judged. Loops over table
// elements stop at the first element past the end of the input.
//
// Use: read_header_sizes() on one source tells how much memory the tables need; read_header()
// on a second source at the start of the same data reads everything.

#include <ccsds123x0b2/core/array_view.hpp>
#include <ccsds123x0b2/core/encoding_params.hpp>
#include <ccsds123x0b2/core/entropy_interface.hpp>
#include <ccsds123x0b2/core/header_params.hpp>
#include <ccsds123x0b2/core/image_params.hpp>
#include <ccsds123x0b2/core/integer_math.hpp>
#include <ccsds123x0b2/core/limits.hpp>
#include <ccsds123x0b2/core/predictor_params.hpp>
#include <ccsds123x0b2/core/status.hpp>

#include <cstddef>
#include <cstdint>

namespace ccsds123 {

/// Which of the tables that the header may omit the caller supplies itself, as side information
/// that the compressed image does not carry. A table that the header does carry overrides what
/// the caller put in its place.
struct SideInformation {
    /// The weight initialization vectors (directional_weight_init and central_weight_init of
    /// HeaderMemory::bands). @req 5.3.3.3.2.1
    bool weight_init = false;
    /// The weight exponent offsets (intra_band_offset and inter_band_offset of
    /// HeaderMemory::bands). @req 5.3.3.3.3.1
    bool weight_exponent_offsets = false;
    /// The damping values (damping of HeaderMemory::bands). @req 5.3.3.5.2.1
    bool damping = false;
    /// The offset values (offset of HeaderMemory::bands). @req 5.3.3.5.3.1
    bool offsets = false;
    /// The accumulator initialization values (HeaderMemory::accumulator_table).
    /// @req 5.3.4.2.2.1
    bool accumulator_init = false;
};

/// The memory of read_header, all of it owned by the caller; the parameters that read_header
/// returns refer to it. read_header_sizes() says how large each array must be.
struct HeaderMemory {
    /// At least NZ entries. The reader writes into entries 0 to NZ - 1 the values that the header
    /// determines and leaves the other members as the caller set them (side information
    /// included).
    ArrayView<BandParams> bands;
    /// At least NZ entries when the sample-adaptive coder is used without an accumulator
    /// initialization constant; else not used. Written when the header carries the table, else
    /// it holds the caller's side information.
    ArrayView<std::uint8_t> accumulator_table;
    /// At least tau entries.
    ArrayView<SupplementaryTable> tables;
    /// At least as many entries as all supplementary information tables have elements.
    ArrayView<std::uint32_t> table_elements;
    /// What the caller supplies.
    SideInformation supplied;
};

/// What the memory of read_header depends on: it is determined by the Image Metadata part.
struct HeaderSizes {
    ImageParams image;                             ///< NZ sizes the per-band arrays
    std::uint32_t supplementary_table_count = 0;   ///< tau
    std::uint64_t supplementary_element_count = 0; ///< the elements of all tables together
};

namespace internal {

/// Reads the header fields from a forward bit source and counts the bits, for the fill bits.
template <typename Source> class HeaderBits {
  public:
    /// @param[in,out] source the source, positioned at the first bit of the header; it must
    ///                outlive this object.
    explicit HeaderBits(Source &source) noexcept : source_(source) {}

    /// @param[in] width 0 to 32 bits.
    /// @return the next field as an unsigned integer; bits past the end read as zero.
    [[nodiscard]] std::uint32_t take(unsigned width) noexcept {
        const std::uint32_t value = source_.peek_bits(width);
        source_.skip_bits(width);
        used_ += width;
        return value;
    }

    /// @return whether a 1-bit field is 1.
    [[nodiscard]] bool take_flag() noexcept { return take(1U) != 0U; }

    /// Consumes the fill bits up to the next byte boundary of the header. @req 5.3.1.2
    ///
    /// @return the fill bits as an unsigned integer, which must be zero.
    [[nodiscard]] std::uint32_t take_fill_bits() noexcept {
        const auto used = static_cast<unsigned>(used_ % 8U);
        return used == 0U ? 0U : take(8U - used);
    }

    /// @return whether more bits were read than the input holds.
    [[nodiscard]] bool overrun() const noexcept { return source_.overrun(); }

  private:
    Source &source_;
    std::uint64_t used_ = 0;
};

/// The status of a group of fields that has just been read.
///
/// @param[in] bits the reader of the fields.
/// @param[in] valid whether the values read are valid; meaningless when the input ended.
/// @return TruncatedData when the input ended, else InvalidCodedData when not valid, else Ok.
template <typename Source>
[[nodiscard]] Status field_status(const HeaderBits<Source> &bits, bool valid) noexcept {
    if (bits.overrun()) {
        return Status::TruncatedData;
    }
    return valid ? Status::Ok : Status::InvalidCodedData;
}

/// Reads the fill bits that end a table. @req 5.3.1.2
///
/// @param[in,out] bits the header bits.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source> [[nodiscard]] Status read_fill_bits(HeaderBits<Source> &bits) noexcept {
    const std::uint32_t fill = bits.take_fill_bits();
    return field_status(bits, fill == 0U);
}

/// Decodes a field that holds "the value encoded mod 2^width" of a quantity from 1 to 2^width.
///
/// @param[in] field the field.
/// @param[in] width the width of the field in bits, 1 to 31.
/// @return 2^width for a field of zero, else the field.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] inline std::uint32_t from_modular_field(std::uint32_t field,
                                                      unsigned width) noexcept {
    return field == 0U ? std::uint32_t{1} << width : field;
}

/// @param[in] field a field that holds a signed integer in two's complement, below 2^width.
/// @param[in] width the width of the field in bits, 1 to 32.
/// @return the signed integer.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): value and width are conventional
[[nodiscard]] inline std::int32_t from_signed_field(std::uint32_t field, unsigned width) noexcept {
    return static_cast<std::int32_t>(wrap_to_register(std::int64_t{field}, width));
}

// ---------------------------------------------------------------------------------------------
// Image Metadata (5.3.2)

/// What the Essential subpart says.
struct EssentialValues {
    ImageParams image;
    std::uint8_t user_defined_data = 0;
    SampleOrder order = SampleOrder::BandInterleaved;
    std::uint32_t interleaving_depth = 0; ///< M with BI order; 0 with BSQ order
    std::uint8_t output_word_size = 1;    ///< B
    EntropyCoderType coder = EntropyCoderType::SampleAdaptive;
    FidelityMethod fidelity_method = FidelityMethod::Lossless;
    unsigned table_count = 0; ///< tau
};

/// The fields of table 5-3 as the header holds them.
struct EssentialFields {
    std::uint32_t user_defined_data = 0;
    std::uint32_t x_size = 0;
    std::uint32_t y_size = 0;
    std::uint32_t z_size = 0;
    bool sample_type = false;
    std::uint32_t reserved = 0; ///< all reserved fields of the subpart, ORed together
    bool large_dynamic_range = false;
    std::uint32_t dynamic_range = 0;
    std::uint32_t order = 0;
    std::uint32_t interleaving_depth = 0;
    std::uint32_t output_word_size = 0;
    std::uint32_t coder = 0;
    std::uint32_t fidelity_method = 0;
    std::uint32_t table_count = 0;
};

/// @req 5.3.2.2 (table 5-3)
///
/// @param[in,out] bits the header bits, at the start of the header.
/// @return the fields, in the order of the table.
template <typename Source>
[[nodiscard]] EssentialFields take_essential_fields(HeaderBits<Source> &bits) noexcept {
    EssentialFields f;
    f.user_defined_data = bits.take(8U);
    f.x_size = bits.take(16U);
    f.y_size = bits.take(16U);
    f.z_size = bits.take(16U);
    f.sample_type = bits.take_flag();
    f.reserved = bits.take(1U);
    f.large_dynamic_range = bits.take_flag();
    f.dynamic_range = bits.take(4U);
    f.order = bits.take(1U);
    f.interleaving_depth = bits.take(16U);
    f.reserved |= bits.take(2U);
    f.output_word_size = bits.take(3U);
    f.coder = bits.take(2U);
    f.reserved |= bits.take(1U);
    f.fidelity_method = bits.take(2U);
    f.reserved |= bits.take(2U);
    f.table_count = bits.take(4U);
    return f;
}

/// Reads and checks the Essential subpart.
/// @req 5.3.2.2 (table 5-3) 3.2.2 3.3.1 5.4.2.2.1
///
/// @param[in,out] bits the header bits, at the start of the header.
/// @param[out] values what the subpart says; meaningful when Ok is returned.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_essential_subpart(HeaderBits<Source> &bits,
                                            EssentialValues &values) noexcept {
    const EssentialFields f = take_essential_fields(bits);
    const unsigned depth =
        (f.large_dynamic_range ? 16U : 0U) + from_modular_field(f.dynamic_range, 4U);
    values.image.nx = from_modular_field(f.x_size, 16U);
    values.image.ny = from_modular_field(f.y_size, 16U);
    values.image.nz = from_modular_field(f.z_size, 16U);
    values.image.dynamic_range = static_cast<std::uint8_t>(depth);
    values.image.signed_samples = f.sample_type;
    values.user_defined_data = static_cast<std::uint8_t>(f.user_defined_data);
    values.order = static_cast<SampleOrder>(f.order);
    const bool band_interleaved = values.order == SampleOrder::BandInterleaved;
    values.interleaving_depth =
        band_interleaved ? from_modular_field(f.interleaving_depth, 16U) : 0U;
    values.output_word_size = static_cast<std::uint8_t>(from_modular_field(f.output_word_size, 3U));
    values.coder = static_cast<EntropyCoderType>(f.coder);
    values.fidelity_method = static_cast<FidelityMethod>(f.fidelity_method);
    values.table_count = f.table_count;
    // M is at most NZ with BI order; with BSQ order the field is all zeros.
    const bool depth_valid = band_interleaved ? values.interleaving_depth <= values.image.nz
                                              : f.interleaving_depth == 0U;
    const bool coder_valid = f.coder <= static_cast<std::uint32_t>(EntropyCoderType::BlockAdaptive);
    return field_status(bits, f.reserved == 0U && depth >= kMinDynamicRange && depth_valid &&
                                  coder_valid);
}

/// Reads and checks the 16 bits that describe a supplementary information table.
/// @req 5.3.2.3.1.2 (table 5-4) 3.5.2.2
///
/// @param[in,out] bits the header bits, at the start of a table.
/// @param[out] table type, purpose, structure and user-defined data.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_table_description(HeaderBits<Source> &bits,
                                            SupplementaryTable &table) noexcept {
    const std::uint32_t type = bits.take(2U);
    std::uint32_t reserved = bits.take(2U);
    const std::uint32_t purpose = bits.take(4U);
    reserved |= bits.take(1U);
    const std::uint32_t structure = bits.take(2U);
    reserved |= bits.take(1U);
    table.user_defined_data = static_cast<std::uint8_t>(bits.take(4U));
    table.type = static_cast<TableType>(type);
    table.purpose = static_cast<std::uint8_t>(purpose);
    table.structure = static_cast<TableStructure>(structure);
    const bool type_valid = type <= static_cast<std::uint32_t>(TableType::Float);
    const bool purpose_valid =
        purpose < kFirstReservedTablePurpose || purpose > kLastReservedTablePurpose;
    return field_status(bits, reserved == 0U && type_valid && purpose_valid);
}

/// Reads and checks the fields of a Table Data subblock that precede its elements.
/// @req 5.3.2.3.2.2 a) 5.3.2.3.2.3 a) to c) 3.5.2.3
///
/// @param[in,out] bits the header bits.
/// @param[in,out] table in: the type; out: the bit depths and the exponent bias that the type
///                uses.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_table_format(HeaderBits<Source> &bits,
                                       SupplementaryTable &table) noexcept {
    if (table.type != TableType::Float) {
        const std::uint32_t integer_depth = bits.take(5U);
        table.bit_depth = static_cast<std::uint8_t>(from_modular_field(integer_depth, 5U));
        return field_status(bits, true); // every value of the field is a depth from 1 to 32
    }
    const std::uint32_t significand = bits.take(5U);
    const std::uint32_t exponent = from_modular_field(bits.take(3U), 3U);
    const Status status =
        field_status(bits, significand >= 1U && significand <= kMaxSignificandBitDepth &&
                               exponent >= kMinExponentBitDepth);
    if (status != Status::Ok) {
        return status;
    }
    table.significand_bit_depth = static_cast<std::uint8_t>(significand);
    table.exponent_bit_depth = static_cast<std::uint8_t>(exponent);
    table.exponent_bias = static_cast<std::uint8_t>(bits.take(exponent));
    return field_status(bits, true);
}

/// Reads the elements of a table and the fill bits after them.
/// @req 5.3.2.3.2.2 b) c) 5.3.2.3.2.3 d) e)
///
/// @param[in,out] bits the header bits.
/// @param[in] width the bits of an element, 1 to 32.
/// @param[in] count the number of elements.
/// @param[out] elements room for count elements, or null to pass over them.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): width before count, as in 5.3.2.3.2
[[nodiscard]] Status read_table_elements(HeaderBits<Source> &bits, unsigned width,
                                         std::uint64_t count, std::uint32_t *elements) noexcept {
    // count can be 2^32: the loop stops at the first element past the end of the input.
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint32_t element = bits.take(width);
        if (bits.overrun()) {
            return Status::TruncatedData;
        }
        if (elements != nullptr) {
            elements[i] = element;
        }
    }
    return read_fill_bits(bits);
}

/// Passes over one supplementary information table and counts its elements.
///
/// @param[in,out] bits the header bits, at the start of a table.
/// @param[in] image the image.
/// @param[in,out] total the number of elements so far.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status measure_supplementary_table(HeaderBits<Source> &bits, const ImageParams &image,
                                                 std::uint64_t &total) noexcept {
    SupplementaryTable table;
    Status status = read_table_description(bits, table);
    if (status == Status::Ok) {
        status = read_table_format(bits, table);
    }
    if (status != Status::Ok) {
        return status;
    }
    const std::uint64_t count = supplementary_element_count(image, table.structure);
    total += count;
    return read_table_elements(bits, supplementary_element_width(table), count, nullptr);
}

/// Reads one supplementary information table into the caller's memory. @req 5.3.2.3
///
/// @param[in,out] bits the header bits, at the start of a table.
/// @param[in] image the image.
/// @param[in] storage the memory for all table elements.
/// @param[in,out] used the number of entries of storage in use.
/// @param[out] table the table; meaningful when Ok is returned.
/// @return Ok, TruncatedData, InvalidCodedData or InsufficientMemory.
template <typename Source>
[[nodiscard]] Status read_supplementary_table(HeaderBits<Source> &bits, const ImageParams &image,
                                              ArrayView<std::uint32_t> storage, std::size_t &used,
                                              SupplementaryTable &table) noexcept {
    table = SupplementaryTable{}; // the members that this type of table does not use
    Status status = read_table_description(bits, table);
    if (status == Status::Ok) {
        status = read_table_format(bits, table);
    }
    if (status != Status::Ok) {
        return status;
    }
    const std::uint64_t count = supplementary_element_count(image, table.structure);
    if (count > storage.size() - used) {
        return Status::InsufficientMemory;
    }
    std::uint32_t *const elements = storage.data() + used;
    const auto size = static_cast<std::size_t>(count); // at most storage.size()
    table.elements = ArrayView<const std::uint32_t>(elements, size);
    used += size;
    return read_table_elements(bits, supplementary_element_width(table), count, elements);
}

/// Reads the Supplementary Information Tables subpart, which is empty when tau is 0.
/// @req 5.3.2.3.1.1 5.3.2.3.1.2
///
/// @param[in,out] bits the header bits, after the Essential subpart.
/// @param[in] essential the Essential subpart.
/// @param[in] memory the caller's memory.
/// @param[out] header the view of the tables read.
/// @return Ok, TruncatedData, InvalidCodedData or InsufficientMemory.
template <typename Source>
[[nodiscard]] Status
read_supplementary_tables(HeaderBits<Source> &bits, const EssentialValues &essential,
                          const HeaderMemory &memory, HeaderParams &header) noexcept {
    if (essential.table_count > memory.tables.size()) {
        return Status::InsufficientMemory;
    }
    std::size_t used = 0;
    for (unsigned i = 0; i < essential.table_count; ++i) { // at most 15
        const Status status = read_supplementary_table(bits, essential.image, memory.table_elements,
                                                       used, memory.tables[i]);
        if (status != Status::Ok) {
            return status;
        }
    }
    header.supplementary_tables =
        ArrayView<const SupplementaryTable>(memory.tables.data(), essential.table_count);
    return Status::Ok;
}

/// Passes the values of the Essential subpart on to the parameters.
///
/// @param[in] essential the subpart.
/// @param[out] image the image parameters.
/// @param[in,out] predictor receives the fidelity control method.
/// @param[in,out] encoding receives the order, M (BI order only), B and the coder type.
/// @param[in,out] header receives the user-defined data.
inline void apply_essential_values(const EssentialValues &essential, ImageParams &image,
                                   PredictorParams &predictor, EncodingParams &encoding,
                                   HeaderParams &header) noexcept {
    image = essential.image;
    header.user_defined_data = essential.user_defined_data;
    encoding.order = essential.order;
    if (essential.order == SampleOrder::BandInterleaved) {
        encoding.interleaving_depth = essential.interleaving_depth;
    }
    encoding.output_word_size = essential.output_word_size;
    encoding.coder = essential.coder;
    predictor.fidelity.method = essential.fidelity_method;
}

// ---------------------------------------------------------------------------------------------
// Predictor Metadata (5.3.3)

/// The fields of table 5-6 as the header holds them.
struct PrimaryFields {
    std::uint32_t reserved = 0;
    bool sample_representative_flag = false;
    std::uint32_t prediction_bands = 0;
    std::uint32_t mode = 0;
    bool weight_exponent_offset_flag = false;
    std::uint32_t local_sum_type = 0;
    std::uint32_t register_size = 0;
    std::uint32_t weight_resolution = 0;
    std::uint32_t update_interval = 0;
    std::uint32_t exponent_initial = 0;
    std::uint32_t exponent_final = 0;
    bool weight_exponent_offset_table_flag = false;
    std::uint32_t weight_init_method = 0;
    bool weight_init_table_flag = false;
    std::uint32_t weight_init_resolution = 0;
};

/// @req 5.3.3.2 (table 5-6)
///
/// @param[in,out] bits the header bits, at the start of the Predictor Metadata.
/// @return the fields, in the order of the table.
template <typename Source>
[[nodiscard]] PrimaryFields take_primary_fields(HeaderBits<Source> &bits) noexcept {
    PrimaryFields f;
    f.reserved = bits.take(1U);
    f.sample_representative_flag = bits.take_flag();
    f.prediction_bands = bits.take(4U);
    f.mode = bits.take(1U);
    f.weight_exponent_offset_flag = bits.take_flag();
    f.local_sum_type = bits.take(2U);
    f.register_size = bits.take(6U);
    f.weight_resolution = bits.take(4U);
    f.update_interval = bits.take(4U);
    f.exponent_initial = bits.take(4U);
    f.exponent_final = bits.take(4U);
    f.weight_exponent_offset_table_flag = bits.take_flag();
    f.weight_init_method = bits.take(1U);
    f.weight_init_table_flag = bits.take_flag();
    f.weight_init_resolution = bits.take(5U);
    return f;
}

/// Checks the prediction mode, the local sum type, R, Omega and the weight update parameters.
/// @req 4.3.1 4.4.1 4.7.2 4.10.2
///
/// @param[in] image the image.
/// @param[in] f the fields of table 5-6.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_primary_arithmetic(const ImageParams &image,
                                                   const PrimaryFields &f) noexcept {
    const bool narrow_image_valid =
        image.nx != 1U || (f.mode == static_cast<std::uint32_t>(PredictionMode::Reduced) &&
                           is_column_oriented(static_cast<LocalSumType>(f.local_sum_type)));
    const unsigned omega = f.weight_resolution + kMinWeightResolution;
    const unsigned register_size = from_modular_field(f.register_size, 6U);
    return narrow_image_valid && register_size >= min_register_size(image.dynamic_range, omega) &&
           f.update_interval <= kMaxUpdateIntervalLog2 - kMinUpdateIntervalLog2 &&
           f.exponent_initial <= f.exponent_final;
}

/// Checks the weight table flags and the weight initialization fields.
/// @req 5.3.3.2 (table 5-6) 5.3.3.3.2.1 5.3.3.3.3.1 4.6.3.3.2
///
/// @param[in] f the fields of table 5-6.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_primary_weight_tables(const PrimaryFields &f) noexcept {
    if (f.weight_exponent_offset_table_flag && !f.weight_exponent_offset_flag) {
        return false;
    }
    if (f.weight_init_method == static_cast<std::uint32_t>(WeightInitMethod::Default)) {
        return !f.weight_init_table_flag && f.weight_init_resolution == 0U;
    }
    const unsigned omega = f.weight_resolution + kMinWeightResolution;
    return f.weight_init_resolution >= kMinWeightInitResolution &&
           f.weight_init_resolution <= omega + 3U;
}

/// Passes the fields of the Primary subpart on to the parameters.
///
/// @param[in] f valid fields.
/// @param[in,out] predictor receives the parameters; Q only with custom initialization, and
///                Theta only when the Sample Representative Flag is 0 (then it is 0).
/// @param[in,out] header receives the four flags of the subpart.
inline void apply_primary_fields(const PrimaryFields &f, PredictorParams &predictor,
                                 HeaderParams &header) noexcept {
    predictor.prediction_bands = static_cast<std::uint8_t>(f.prediction_bands);
    predictor.mode = static_cast<PredictionMode>(f.mode);
    predictor.local_sum_type = static_cast<LocalSumType>(f.local_sum_type);
    predictor.register_size = static_cast<std::uint8_t>(from_modular_field(f.register_size, 6U));
    predictor.weight_resolution =
        static_cast<std::uint8_t>(f.weight_resolution + kMinWeightResolution);
    predictor.update_interval_log2 =
        static_cast<std::uint8_t>(f.update_interval + kMinUpdateIntervalLog2);
    predictor.update_exponent_initial =
        static_cast<std::int8_t>(static_cast<int>(f.exponent_initial) + kMinUpdateScalingExponent);
    predictor.update_exponent_final =
        static_cast<std::int8_t>(static_cast<int>(f.exponent_final) + kMinUpdateScalingExponent);
    predictor.weight_init_method = static_cast<WeightInitMethod>(f.weight_init_method);
    if (predictor.weight_init_method == WeightInitMethod::Custom) {
        predictor.weight_init_resolution = static_cast<std::uint8_t>(f.weight_init_resolution);
    }
    if (!f.sample_representative_flag) {
        predictor.representative_resolution = 0;
    }
    header.sample_representative_flag = f.sample_representative_flag;
    header.weight_exponent_offset_flag = f.weight_exponent_offset_flag;
    header.weight_exponent_offset_table_flag = f.weight_exponent_offset_table_flag;
    header.weight_init_table_flag = f.weight_init_table_flag;
}

/// Reads and checks the Primary subpart. @req 5.3.3.2
///
/// @param[in,out] bits the header bits, at the start of the Predictor Metadata.
/// @param[in] image the image.
/// @param[in,out] predictor see apply_primary_fields.
/// @param[in,out] header see apply_primary_fields.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_primary_subpart(HeaderBits<Source> &bits, const ImageParams &image,
                                          PredictorParams &predictor,
                                          HeaderParams &header) noexcept {
    const PrimaryFields f = take_primary_fields(bits);
    const Status status =
        field_status(bits, f.reserved == 0U && valid_primary_arithmetic(image, f) &&
                               valid_primary_weight_tables(f));
    if (status == Status::Ok) {
        apply_primary_fields(f, predictor, header);
    }
    return status;
}

/// Sets every weight exponent offset to zero, which is what a Weight Exponent Offset Flag of 0
/// says. @req 5.3.3.2 (table 5-6)
///
/// @param[in] nz NZ.
/// @param[in] bands at least NZ entries.
inline void clear_weight_exponent_offsets(std::uint32_t nz, ArrayView<BandParams> bands) noexcept {
    for (std::uint32_t z = 0; z < nz; ++z) {
        bands[z].intra_band_offset = 0;
        for (unsigned i = 0; i < kMaxPredictionBands; ++i) {
            bands[z].inter_band_offset[i] = 0;
        }
    }
}

/// Reads one component of a weight initialization vector, a Q-bit two's complement integer.
///
/// @param[in,out] bits the header bits.
/// @param[in] q Q, 3 to 22.
/// @param[out] component the component; meaningful when Ok is returned.
/// @return Ok or TruncatedData.
template <typename Source>
[[nodiscard]] Status read_weight_init_component(HeaderBits<Source> &bits, unsigned q,
                                                std::int32_t &component) noexcept {
    component = from_signed_field(bits.take(q), q);
    return field_status(bits, true);
}

/// Reads the Weight Initialization Table and its fill bits.
/// @req 5.3.3.3.2.2 5.3.3.3.2.3
///
/// @param[in,out] bits the header bits.
/// @param[in] image the image.
/// @param[in] predictor P, the prediction mode and Q.
/// @param[in] bands at least NZ entries; receive the components in use.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_weight_init_table(HeaderBits<Source> &bits, const ImageParams &image,
                                            const PredictorParams &predictor,
                                            ArrayView<BandParams> bands) noexcept {
    const unsigned q = predictor.weight_init_resolution;
    const unsigned directional =
        predictor.mode == PredictionMode::Full ? kDirectionalDifferences : 0U;
    Status status = Status::Ok;
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        BandParams &band = bands[z];
        for (unsigned j = 0; j < directional && status == Status::Ok; ++j) {
            status = read_weight_init_component(bits, q, band.directional_weight_init[j]);
        }
        const unsigned previous = previous_bands(predictor.prediction_bands, z);
        for (unsigned i = 0; i < previous && status == Status::Ok; ++i) {
            status = read_weight_init_component(bits, q, band.central_weight_init[i]);
        }
        if (status != Status::Ok) {
            return status;
        }
    }
    return read_fill_bits(bits);
}

/// Reads one weight exponent offset, a 4-bit two's complement integer from -6 to 5.
/// @req 5.3.3.3.3.2 4.10.4
///
/// @param[in,out] bits the header bits.
/// @param[out] offset the offset; meaningful when Ok is returned.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_weight_exponent_offset(HeaderBits<Source> &bits,
                                                 std::int8_t &offset) noexcept {
    const std::int32_t value = from_signed_field(bits.take(4U), 4U);
    offset = static_cast<std::int8_t>(value);
    return field_status(bits, is_valid_weight_offset(value));
}

/// Reads the Weight Exponent Offset Table and its fill bits.
/// @req 5.3.3.3.3.2 5.3.3.3.3.3
///
/// @param[in,out] bits the header bits.
/// @param[in] image the image.
/// @param[in] predictor P and the prediction mode.
/// @param[in] bands at least NZ entries; receive the offsets in use.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_weight_exponent_offset_table(HeaderBits<Source> &bits,
                                                       const ImageParams &image,
                                                       const PredictorParams &predictor,
                                                       ArrayView<BandParams> bands) noexcept {
    Status status = Status::Ok;
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        BandParams &band = bands[z];
        if (predictor.mode == PredictionMode::Full) {
            status = read_weight_exponent_offset(bits, band.intra_band_offset);
        }
        const unsigned previous = previous_bands(predictor.prediction_bands, z);
        for (unsigned i = 0; i < previous && status == Status::Ok; ++i) {
            status = read_weight_exponent_offset(bits, band.inter_band_offset[i]);
        }
        if (status != Status::Ok) {
            return status;
        }
    }
    return read_fill_bits(bits);
}

/// Reads the Weight Tables subpart, which is empty when both table flags are 0.
/// @req 5.3.3.3.1.1 5.3.3.3.1.2 (table 5-7)
///
/// @param[in,out] bits the header bits, after the Primary subpart.
/// @param[in] image the image.
/// @param[in] predictor the values of the Primary subpart.
/// @param[in] header the flags of the Primary subpart.
/// @param[in] bands at least NZ entries.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_weight_tables(HeaderBits<Source> &bits, const ImageParams &image,
                                        const PredictorParams &predictor,
                                        const HeaderParams &header,
                                        ArrayView<BandParams> bands) noexcept {
    if (!header.weight_exponent_offset_flag) {
        clear_weight_exponent_offsets(image.nz, bands);
    }
    if (header.weight_init_table_flag) {
        const Status status = read_weight_init_table(bits, image, predictor, bands);
        if (status != Status::Ok) {
            return status;
        }
    }
    return header.weight_exponent_offset_table_flag
               ? read_weight_exponent_offset_table(bits, image, predictor, bands)
               : Status::Ok;
}

/// Reads the Error Limit Update Period block. @req 5.3.3.4.2.2 (table 5-9) 4.8.2.4.2
///
/// @param[in,out] bits the header bits.
/// @param[in,out] fidelity receives the periodic updating flag and, when it is set, u.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_update_period_block(HeaderBits<Source> &bits,
                                              FidelityParams &fidelity) noexcept {
    std::uint32_t reserved = bits.take(1U);
    const bool periodic = bits.take_flag();
    reserved |= bits.take(2U);
    const std::uint32_t exponent = bits.take(4U);
    const bool exponent_valid = periodic ? exponent <= kMaxUpdatePeriodExponent : exponent == 0U;
    const Status status = field_status(bits, reserved == 0U && exponent_valid);
    if (status != Status::Ok) {
        return status;
    }
    fidelity.periodic_update = periodic;
    if (periodic) {
        fidelity.update_period_exponent = static_cast<std::uint8_t>(exponent);
    }
    return Status::Ok;
}

/// Reads the first byte of an Absolute or Relative Error Limit block.
/// @req 5.3.3.4.3.1.2 (table 5-10) 5.3.3.4.4.1.2 (table 5-11) 4.8.2.2
///
/// @param[in,out] bits the header bits.
/// @param[in] dynamic_range D.
/// @param[in,out] limits receives the assignment method and the bit depth.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_error_limit_description(HeaderBits<Source> &bits, unsigned dynamic_range,
                                                  ErrorLimitParams &limits) noexcept {
    std::uint32_t reserved = bits.take(1U);
    const std::uint32_t assignment = bits.take(1U);
    reserved |= bits.take(2U);
    const std::uint32_t depth = from_modular_field(bits.take(4U), 4U); // 1 to 16
    const Status status = field_status(bits, reserved == 0U && depth <= dynamic_range - 1U);
    if (status == Status::Ok) {
        limits.assignment = static_cast<ErrorLimitAssignment>(assignment);
        limits.bit_depth = static_cast<std::uint8_t>(depth);
    }
    return status;
}

/// Which of the two kinds of error limit.
enum class ErrorLimitKind : std::uint8_t {
    Absolute,
    Relative,
};

/// Reads an Absolute or a Relative Error Limit block. Their structures are the same.
/// @req 5.3.3.4.3 5.3.3.4.4
///
/// @param[in,out] bits the header bits.
/// @param[in] image the image.
/// @param[in] kind which block this is.
/// @param[in] periodic whether periodic updating is used, which omits the Values Subblock.
/// @param[in,out] limits receives the settings, and the constant with band-independent
///                assignment.
/// @param[in] bands at least NZ entries; receive az or rz with band-dependent assignment.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_error_limit_block(HeaderBits<Source> &bits, const ImageParams &image,
                                            ErrorLimitKind kind, bool periodic,
                                            ErrorLimitParams &limits,
                                            ArrayView<BandParams> bands) noexcept {
    const Status status = read_error_limit_description(bits, image.dynamic_range, limits);
    if (status != Status::Ok || periodic) {
        return status;
    }
    const unsigned depth = limits.bit_depth;
    if (limits.assignment == ErrorLimitAssignment::BandIndependent) {
        limits.constant = static_cast<std::uint16_t>(bits.take(depth));
        return read_fill_bits(bits);
    }
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        const auto value = static_cast<std::uint16_t>(bits.take(depth));
        if (bits.overrun()) {
            return Status::TruncatedData;
        }
        if (kind == ErrorLimitKind::Absolute) {
            bands[z].absolute_error_limit = value;
        } else {
            bands[z].relative_error_limit = value;
        }
    }
    return read_fill_bits(bits);
}

/// Reads the Quantization subpart, which is absent with lossless fidelity control.
/// @req 5.3.3.4.1.1 5.3.3.4.1.2 (table 5-8) 5.3.3.4.2.1 5.3.3.4.3.1.1 5.3.3.4.4.1.1 4.8.2.4.4
///
/// @param[in,out] bits the header bits, after the Weight Tables.
/// @param[in] image the image.
/// @param[in] order the sample encoding order.
/// @param[in,out] fidelity in: the method; out: the other settings the header determines.
/// @param[in] bands at least NZ entries.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_quantization_subpart(HeaderBits<Source> &bits, const ImageParams &image,
                                               SampleOrder order, FidelityParams &fidelity,
                                               ArrayView<BandParams> bands) noexcept {
    // Without the Error Limit Update Period block there is no periodic updating.
    fidelity.periodic_update = false;
    Status status = Status::Ok;
    if (fidelity.method != FidelityMethod::Lossless && order != SampleOrder::BandSequential) {
        status = read_update_period_block(bits, fidelity);
    }
    if (status == Status::Ok && uses_absolute_limits(fidelity.method)) {
        status = read_error_limit_block(bits, image, ErrorLimitKind::Absolute,
                                        fidelity.periodic_update, fidelity.absolute, bands);
    }
    if (status == Status::Ok && uses_relative_limits(fidelity.method)) {
        status = read_error_limit_block(bits, image, ErrorLimitKind::Relative,
                                        fidelity.periodic_update, fidelity.relative, bands);
    }
    return status;
}

/// The fields of the three fixed bytes of table 5-12 as the header holds them.
struct RepresentativeFields {
    std::uint32_t reserved = 0; ///< all reserved fields, ORed together
    std::uint32_t resolution = 0;
    bool band_varying_damping = false;
    bool damping_table = false;
    std::uint32_t fixed_damping = 0;
    bool band_varying_offset = false;
    bool offset_table = false;
    std::uint32_t fixed_offset = 0;
};

/// @req 5.3.3.5.1.2 (table 5-12)
///
/// @param[in,out] bits the header bits, at the start of the subpart.
/// @return the fields, in the order of the table.
template <typename Source>
[[nodiscard]] RepresentativeFields take_representative_fields(HeaderBits<Source> &bits) noexcept {
    RepresentativeFields f;
    f.reserved = bits.take(5U);
    f.resolution = bits.take(3U);
    f.reserved |= bits.take(1U);
    f.band_varying_damping = bits.take_flag();
    f.damping_table = bits.take_flag();
    f.reserved |= bits.take(1U);
    f.fixed_damping = bits.take(4U);
    f.reserved |= bits.take(1U);
    f.band_varying_offset = bits.take_flag();
    f.offset_table = bits.take_flag();
    f.reserved |= bits.take(1U);
    f.fixed_offset = bits.take(4U);
    return f;
}

/// Checks the flags and the fixed value of damping or of offset.
/// @req 5.3.3.5.1.2 (table 5-12) 5.3.3.5.2.1 5.3.3.5.3.1
///
/// @param[in] band_varying the Band-Varying flag.
/// @param[in] table the table flag.
/// @param[in] fixed_value the Fixed Value field.
/// @param[in] limit the bound of the fixed value when it is used.
/// @return whether they are consistent and in range.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of table 5-12
[[nodiscard]] inline bool valid_representative_choice(bool band_varying, bool table,
                                                      std::uint32_t fixed_value,
                                                      std::uint32_t limit) noexcept {
    if (band_varying) {
        return fixed_value == 0U; // all zeros
    }
    return !table && fixed_value < limit;
}

/// Checks the fixed bytes of the Sample Representative subpart.
/// @req 4.9.1 4.9.1.1 4.9.1.2 5.3.3.5.1.1
///
/// @param[in] f the fields.
/// @param[in] method the fidelity control method: with lossless every offset is zero.
/// @return whether they are valid.
[[nodiscard]] inline bool valid_representative_fields(const RepresentativeFields &f,
                                                      FidelityMethod method) noexcept {
    if (f.reserved != 0U || f.resolution == 0U || f.resolution > kMaxRepresentativeResolution) {
        return false;
    }
    const std::uint32_t limit = std::uint32_t{1} << f.resolution;
    const std::uint32_t offset_limit = method == FidelityMethod::Lossless ? 1U : limit;
    return valid_representative_choice(f.band_varying_damping, f.damping_table, f.fixed_damping,
                                       limit) &&
           valid_representative_choice(f.band_varying_offset, f.offset_table, f.fixed_offset,
                                       offset_limit);
}

/// Gives every band the damping and offset values that are the same for all bands.
///
/// @param[in] nz NZ.
/// @param[in] f the fields of table 5-12 (all zeros when the subpart is absent).
/// @param[in] bands at least NZ entries.
inline void apply_fixed_representative_values(std::uint32_t nz, const RepresentativeFields &f,
                                              ArrayView<BandParams> bands) noexcept {
    for (std::uint32_t z = 0; z < nz; ++z) {
        if (!f.band_varying_damping) {
            bands[z].damping = static_cast<std::uint8_t>(f.fixed_damping);
        }
        if (!f.band_varying_offset) {
            bands[z].offset = static_cast<std::uint8_t>(f.fixed_offset);
        }
    }
}

/// Reads one element of the Damping or Offset Table Subblock.
///
/// @param[in,out] bits the header bits.
/// @param[in] theta Theta, 1 to 4.
/// @param[in] limit the bound of the value: 2^Theta, or 1 for offsets with lossless fidelity.
/// @param[out] value the element; meaningful when Ok is returned.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): Theta (a width) before the bound
[[nodiscard]] Status read_representative_element(HeaderBits<Source> &bits, unsigned theta,
                                                 std::uint32_t limit,
                                                 std::uint8_t &value) noexcept {
    const std::uint32_t element = bits.take(theta);
    value = static_cast<std::uint8_t>(element);
    return field_status(bits, element < limit);
}

/// Reads the Damping Table Subblock. @req 5.3.3.5.2.2
///
/// @param[in,out] bits the header bits.
/// @param[in] nz NZ.
/// @param[in] theta Theta, 1 to 4.
/// @param[in] bands at least NZ entries; receive the damping values.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): NZ and Theta, named as in the standard
[[nodiscard]] Status read_damping_table(HeaderBits<Source> &bits, std::uint32_t nz, unsigned theta,
                                        ArrayView<BandParams> bands) noexcept {
    const std::uint32_t limit = std::uint32_t{1} << theta;
    for (std::uint32_t z = 0; z < nz; ++z) {
        const Status status = read_representative_element(bits, theta, limit, bands[z].damping);
        if (status != Status::Ok) {
            return status;
        }
    }
    return read_fill_bits(bits);
}

/// Reads the Offset Table Subblock. @req 5.3.3.5.3.2 4.9.1.2
///
/// @param[in,out] bits the header bits.
/// @param[in] nz NZ.
/// @param[in] predictor Theta and the fidelity control method.
/// @param[in] bands at least NZ entries; receive the offset values.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_offset_table(HeaderBits<Source> &bits, std::uint32_t nz,
                                       const PredictorParams &predictor,
                                       ArrayView<BandParams> bands) noexcept {
    const unsigned theta = predictor.representative_resolution;
    const std::uint32_t limit =
        predictor.fidelity.method == FidelityMethod::Lossless ? 1U : std::uint32_t{1} << theta;
    for (std::uint32_t z = 0; z < nz; ++z) {
        const Status status = read_representative_element(bits, theta, limit, bands[z].offset);
        if (status != Status::Ok) {
            return status;
        }
    }
    return read_fill_bits(bits);
}

/// Reads the Sample Representative subpart. When the Sample Representative Flag is 0 it is
/// absent and every damping and offset is zero. @req 5.3.3.5 5.3.3.2 (table 5-6)
///
/// @param[in,out] bits the header bits, after the Quantization subpart.
/// @param[in] image the image.
/// @param[in,out] predictor in: the fidelity control method; out: Theta, when present.
/// @param[in,out] header in: the Sample Representative Flag; out: the four flags of the subpart.
/// @param[in] bands at least NZ entries.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status
read_sample_representative_subpart(HeaderBits<Source> &bits, const ImageParams &image,
                                   PredictorParams &predictor, HeaderParams &header,
                                   ArrayView<BandParams> bands) noexcept {
    RepresentativeFields f;
    if (header.sample_representative_flag) {
        f = take_representative_fields(bits);
        const Status status =
            field_status(bits, valid_representative_fields(f, predictor.fidelity.method));
        if (status != Status::Ok) {
            return status;
        }
        predictor.representative_resolution = static_cast<std::uint8_t>(f.resolution);
    }
    header.band_varying_damping_flag = f.band_varying_damping;
    header.damping_table_flag = f.damping_table;
    header.band_varying_offset_flag = f.band_varying_offset;
    header.offset_table_flag = f.offset_table;
    apply_fixed_representative_values(image.nz, f, bands);
    if (f.damping_table) {
        const Status status =
            read_damping_table(bits, image.nz, predictor.representative_resolution, bands);
        if (status != Status::Ok) {
            return status;
        }
    }
    return f.offset_table ? read_offset_table(bits, image.nz, predictor, bands) : Status::Ok;
}

/// Reads the Predictor Metadata part. @req 5.3.3.1 (table 5-5)
///
/// @param[in,out] bits the header bits, after the Image Metadata.
/// @param[in] image the image.
/// @param[in] order the sample encoding order.
/// @param[in] bands at least NZ entries.
/// @param[in,out] predictor in: the fidelity control method; out: what the header determines.
/// @param[in,out] header receives the flags.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_predictor_metadata(HeaderBits<Source> &bits, const ImageParams &image,
                                             SampleOrder order, ArrayView<BandParams> bands,
                                             PredictorParams &predictor,
                                             HeaderParams &header) noexcept {
    Status status = read_primary_subpart(bits, image, predictor, header);
    if (status == Status::Ok) {
        status = read_weight_tables(bits, image, predictor, header, bands);
    }
    if (status == Status::Ok) {
        status = read_quantization_subpart(bits, image, order, predictor.fidelity, bands);
    }
    if (status == Status::Ok) {
        status = read_sample_representative_subpart(bits, image, predictor, header, bands);
    }
    return status;
}

// ---------------------------------------------------------------------------------------------
// Entropy Coder Metadata (5.3.4)

/// The three fields that tables 5-13 and 5-14 share, decoded.
struct AdaptiveCodingValues {
    std::uint32_t unary_length_limit = 0;     ///< Umax
    std::uint32_t rescaling_counter_size = 0; ///< gamma*
    std::uint32_t initial_count_exponent = 0; ///< gamma0
};

/// @req 5.3.4.2.1 (table 5-13) 5.3.4.3 (table 5-14)
///
/// @param[in,out] bits the header bits, at the start of the Entropy Coder Metadata.
/// @return Umax, gamma* and gamma0.
template <typename Source>
[[nodiscard]] AdaptiveCodingValues take_adaptive_coding_values(HeaderBits<Source> &bits) noexcept {
    AdaptiveCodingValues values;
    values.unary_length_limit = from_modular_field(bits.take(5U), 5U);
    values.rescaling_counter_size = bits.take(3U) + kMinRescalingCounterSize;
    values.initial_count_exponent = from_modular_field(bits.take(3U), 3U);
    return values;
}

/// Passes valid values on to the parameters of the sample-adaptive or of the hybrid coder.
///
/// @param[in] values Umax, gamma* and gamma0.
/// @param[in,out] params SampleAdaptiveParams or HybridParams.
template <typename Params>
void apply_adaptive_coding_values(const AdaptiveCodingValues &values, Params &params) noexcept {
    params.unary_length_limit = static_cast<std::uint8_t>(values.unary_length_limit);
    params.rescaling_counter_size = static_cast<std::uint8_t>(values.rescaling_counter_size);
    params.initial_count_exponent = static_cast<std::uint8_t>(values.initial_count_exponent);
}

/// Reads the Accumulator Initialization Table and its fill bits.
/// @req 5.3.4.2.2.2 5.3.4.2.2.3 5.4.3.2.3.3
///
/// @param[in,out] bits the header bits.
/// @param[in] image the image.
/// @param[in] table at least NZ entries; receive k''z.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_accumulator_table(HeaderBits<Source> &bits, const ImageParams &image,
                                            ArrayView<std::uint8_t> table) noexcept {
    const unsigned largest = max_accumulator_init_value(image.dynamic_range);
    for (std::uint32_t z = 0; z < image.nz; ++z) {
        const std::uint32_t value = bits.take(4U);
        const Status status = field_status(bits, value <= largest);
        if (status != Status::Ok) {
            return status;
        }
        table[z] = static_cast<std::uint8_t>(value);
    }
    return read_fill_bits(bits);
}

/// Reads the Entropy Coder Metadata of the sample-adaptive coder.
/// @req 5.3.4.2.1 (table 5-13) 5.3.4.2.2.1 5.4.3.2.2.2 5.4.3.2.3
///
/// @param[in,out] bits the header bits, at the start of the part.
/// @param[in] image the image.
/// @param[in] memory the caller's memory; its accumulator table is used without K.
/// @param[in,out] params receives the parameters of the coder.
/// @param[in,out] header receives the Accumulator Initialization Table Flag.
/// @return Ok, TruncatedData, InvalidCodedData or InsufficientMemory.
template <typename Source>
[[nodiscard]] Status
read_sample_adaptive_metadata(HeaderBits<Source> &bits, const ImageParams &image,
                              const HeaderMemory &memory, SampleAdaptiveParams &params,
                              HeaderParams &header) noexcept {
    const AdaptiveCodingValues values = take_adaptive_coding_values(bits);
    const std::uint32_t constant = bits.take(4U);
    const bool table_flag = bits.take_flag();
    const bool has_constant = constant != 15U; // all ones: K is not specified
    const bool constant_valid =
        !has_constant ||
        (constant <= max_accumulator_init_value(image.dynamic_range) && !table_flag);
    const Status status =
        field_status(bits, constant_valid && valid_adaptive_coding(values.unary_length_limit,
                                                                   values.rescaling_counter_size,
                                                                   values.initial_count_exponent));
    if (status != Status::Ok) {
        return status;
    }
    apply_adaptive_coding_values(values, params);
    params.use_accumulator_constant = has_constant;
    header.accumulator_init_table_flag = table_flag;
    if (has_constant) {
        params.accumulator_constant = static_cast<std::uint8_t>(constant);
        return Status::Ok;
    }
    if (memory.accumulator_table.size() < image.nz) {
        return Status::InsufficientMemory;
    }
    params.accumulator_table =
        ArrayView<const std::uint8_t>(memory.accumulator_table.data(), image.nz);
    return table_flag ? read_accumulator_table(bits, image, memory.accumulator_table) : Status::Ok;
}

/// Reads the Entropy Coder Metadata of the hybrid coder.
/// @req 5.3.4.3 (table 5-14) 5.4.3.3.3.2.2 5.4.3.3.4.2 5.4.3.3.4.5
///
/// @param[in,out] bits the header bits, at the start of the part.
/// @param[in,out] params receives Umax, gamma* and gamma0.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_hybrid_metadata(HeaderBits<Source> &bits, HybridParams &params) noexcept {
    const AdaptiveCodingValues values = take_adaptive_coding_values(bits);
    const std::uint32_t reserved = bits.take(5U);
    const Status status =
        field_status(bits, reserved == 0U && valid_adaptive_coding(values.unary_length_limit,
                                                                   values.rescaling_counter_size,
                                                                   values.initial_count_exponent));
    if (status == Status::Ok) {
        apply_adaptive_coding_values(values, params);
    }
    return status;
}

/// Reads the Entropy Coder Metadata of the block-adaptive coder.
/// @req 5.3.4.4 (table 5-15) 5.4.3.4.2.4 5.4.3.4.2.5
///
/// @param[in,out] bits the header bits, at the start of the part.
/// @param[in] dynamic_range D.
/// @param[in,out] params receives J, r and the restricted code options flag.
/// @return Ok, TruncatedData or InvalidCodedData.
template <typename Source>
[[nodiscard]] Status read_block_adaptive_metadata(HeaderBits<Source> &bits, unsigned dynamic_range,
                                                  BlockAdaptiveParams &params) noexcept {
    const std::uint32_t reserved = bits.take(1U);
    const std::uint32_t block_size_code = bits.take(2U);
    const bool restricted = bits.take_flag();
    const std::uint32_t interval = from_modular_field(bits.take(12U), 12U); // 1 to 4096
    // The flag is 1 only when D <= 4 and the restricted set is used.
    const Status status =
        field_status(bits, reserved == 0U && (!restricted || dynamic_range <= 4U));
    if (status == Status::Ok) {
        params.block_size = static_cast<std::uint8_t>(8U << block_size_code);
        params.restricted_code_options = restricted;
        params.reference_sample_interval = static_cast<std::uint16_t>(interval);
    }
    return status;
}

/// Reads the Entropy Coder Metadata part. @req 5.3.4.1
///
/// @param[in,out] bits the header bits, after the Predictor Metadata.
/// @param[in] image the image.
/// @param[in] memory the caller's memory.
/// @param[in,out] encoding in: the coder type; out: the parameters of that coder.
/// @param[in,out] header receives the Accumulator Initialization Table Flag.
/// @return Ok, TruncatedData, InvalidCodedData or InsufficientMemory.
template <typename Source>
[[nodiscard]] Status read_entropy_coder_metadata(HeaderBits<Source> &bits, const ImageParams &image,
                                                 const HeaderMemory &memory,
                                                 EncodingParams &encoding,
                                                 HeaderParams &header) noexcept {
    header.accumulator_init_table_flag = false;
    if (encoding.coder == EntropyCoderType::SampleAdaptive) {
        return read_sample_adaptive_metadata(bits, image, memory, encoding.sample_adaptive, header);
    }
    if (encoding.coder == EntropyCoderType::Hybrid) {
        return read_hybrid_metadata(bits, encoding.hybrid);
    }
    return read_block_adaptive_metadata(bits, image.dynamic_range, encoding.block_adaptive);
}

// ---------------------------------------------------------------------------------------------
// After the header

/// Whether the weight vectors have any component, which they do not in reduced mode when no band
/// has a previous band to predict from. @req 4.3.2
///
/// @param[in] image the image.
/// @param[in] predictor P and the prediction mode.
/// @return whether some Cz is above zero.
[[nodiscard]] inline bool has_weight_components(const ImageParams &image,
                                                const PredictorParams &predictor) noexcept {
    return predictor.mode == PredictionMode::Full ||
           (predictor.prediction_bands > 0U && image.nz > 1U);
}

/// Whether every table that the parameters need and the header omits is supplied by the caller.
/// @req 5.3.3.3.2.1 5.3.3.3.3.1 5.3.3.5.2.1 5.3.3.5.3.1 5.3.4.2.2.1
///
/// @param[in] image the image.
/// @param[in] predictor the predictor parameters read.
/// @param[in] encoding the encoder parameters read.
/// @param[in] header the header flags read.
/// @param[in] supplied what the caller supplies.
/// @return whether nothing is missing.
[[nodiscard]] inline bool has_side_information(const ImageParams &image,
                                               const PredictorParams &predictor,
                                               const EncodingParams &encoding,
                                               const HeaderParams &header,
                                               const SideInformation &supplied) noexcept {
    const bool weights = has_weight_components(image, predictor);
    const bool needs_weight_init = weights &&
                                   predictor.weight_init_method == WeightInitMethod::Custom &&
                                   !header.weight_init_table_flag;
    const bool needs_weight_offsets =
        weights && header.weight_exponent_offset_flag && !header.weight_exponent_offset_table_flag;
    const bool needs_damping = header.band_varying_damping_flag && !header.damping_table_flag;
    const bool needs_offsets = header.band_varying_offset_flag && !header.offset_table_flag;
    const bool needs_accumulator = encoding.coder == EntropyCoderType::SampleAdaptive &&
                                   !encoding.sample_adaptive.use_accumulator_constant &&
                                   !header.accumulator_init_table_flag;
    return (!needs_weight_init || supplied.weight_init) &&
           (!needs_weight_offsets || supplied.weight_exponent_offsets) &&
           (!needs_damping || supplied.damping) && (!needs_offsets || supplied.offsets) &&
           (!needs_accumulator || supplied.accumulator_init);
}

/// The validation of the values that side information can make invalid. Everything that the
/// header itself carries has been checked while reading, so the image and the header parameters
/// are valid already, and a failure here comes from side information.
///
/// @param[in] image the image.
/// @param[in] predictor the predictor parameters.
/// @param[in] encoding the encoder parameters.
/// @return Ok, InvalidPredictorParameter or InvalidEncodingParameter.
[[nodiscard]] inline Status validate_side_values(const ImageParams &image,
                                                 const PredictorParams &predictor,
                                                 const EncodingParams &encoding) noexcept {
    const Status status = validate_predictor_params(image, predictor);
    return status == Status::Ok ? validate_encoding_params(image, predictor, encoding) : status;
}

} // namespace internal

/// Reads the Image Metadata part far enough to say how much memory read_header needs. The
/// elements of the supplementary information tables are passed over, not stored.
/// @req 5.3.2
///
/// @param[in,out] source a forward bit source at the first bit of the compressed image. It is
///                left after the Image Metadata; use another one for read_header.
/// @param[out] sizes the sizes; meaningful when Status::Ok is returned.
/// @return Status::Ok, Status::InvalidCodedData or Status::TruncatedData.
template <typename Source>
[[nodiscard]] Status read_header_sizes(Source &source, HeaderSizes &sizes) noexcept {
    static_assert(is_bit_source<Source>::value, "Source must be a forward bit source");
    internal::HeaderBits<Source> bits(source);
    internal::EssentialValues essential;
    const Status status = internal::read_essential_subpart(bits, essential);
    if (status != Status::Ok) {
        return status;
    }
    std::uint64_t elements = 0; // at most 15 * 2^32
    for (unsigned i = 0; i < essential.table_count; ++i) {
        const Status table_status =
            internal::measure_supplementary_table(bits, essential.image, elements);
        if (table_status != Status::Ok) {
            return table_status;
        }
    }
    sizes.image = essential.image;
    sizes.supplementary_table_count = essential.table_count;
    sizes.supplementary_element_count = elements;
    return Status::Ok;
}

/// Reads the whole header of a compressed image. On success the source is at the first bit of
/// the body.
///
/// The reader writes the members of the parameter structures that the header determines and
/// leaves the others as the caller set them (for example the hybrid initial accumulators, the
/// parameters of the coders that are not used, and the values that the other parameters leave
/// unused). The header determines, besides the values of its fields: periodic_update is false
/// when there is no Error Limit Update Period block; Theta, every damping and every offset are
/// zero when the Sample Representative Flag is 0; every weight exponent offset is zero when the
/// Weight Exponent Offset Flag is 0; and all HeaderParams members. The views in predictor,
/// encoding and header refer to the caller's memory.
///
/// @req 5.3 5.3.1.1 (table 5-1) 5.3.1.2
///
/// @param[in,out] source a forward bit source at the first bit of the compressed image.
/// @param[in] memory the memory for the tables, and which side information the caller put in it.
/// @param[out] image the image parameters.
/// @param[in,out] predictor the predictor parameters.
/// @param[in,out] encoding the encoder parameters.
/// @param[in,out] header the header parameters.
/// @return Status::Ok: the four parameter structures pass their validate functions.
///         Status::TruncatedData: the input ends inside the header.
///         Status::InvalidCodedData: no header of the standard starts like this.
///         Status::InsufficientMemory: an array of memory is too small.
///         Status::MissingSideInformation: the header is well formed and was read to its end,
///         but it omits a table that is needed and that memory.supplied does not declare; the
///         structures hold what the header says and tell which one.
///         Status::InvalidPredictorParameter or InvalidEncodingParameter: the header was read
///         to its end and the side information that the caller supplied is not valid for it.
///         Except with Ok and MissingSideInformation, the outputs and the memory may be partly
///         written and mean nothing.
template <typename Source>
[[nodiscard]] Status read_header(Source &source, const HeaderMemory &memory, ImageParams &image,
                                 PredictorParams &predictor, EncodingParams &encoding,
                                 HeaderParams &header) noexcept {
    static_assert(is_bit_source<Source>::value, "Source must be a forward bit source");
    internal::HeaderBits<Source> bits(source);
    internal::EssentialValues essential;
    Status status = internal::read_essential_subpart(bits, essential);
    if (status != Status::Ok) {
        return status;
    }
    internal::apply_essential_values(essential, image, predictor, encoding, header);
    if (memory.bands.size() < image.nz) {
        return Status::InsufficientMemory;
    }
    predictor.bands = ArrayView<const BandParams>(memory.bands.data(), image.nz);
    status = internal::read_supplementary_tables(bits, essential, memory, header);
    if (status == Status::Ok) {
        status = internal::read_predictor_metadata(bits, image, encoding.order, memory.bands,
                                                   predictor, header);
    }
    if (status == Status::Ok) {
        status = internal::read_entropy_coder_metadata(bits, image, memory, encoding, header);
    }
    if (status != Status::Ok) {
        return status;
    }
    if (!internal::has_side_information(image, predictor, encoding, header, memory.supplied)) {
        return Status::MissingSideInformation;
    }
    return internal::validate_side_values(image, predictor, encoding);
}

} // namespace ccsds123

#endif // CCSDS123X0B2_CORE_HEADER_READER_HPP
