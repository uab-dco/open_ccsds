// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
// SPDX-License-Identifier: Apache-2.0 OR BSD-3-Clause
#ifndef CCSDS122X1B1_CORE_SIDE_INFO_POT_HPP
#define CCSDS122X1B1_CORE_SIDE_INFO_POT_HPP

// Hardware-ready core (C++17). The POT side information part of the header of a collection
// (5.4.4.3): the first piece (table 5-3), the second piece with, for every region of the
// collection, the NZ nominal means and the NZ - 1 pairs (B, C) (table 5-4), and, in stable mode,
// the third piece with the flips of the last region (table 5-5).
//
// The transform keeps the pairs by operation, in the order in which the operations run
// (PotSideInfo); the header lists them by the output sequence that the operation produces, R(1),
// R(2), ... (table 5-4): `build_detail_index` of pot_plan.hpp is the map. A pair is written as E =
// 2C + (1 - B)/2 in Omega bits, two's complement (the Omega - 1 bits of C, then the sign bit of B).
// The writer takes the means as they are (any m is allowed, 4.5.3.3.2); each must fit n + U bits.

#include <ccsds122x1b1/core/array_view.hpp>
#include <ccsds122x1b1/core/bit_io.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/limits.hpp>
#include <ccsds122x1b1/core/pairwise_weights.hpp>
#include <ccsds122x1b1/core/pot_plan.hpp>
#include <ccsds122x1b1/core/pot_region.hpp>
#include <ccsds122x1b1/core/rounding.hpp>
#include <ccsds122x1b1/core/status.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ccsds122x1 {

/// What the reader of the side information knows before the header: NZ, n + U and the sign.
struct PotSideContext {
    std::uint32_t bands = 1; ///< NZ
    unsigned mean_bits = 1;  ///< n + U, the bit depth of a nominal mean, 1 to 31 (kMaxMeanBits)
    bool is_signed = false;  ///< whether the input samples are signed
};

/// What the first piece of the side information says (table 5-3).
struct PotSideFields {
    unsigned region_height = 1;            ///< F: 1, 2, 4, 8, 16 or 32
    unsigned omega = kMinOmega;            ///< 9 to 16
    FlipMode flip_mode = FlipMode::Bypass; ///< bypass or stable
    std::uint32_t regions = 1;             ///< K, or K' for the last collection: 1 to 65535
};

/// The values of the second and third pieces, for the regions of one collection, in caller memory.
/// The pairs are by operation, in the order in which the operations run (`PotSideInfo`): b and c
/// have regions x (NZ - 1) values, b[r * (NZ - 1) + k].
struct PotCollectionInfo {
    ArrayView<std::int64_t> means;      ///< regions x NZ nominal means
    ArrayView<std::int32_t> b;          ///< regions x (NZ - 1) values of B
    ArrayView<std::int32_t> c;          ///< regions x (NZ - 1) values of C
    ArrayView<std::uint8_t> last_flips; ///< NZ - 1 flips of the last region (stable mode)
};

/// Largest width of a nominal mean: n + U with n up to 16 and U up to 15 (1.7.2.3.2.2, 3.2.1).
inline constexpr unsigned kMaxMeanBits = kMaxBitDepth + kMaxShift;

namespace internal {

/// @param[in] code a value of the 3-bit field Region Height.
/// @return the height F that it stands for, or 0 when the field is not 0 to 5.
[[nodiscard]] constexpr unsigned region_height_from_code(std::uint64_t code) noexcept {
    return code <= 5U ? (1U << static_cast<unsigned>(code)) : 0U;
}

/// @param[in] region_height F, 1, 2, 4, 8, 16 or 32.
/// @return log2(F).
[[nodiscard]] constexpr unsigned region_height_code(unsigned region_height) noexcept {
    unsigned code = 0U;
    while ((1U << code) < region_height) {
        ++code;
    }
    return code;
}

/// @param[in] context NZ, n + U and the sign.
/// @return whether the context is possible: NZ is at least 1 (1.7.2.3.1.3; the number of pairs
///         NZ - 1 would underflow for 0), and the width of a mean is possible: n is at least 1
///         (1.7.2.3.2.2), so n + U is at least 1, and it is at most 31.
[[nodiscard]] constexpr bool is_valid_context(const PotSideContext &context) noexcept {
    return context.bands >= kMinBands && context.mean_bits >= 1U &&
           context.mean_bits <= kMaxMeanBits;
}

/// Asserts the memory of a collection.
///
/// @param[in] bands NZ.
/// @param[in] regions the number of regions.
/// @param[in] info the memory.
inline void assert_pot_info_memory([[maybe_unused]] std::uint32_t bands,
                                   [[maybe_unused]] std::uint32_t regions,
                                   [[maybe_unused]] const PotCollectionInfo &info) noexcept {
    [[maybe_unused]] const std::size_t operations = bands - 1U;
    assert(info.means.size() >= static_cast<std::size_t>(regions) * bands);
    assert(info.b.size() >= static_cast<std::size_t>(regions) * operations &&
           info.c.size() >= info.b.size());
    assert(info.last_flips.size() >= operations);
}

} // namespace internal

/// @req 5.4.4.3
/// @param[in] context NZ, n + U and the sign.
/// @param[in] fields the first piece.
/// @return the length of the whole side information, in bits.
[[nodiscard]] constexpr std::uint64_t pot_side_info_bits(const PotSideContext &context,
                                                         const PotSideFields &fields) noexcept {
    const std::uint64_t first = 16U + 3U + 3U + 1U + 1U;
    const std::uint64_t per_region =
        (static_cast<std::uint64_t>(context.bands) * context.mean_bits) +
        (static_cast<std::uint64_t>(context.bands - 1U) * fields.omega);
    const std::uint64_t third = fields.flip_mode == FlipMode::Stable ? context.bands - 1U : 0U;
    return first + (fields.regions * per_region) + third;
}

/// Writes the side information of one collection.
///
/// @req 5.4.4.3 Tables 5-3, 5-4 and 5-5
/// @param[in,out] writer the header being written.
/// @param[in] context NZ, n + U and the sign.
/// @param[in] fields the first piece. K must be 1 to 65535, F a power of two up to 32, Omega 9
/// to 16.
/// @param[in] detail_index the result of build_detail_index() for the plan.
/// @param[in] info the means and pairs of the regions, and the last flips.
/// @return Ok, or InvalidParameter when NZ or the width n + U of the context, a field, a mean, a B
///         or a C is not allowed (nothing is written). A writer that runs out of memory reports it
///         through BitWriter::overflowed().
inline Status write_pot_side_info(BitWriter &writer, const PotSideContext &context,
                                  const PotSideFields &fields,
                                  ArrayView<const std::uint32_t> detail_index,
                                  const PotCollectionInfo &info) noexcept {
    if (!internal::is_valid_context(context) || fields.regions < 1U ||
        fields.regions > kMaxRegionsPerCollection ||
        validate_region_height(fields.region_height) != Status::Ok ||
        !is_valid_omega(fields.omega)) {
        return Status::InvalidParameter;
    }
    internal::assert_pot_info_memory(context.bands, fields.regions, info);
    const std::size_t operations = context.bands - 1U;
    for (std::size_t i = 0; i < static_cast<std::size_t>(fields.regions) * context.bands; ++i) {
        const std::int64_t m = info.means[i];
        const bool fits =
            context.is_signed
                ? fits_signed_field(m, context.mean_bits)
                : (m >= 0 && (static_cast<std::uint64_t>(m) >> context.mean_bits) == 0U);
        if (!fits) {
            return Status::InvalidParameter;
        }
    }
    for (std::size_t i = 0; i < static_cast<std::size_t>(fields.regions) * operations; ++i) {
        if (validate_pairwise_params(fields.omega, info.b[i], info.c[i]) != Status::Ok) {
            return Status::InvalidParameter;
        }
    }
    writer.write(fields.regions, 16U);
    writer.write(internal::region_height_code(fields.region_height), 3U);
    writer.write(fields.omega - kMinOmega, 3U);
    writer.write(fields.flip_mode == FlipMode::Stable ? 1U : 0U, 1U);
    writer.write(0U, 1U); // reserved
    for (std::uint32_t r = 0; r < fields.regions; ++r) {
        for (std::uint32_t z = 0; z < context.bands; ++z) {
            const std::int64_t m = info.means[(static_cast<std::size_t>(r) * context.bands) + z];
            writer.write(to_field(m, context.mean_bits), context.mean_bits);
        }
        for (std::uint32_t z = 1; z < context.bands;
             ++z) { // the pairs in the order R(1), R(2), ...
            const std::size_t at = (static_cast<std::size_t>(r) * operations) + detail_index[z];
            const std::int64_t e =
                (2 * static_cast<std::int64_t>(info.c[at])) + ((1 - info.b[at]) / 2);
            writer.write(to_field(e, fields.omega), fields.omega);
        }
    }
    if (fields.flip_mode == FlipMode::Stable) {
        for (std::uint32_t z = 1; z < context.bands; ++z) {
            writer.write(info.last_flips[detail_index[z]] != 0U ? 1U : 0U, 1U);
        }
    }
    return Status::Ok;
}

/// Reads the side information of one collection.
///
/// @req 5.4.4.3 Tables 5-3, 5-4 and 5-5
/// @param[in,out] reader the header being read.
/// @param[in] context NZ, n + U and the sign.
/// @param[in] detail_index the result of build_detail_index() for the plan.
/// @param[out] fields the first piece.
/// @param[out] info the means and pairs, by operation, and the last flips (stable mode: else
///             they are set to zero); its memory must hold fields.regions regions.
/// @return Ok; InvalidParameter when NZ is 0 or the width n + U of the context is not 1 to 31
///         (nothing is read; a header whose NZ, n and U are valid never gives that); TruncatedData
///         when the data ends; InvalidCodedData for a reserved bit that is not zero, a Region
///         Height of 6 or 7, or K = 0 (this implementation does not accept K above 65535, so the
///         field cannot mean 65536); InsufficientMemory when `info` is too small.
inline Status read_pot_side_info(BitReader &reader, const PotSideContext &context,
                                 ArrayView<const std::uint32_t> detail_index, PotSideFields &fields,
                                 const PotCollectionInfo &info) noexcept {
    if (!internal::is_valid_context(context)) {
        return Status::InvalidParameter;
    }
    const std::uint64_t regions = reader.read(16U);
    const unsigned height = internal::region_height_from_code(reader.read(3U));
    const std::uint64_t omega_code = reader.read(3U);
    const std::uint64_t flip_bit = reader.read(1U);
    const std::uint64_t reserved = reader.read(1U);
    if (reader.overrun()) {
        return Status::TruncatedData;
    }
    if (reserved != 0U || height == 0U || regions == 0U) {
        return Status::InvalidCodedData;
    }
    fields.regions = static_cast<std::uint32_t>(regions);
    fields.region_height = height;
    fields.omega = kMinOmega + static_cast<unsigned>(omega_code);
    fields.flip_mode = flip_bit != 0U ? FlipMode::Stable : FlipMode::Bypass;
    const std::size_t operations = context.bands - 1U;
    if (info.means.size() < regions * context.bands || info.b.size() < regions * operations ||
        info.c.size() < regions * operations || info.last_flips.size() < operations) {
        return Status::InsufficientMemory;
    }
    for (std::uint32_t r = 0; r < fields.regions; ++r) {
        for (std::uint32_t z = 0; z < context.bands; ++z) {
            const std::uint64_t raw = reader.read(context.mean_bits);
            info.means[(static_cast<std::size_t>(r) * context.bands) + z] =
                context.is_signed ? sign_extend(raw, context.mean_bits)
                                  : static_cast<std::int64_t>(raw);
        }
        for (std::uint32_t z = 1; z < context.bands; ++z) {
            const std::int64_t e = sign_extend(reader.read(fields.omega), fields.omega);
            const std::size_t at = (static_cast<std::size_t>(r) * operations) + detail_index[z];
            info.b[at] = (e % 2 != 0) ? -1 : 1; // the sign bit of B
            info.c[at] = static_cast<std::int32_t>(floor_shift_right(e, 1U));
        }
    }
    for (std::size_t k = 0; k < operations; ++k) {
        info.last_flips[k] = 0U;
    }
    if (fields.flip_mode == FlipMode::Stable) {
        for (std::uint32_t z = 1; z < context.bands; ++z) {
            info.last_flips[detail_index[z]] = static_cast<std::uint8_t>(reader.read(1U));
        }
    }
    return reader.overrun() ? Status::TruncatedData : Status::Ok;
}

} // namespace ccsds122x1

#endif // CCSDS122X1B1_CORE_SIDE_INFO_POT_HPP
