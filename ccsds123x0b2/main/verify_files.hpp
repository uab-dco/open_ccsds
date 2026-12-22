// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The side files of an exchanged vector: which tables a header omits, the file that holds them,
// the file of periodic error limit values, and the bit reading that they need. The file of hybrid
// initial accumulator values is NZ numbers of D + gamma0 bits, read with take_numbers(). Tool
// code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_VERIFY_FILES_HPP
#define CCSDS123X0B2_MAIN_VERIFY_FILES_HPP

#include "verify_support.hpp"

namespace verify123 {

/// Reads numbers of a fixed width from a bit string, as the side files hold them.
///
/// @param[in,out] bits the bit string.
/// @param[in] width 1 to 56.
/// @param[in] count how many.
/// @return the numbers as unsigned integers.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the width, then the count
inline std::vector<std::uint64_t> take_numbers(common::BitReader &bits, unsigned width,
                                               std::size_t count) {
    std::vector<std::uint64_t> numbers(count);
    std::ranges::generate(numbers, [&bits, width] { return bits.read_bits(width); });
    return numbers;
}

/// Skips the bits up to the next byte boundary.
inline void to_byte_boundary(common::BitReader &bits) {
    bits.skip_bits(static_cast<unsigned>((8U - bits.bit_position() % 8U) % 8U));
}

/// @return a table element as a two's complement number of `width` bits.
inline std::int32_t take_signed(common::BitReader &bits, unsigned width) {
    return static_cast<std::int32_t>(bits.read_signed_bits(width));
}

/// Which tables a header needs and omits. @req 5.3.3.3.2.1 5.3.3.3.3.1 5.3.3.5.2.1 5.3.3.5.3.1
/// 5.3.4.2.2.1
inline ccsds123::SideInformation omitted_tables(const ccsds123::Parameters &params) {
    const ccsds123::HeaderParams &header = params.header;
    const ccsds123::EncodingParams &encoding = params.encoding;
    ccsds123::SideInformation omitted;
    omitted.weight_init =
        params.predictor.weight_init_method == ccsds123::WeightInitMethod::Custom &&
        !header.weight_init_table_flag;
    omitted.weight_exponent_offsets =
        header.weight_exponent_offset_flag && !header.weight_exponent_offset_table_flag;
    omitted.damping = header.band_varying_damping_flag && !header.damping_table_flag;
    omitted.offsets = header.band_varying_offset_flag && !header.offset_table_flag;
    omitted.accumulator_init = encoding.coder == ccsds123::EntropyCoderType::SampleAdaptive &&
                               !encoding.sample_adaptive.use_accumulator_constant &&
                               !header.accumulator_init_table_flag;
    return omitted;
}

/// Puts the tables of an optional-tables side file into the side information of a header: the
/// omitted tables in header order, each as the header would encode it, filled to a byte boundary.
///
/// @param[in] bytes the side file.
/// @param[in,out] header a header that was read with every table declared supplied.
/// @return whether the file holds exactly the omitted tables.
inline bool apply_optional_tables(const Bytes &bytes, Header &header) {
    const ccsds123::Parameters &params = header.params;
    const ccsds123::SideInformation omitted = omitted_tables(params);
    const std::uint32_t nz = params.image.nz;
    const bool full = params.predictor.mode == ccsds123::PredictionMode::Full;
    const unsigned p = params.predictor.prediction_bands;
    common::BitReader bits(bytes);
    if (omitted.weight_init) {
        const unsigned q = params.predictor.weight_init_resolution;
        for (std::uint32_t z = 0; z < nz; ++z) {
            ccsds123::BandParams &band = header.bands[z];
            if (full) {
                std::ranges::generate(band.directional_weight_init,
                                      [&bits, q] { return take_signed(bits, q); });
            }
            for (unsigned i = 0; i < ccsds123::previous_bands(p, z); ++i) {
                band.central_weight_init[i] = take_signed(bits, q);
            }
        }
        to_byte_boundary(bits);
    }
    if (omitted.weight_exponent_offsets) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            ccsds123::BandParams &band = header.bands[z];
            if (full) {
                band.intra_band_offset = static_cast<std::int8_t>(take_signed(bits, 4U));
            }
            for (unsigned i = 0; i < ccsds123::previous_bands(p, z); ++i) {
                band.inter_band_offset[i] = static_cast<std::int8_t>(take_signed(bits, 4U));
            }
        }
        to_byte_boundary(bits);
    }
    const unsigned theta = params.predictor.representative_resolution;
    if (omitted.damping) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            header.bands[z].damping = static_cast<std::uint8_t>(bits.read_bits(theta));
        }
        to_byte_boundary(bits);
    }
    if (omitted.offsets) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            header.bands[z].offset = static_cast<std::uint8_t>(bits.read_bits(theta));
        }
        to_byte_boundary(bits);
    }
    if (omitted.accumulator_init) {
        for (std::uint32_t z = 0; z < nz; ++z) {
            header.accumulator_table[z] = static_cast<std::uint8_t>(bits.read_bits(4U));
        }
        to_byte_boundary(bits);
    }
    header.supplied = omitted;
    return !bits.overrun() && bits.bit_position() == bits.size_bits();
}

/// Reads the periodic error limit values of a side file: 16-bit big-endian numbers in the order
/// of the compressed image, for every update period the absolute values and then the relative
/// ones (5.4.2.2.2).
///
/// @param[in] bytes the side file.
/// @param[in] params the parameters of the image.
/// @param[out] limits the values.
/// @return whether the file holds exactly as many values as the image.
inline bool side_limits(const Bytes &bytes, const ccsds123::Parameters &params, Limits &limits) {
    limits = {};
    const ccsds123::SequenceParams sequence =
        ccsds123::make_sequence_params(params.image, params.predictor, params.encoding);
    if (!sequence.periodic_update) {
        return bytes.empty();
    }
    const std::size_t absolute = ccsds123::absolute_limits_per_period(sequence);
    const std::size_t relative = ccsds123::relative_limits_per_period(sequence);
    const std::size_t periods = ccsds123::update_period_count(sequence);
    if (bytes.size() != 2U * periods * (absolute + relative)) {
        return false;
    }
    std::size_t at = 0;
    const auto next = [&bytes, &at]() {
        const unsigned value = (unsigned{bytes[at]} << 8U) | bytes[at + 1U];
        at += 2U;
        return static_cast<std::uint16_t>(value);
    };
    for (std::size_t period = 0; period < periods; ++period) {
        for (std::size_t i = 0; i < absolute; ++i) {
            limits.absolute.push_back(next());
        }
        for (std::size_t i = 0; i < relative; ++i) {
            limits.relative.push_back(next());
        }
    }
    return true;
}

} // namespace verify123

#endif // CCSDS123X0B2_MAIN_VERIFY_FILES_HPP
