// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_SIDE_INFO_AAT_HPP
#define CCSDS122X1B1_CORE_SIDE_INFO_AAT_HPP

// Hardware-ready core (C++17). The AAT side information part of the header of a collection
// (5.4.4.4): the first piece (table 5-6) and the second piece (table 5-7), one instance for every
// region of the collection, or a single instance when all of them share Q and V (Repeat).
//
// The bit depths of V and Q are, as the text says, the number of bits required to represent one
// value as a two's complement integer: the writer takes the smallest width, at least 1, that holds
// every value of the vector (or of the matrix) of the region; the reader accepts any width from 1
// to 32 (a field of zero is 32). NTZ is not in this part: the
// writer and the reader are given it.

#include <ccsds122x1b1/core/aat.hpp>
#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/bit_io.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/side_info_pot.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// What the reader knows before the header: NZ and NTZ.
struct AatSideContext {
    std::uint32_t bands = 1;   ///< NZ
    std::uint32_t outputs = 1; ///< NTZ, 1 to NZ
};

/// What the first piece of the side information says (table 5-6).
struct AatSideFields {
    unsigned region_height = 1; ///< F: 1, 2, 4, 8, 16 or 32
    unsigned psi = 0;           ///< 0 to 31
    bool repeat = false;        ///< all the regions of the collection share Q and V
    std::uint32_t regions = 1;  ///< K, or K' for the last collection: 1 to 65535
};

/// The vectors and matrices of a collection, in caller memory: one region's worth when Repeat is
/// set, else one per region.
struct AatCollectionInfo {
    ArrayView<std::int32_t> vectors;  ///< stored x NZ elements of V, region after region
    ArrayView<std::int32_t> matrices; ///< stored x NTZ x NZ elements of Q, row by row
};

namespace internal {

/// @param[in] fields the first piece.
/// @return the number of instances of the second piece: 1 with Repeat, else K.
[[nodiscard]] constexpr std::size_t aat_stored_regions(const AatSideFields &fields) noexcept {
    return fields.repeat ? 1U : fields.regions;
}

/// @param[in] values some elements.
/// @param[in] count how many.
/// @return the smallest width, 1 or more, of a two's complement field that holds all of them.
[[nodiscard]] inline unsigned widest(ArrayView<const std::int32_t> values,
                                     std::size_t count) noexcept {
    unsigned bits = 1U;
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned needed = signed_width(values[i]);
        bits = needed > bits ? needed : bits;
    }
    return bits;
}

} // namespace internal

/// @req 5.4.4.4
/// @param[in] context NZ and NTZ.
/// @param[in] fields the first piece.
/// @param[in] info the vectors and matrices (their widths decide the length).
/// @return the length of the whole side information, in bits.
[[nodiscard]] inline std::uint64_t aat_side_info_bits(const AatSideContext &context,
                                                      const AatSideFields &fields,
                                                      const AatCollectionInfo &info) noexcept {
    std::uint64_t bits = 48U; // table 5-6
    const std::size_t matrix_size = static_cast<std::size_t>(context.outputs) * context.bands;
    for (std::size_t r = 0; r < internal::aat_stored_regions(fields); ++r) {
        const unsigned vector_bits = internal::widest(
            ArrayView<const std::int32_t>(info.vectors.data() + (r * context.bands), context.bands),
            context.bands);
        const unsigned matrix_bits = internal::widest(
            ArrayView<const std::int32_t>(info.matrices.data() + (r * matrix_size), matrix_size),
            matrix_size);
        bits += 16U + (static_cast<std::uint64_t>(context.bands) * vector_bits) +
                (static_cast<std::uint64_t>(matrix_size) * matrix_bits);
    }
    return bits;
}

/// Writes the side information of one collection.
///
/// @req 5.4.4.4 Tables 5-6 and 5-7
/// @param[in,out] writer the header being written.
/// @param[in] context NZ and NTZ.
/// @param[in] fields the first piece. K must be 1 to 65535, F a power of two up to 32, Psi 0 to 31.
/// @param[in] info the vectors and matrices: one instance when Repeat is set, else K.
/// @return Ok, or InvalidParameter when a field is not allowed (nothing is written). A writer that
///         runs out of memory reports it through BitWriter::overflowed().
inline Status write_aat_side_info(BitWriter &writer, const AatSideContext &context,
                                  const AatSideFields &fields,
                                  const AatCollectionInfo &info) noexcept {
    if (fields.regions < 1U || fields.regions > kMaxRegionsPerCollection ||
        validate_region_height(fields.region_height) != Status::Ok ||
        validate_aat_psi(fields.psi) != Status::Ok) {
        return Status::InvalidParameter;
    }
    const std::size_t stored = internal::aat_stored_regions(fields);
    const std::size_t matrix_size = static_cast<std::size_t>(context.outputs) * context.bands;
    assert(info.vectors.size() >= stored * context.bands &&
           info.matrices.size() >= stored * matrix_size);
    writer.write(fields.regions, 16U);
    writer.write(internal::region_height_code(fields.region_height), 3U);
    writer.write(fields.psi, 5U);
    writer.write(context.bands % kMaxBands, 16U); // modulo 2^16
    writer.write(fields.repeat ? 1U : 0U, 1U);
    writer.write(0U, 7U); // reserved
    for (std::size_t r = 0; r < stored; ++r) {
        const ArrayView<const std::int32_t> vector(info.vectors.data() + (r * context.bands),
                                                   context.bands);
        const ArrayView<const std::int32_t> matrix(info.matrices.data() + (r * matrix_size),
                                                   matrix_size);
        const unsigned vector_bits = internal::widest(vector, vector.size());
        const unsigned matrix_bits = internal::widest(matrix, matrix.size());
        writer.write(0U, 3U);
        writer.write(vector_bits % 32U, 5U); // modulo 2^5
        writer.write(0U, 3U);
        writer.write(matrix_bits % 32U, 5U);
        for (std::size_t i = 0; i < vector.size(); ++i) {
            writer.write(to_field(vector[i], vector_bits), vector_bits);
        }
        for (std::size_t i = 0; i < matrix.size(); ++i) {
            writer.write(to_field(matrix[i], matrix_bits), matrix_bits);
        }
    }
    return Status::Ok;
}

/// Reads the side information of one collection.
///
/// @req 5.4.4.4 Tables 5-6 and 5-7
/// @param[in,out] reader the header being read.
/// @param[in] context NZ and NTZ (known from elsewhere).
/// @param[out] fields the first piece.
/// @param[out] info the vectors and matrices; its memory must hold the instances of the second
/// piece.
/// @return Ok; TruncatedData when the data ends; InvalidCodedData for a reserved bit that is not
///         zero, a Region Height of 6 or 7, K = 0 or an Input Z Size that is not NZ modulo 2^16;
///         InsufficientMemory when `info` is too small.
inline Status read_aat_side_info(BitReader &reader, const AatSideContext &context,
                                 AatSideFields &fields, const AatCollectionInfo &info) noexcept {
    const std::uint64_t regions = reader.read(16U);
    const unsigned height = internal::region_height_from_code(reader.read(3U));
    const std::uint64_t psi = reader.read(5U);
    const std::uint64_t bands = reader.read(16U);
    const std::uint64_t repeat = reader.read(1U);
    const std::uint64_t reserved = reader.read(7U);
    if (reader.overrun()) {
        return Status::TruncatedData;
    }
    if (reserved != 0U || height == 0U || regions == 0U || bands != context.bands % kMaxBands) {
        return Status::InvalidCodedData;
    }
    fields.regions = static_cast<std::uint32_t>(regions);
    fields.region_height = height;
    fields.psi = static_cast<unsigned>(psi);
    fields.repeat = repeat != 0U;
    const std::size_t stored = internal::aat_stored_regions(fields);
    const std::size_t matrix_size = static_cast<std::size_t>(context.outputs) * context.bands;
    if (info.vectors.size() < stored * context.bands ||
        info.matrices.size() < stored * matrix_size) {
        return Status::InsufficientMemory;
    }
    for (std::size_t r = 0; r < stored; ++r) {
        const std::uint64_t reserved_a = reader.read(3U);
        const std::uint64_t vector_code = reader.read(5U);
        const std::uint64_t reserved_b = reader.read(3U);
        const std::uint64_t matrix_code = reader.read(5U);
        if (reader.overrun()) {
            return Status::TruncatedData;
        }
        if (reserved_a != 0U || reserved_b != 0U) {
            return Status::InvalidCodedData;
        }
        const unsigned vector_bits = vector_code == 0U ? 32U : static_cast<unsigned>(vector_code);
        const unsigned matrix_bits = matrix_code == 0U ? 32U : static_cast<unsigned>(matrix_code);
        for (std::size_t i = 0; i < context.bands; ++i) {
            info.vectors[(r * context.bands) + i] =
                static_cast<std::int32_t>(sign_extend(reader.read(vector_bits), vector_bits));
        }
        for (std::size_t i = 0; i < matrix_size; ++i) {
            info.matrices[(r * matrix_size) + i] =
                static_cast<std::int32_t>(sign_extend(reader.read(matrix_bits), matrix_bits));
        }
    }
    return reader.overrun() ? Status::TruncatedData : Status::Ok;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_SIDE_INFO_AAT_HPP
