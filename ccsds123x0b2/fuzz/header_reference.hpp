// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Deliberately simple reference model of the header writer, written from the text of 5.3 of
// CCSDS 123.0-B-2: the header is a list of single bits, every number is turned into binary digits
// by repeated division, and the loops are those that the standard writes out. It shares the
// parameter structures with the library, but none of its helper functions. Test code, not library
// code: the STL is used freely.
#ifndef CCSDS123X0B2_FUZZ_HEADER_REFERENCE_HPP
#define CCSDS123X0B2_FUZZ_HEADER_REFERENCE_HPP

#include <ccsds123x0b2/core/header_params.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace reference123::header {

/// The header as a list of bits.
class Bits {
  public:
    /// "value encoded as a width-bit unsigned binary integer".
    ///
    /// @param[in] value a number below 2^width.
    /// @param[in] width the number of bits.
    void unsigned_integer(std::uint64_t value, unsigned width) {
        std::vector<bool> digits; // least significant first
        for (unsigned i = 0; i < width; ++i) {
            digits.push_back(value % 2U == 1U);
            value /= 2U;
        }
        bits_.insert(bits_.end(), digits.rbegin(), digits.rend());
    }

    /// "value encoded mod 2^width as a width-bit unsigned binary integer".
    ///
    /// @param[in] value any number.
    /// @param[in] width the number of bits.
    void modulo(std::uint64_t value, unsigned width) {
        unsigned_integer(value % (std::uint64_t{1} << width), width);
    }

    /// "value encoded as a width-bit signed two's complement binary integer".
    ///
    /// @param[in] value a width-bit signed integer.
    /// @param[in] width the number of bits.
    void twos_complement(std::int64_t value, unsigned width) {
        const std::int64_t modulus = std::int64_t{1} << width;
        unsigned_integer(static_cast<std::uint64_t>(value < 0 ? value + modulus : value), width);
    }

    /// A one-bit field.
    ///
    /// @param[in] value the bit.
    void flag(bool value) { bits_.push_back(value); }

    /// A reserved field.
    ///
    /// @param[in] width the number of zero bits.
    void reserved(unsigned width) { unsigned_integer(0U, width); }

    /// "fill bits as needed to reach the next byte boundary", all zeros (5.3.1.2).
    void fill() {
        while (bits_.size() % 8U != 0U) {
            bits_.push_back(false);
        }
    }

    /// @return the number of bits.
    [[nodiscard]] std::size_t size() const { return bits_.size(); }

    /// @return the bits as bytes, the first bit most significant.
    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> out((bits_.size() + 7U) / 8U, 0U);
        for (std::size_t i = 0; i < bits_.size(); ++i) {
            if (bits_[i]) {
                out[i / 8U] = static_cast<std::uint8_t>(out[i / 8U] + (128U >> (i % 8U)));
            }
        }
        return out;
    }

  private:
    std::vector<bool> bits_;
};

/// Everything that the header is made of.
struct Parameters {
    const ccsds123::ImageParams &image;
    const ccsds123::PredictorParams &predictor;
    const ccsds123::EncodingParams &encoding;
    const ccsds123::HeaderParams &header;
};

inline bool lossless(const Parameters &p) {
    return p.predictor.fidelity.method == ccsds123::FidelityMethod::Lossless;
}

inline bool full_mode(const Parameters &p) {
    return p.predictor.mode == ccsds123::PredictionMode::Full;
}

/// P*z = min(z, P), equation (18).
inline std::uint32_t previous(const Parameters &p, std::uint32_t z) {
    return std::min<std::uint32_t>(z, p.predictor.prediction_bands);
}

/// Table 5-3.
inline void essential(Bits &out, const Parameters &p) {
    const bool bsq = p.encoding.order == ccsds123::SampleOrder::BandSequential;
    out.unsigned_integer(p.header.user_defined_data, 8);
    out.modulo(p.image.nx, 16);
    out.modulo(p.image.ny, 16);
    out.modulo(p.image.nz, 16);
    out.flag(p.image.signed_samples);
    out.reserved(1);
    out.flag(p.image.dynamic_range > 16);
    out.modulo(p.image.dynamic_range, 4);
    out.flag(bsq);
    if (bsq) {
        out.reserved(16);
    } else {
        out.modulo(p.encoding.interleaving_depth, 16);
    }
    out.reserved(2);
    out.modulo(p.encoding.output_word_size, 3);
    switch (p.encoding.coder) {
    case ccsds123::EntropyCoderType::SampleAdaptive:
        out.unsigned_integer(0b00, 2);
        break;
    case ccsds123::EntropyCoderType::Hybrid:
        out.unsigned_integer(0b01, 2);
        break;
    case ccsds123::EntropyCoderType::BlockAdaptive:
        out.unsigned_integer(0b10, 2);
        break;
    }
    out.reserved(1);
    switch (p.predictor.fidelity.method) {
    case ccsds123::FidelityMethod::Lossless:
        out.unsigned_integer(0b00, 2);
        break;
    case ccsds123::FidelityMethod::AbsoluteOnly:
        out.unsigned_integer(0b01, 2);
        break;
    case ccsds123::FidelityMethod::RelativeOnly:
        out.unsigned_integer(0b10, 2);
        break;
    case ccsds123::FidelityMethod::AbsoluteAndRelative:
        out.unsigned_integer(0b11, 2);
        break;
    }
    out.reserved(2);
    out.unsigned_integer(p.header.supplementary_tables.size(), 4);
}

/// Table 5-4 and 5.3.2.3.2.
inline void supplementary_table(Bits &out, const Parameters &p,
                                const ccsds123::SupplementaryTable &table) {
    const bool is_float = table.type == ccsds123::TableType::Float;
    out.unsigned_integer(static_cast<unsigned>(table.type), 2);
    out.reserved(2);
    out.unsigned_integer(table.purpose, 4);
    out.reserved(1);
    out.unsigned_integer(static_cast<unsigned>(table.structure), 2);
    out.reserved(1);
    out.unsigned_integer(table.user_defined_data, 4);
    if (is_float) {
        out.unsigned_integer(table.significand_bit_depth, 5);
        out.modulo(table.exponent_bit_depth, 3);
        out.unsigned_integer(table.exponent_bias, table.exponent_bit_depth);
    } else {
        out.modulo(table.bit_depth, 5);
    }
    // The elements are given in header order, as the bits of the header: for a float, the sign
    // bit, then the exponent, then the significand.
    std::size_t next = 0;
    const auto element = [&]() {
        const std::uint64_t value = table.elements[next++];
        if (is_float) {
            const std::uint64_t significands = std::uint64_t{1} << table.significand_bit_depth;
            const std::uint64_t exponents = std::uint64_t{1} << table.exponent_bit_depth;
            out.unsigned_integer(value / significands / exponents, 1);
            out.unsigned_integer(value / significands % exponents, table.exponent_bit_depth);
            out.unsigned_integer(value % significands, table.significand_bit_depth);
        } else {
            out.unsigned_integer(value, table.bit_depth);
        }
    };
    switch (table.structure) {
    case ccsds123::TableStructure::ZeroDimensional:
        element();
        break;
    case ccsds123::TableStructure::OneDimensional:
        for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
            element();
        }
        break;
    case ccsds123::TableStructure::TwoDimensionalZx:
        for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
            for (std::uint32_t x = 0; x <= p.image.nx - 1; ++x) {
                element();
            }
        }
        break;
    case ccsds123::TableStructure::TwoDimensionalYx:
        for (std::uint32_t y = 0; y <= p.image.ny - 1; ++y) {
            for (std::uint32_t x = 0; x <= p.image.nx - 1; ++x) {
                element();
            }
        }
        break;
    }
    out.fill();
}

/// 5.3.2.
inline void image_metadata(Bits &out, const Parameters &p) {
    essential(out, p);
    for (std::size_t i = 0; i < p.header.supplementary_tables.size(); ++i) {
        supplementary_table(out, p, p.header.supplementary_tables[i]);
    }
}

/// Table 5-6.
inline void primary(Bits &out, const Parameters &p) {
    const ccsds123::PredictorParams &q = p.predictor;
    const bool custom = q.weight_init_method == ccsds123::WeightInitMethod::Custom;
    out.reserved(1);
    out.flag(p.header.sample_representative_flag);
    out.unsigned_integer(q.prediction_bands, 4);
    out.flag(!full_mode(p));
    out.flag(p.header.weight_exponent_offset_flag);
    switch (q.local_sum_type) {
    case ccsds123::LocalSumType::WideNeighbor:
        out.unsigned_integer(0b00, 2);
        break;
    case ccsds123::LocalSumType::NarrowNeighbor:
        out.unsigned_integer(0b01, 2);
        break;
    case ccsds123::LocalSumType::WideColumn:
        out.unsigned_integer(0b10, 2);
        break;
    case ccsds123::LocalSumType::NarrowColumn:
        out.unsigned_integer(0b11, 2);
        break;
    }
    out.modulo(q.register_size, 6);
    out.unsigned_integer(q.weight_resolution - 4U, 4);
    out.unsigned_integer(q.update_interval_log2 - 4U, 4);
    out.unsigned_integer(static_cast<unsigned>(q.update_exponent_initial + 6), 4);
    out.unsigned_integer(static_cast<unsigned>(q.update_exponent_final + 6), 4);
    out.flag(p.header.weight_exponent_offset_table_flag);
    out.flag(custom);
    out.flag(p.header.weight_init_table_flag);
    if (custom) {
        out.unsigned_integer(q.weight_init_resolution, 5);
    } else {
        out.reserved(5);
    }
}

/// 5.3.3.3.
inline void weight_tables(Bits &out, const Parameters &p) {
    if (p.header.weight_init_table_flag) {
        const unsigned resolution = p.predictor.weight_init_resolution;
        for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
            // Lambda_z has the components of the weight vector of 4.6.2, C_z of them.
            std::vector<std::int64_t> lambda;
            if (full_mode(p)) {
                for (std::size_t j = 0; j < 3; ++j) {
                    lambda.push_back(p.predictor.bands[z].directional_weight_init.at(j));
                }
            }
            for (std::uint32_t i = 1; i <= previous(p, z); ++i) {
                lambda.push_back(p.predictor.bands[z].central_weight_init.at(i - 1));
            }
            for (const std::int64_t component : lambda) {
                out.twos_complement(component, resolution);
            }
        }
        out.fill();
    }
    if (p.header.weight_exponent_offset_table_flag) {
        for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
            if (full_mode(p)) {
                out.twos_complement(p.predictor.bands[z].intra_band_offset, 4);
            }
            for (std::uint32_t i = 1; i <= previous(p, z); ++i) {
                out.twos_complement(p.predictor.bands[z].inter_band_offset.at(i - 1), 4);
            }
        }
        out.fill();
    }
}

/// Tables 5-10 and 5-11 and their Values Subblocks.
inline void error_limit_block(Bits &out, const Parameters &p,
                              const ccsds123::ErrorLimitParams &limits, bool relative) {
    const bool band_dependent = limits.assignment == ccsds123::ErrorLimitAssignment::BandDependent;
    out.reserved(1);
    out.flag(band_dependent);
    out.reserved(2);
    out.modulo(limits.bit_depth, 4);
    if (p.predictor.fidelity.periodic_update) {
        return;
    }
    if (band_dependent) {
        for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
            const ccsds123::BandParams &band = p.predictor.bands[z];
            out.unsigned_integer(relative ? band.relative_error_limit : band.absolute_error_limit,
                                 limits.bit_depth);
        }
    } else {
        out.unsigned_integer(limits.constant, limits.bit_depth);
    }
    out.fill();
}

/// 5.3.3.4.
inline void quantization(Bits &out, const Parameters &p) {
    if (lossless(p)) {
        return;
    }
    const ccsds123::FidelityParams &fidelity = p.predictor.fidelity;
    if (p.encoding.order != ccsds123::SampleOrder::BandSequential) {
        out.reserved(1);
        out.flag(fidelity.periodic_update);
        out.reserved(2);
        if (fidelity.periodic_update) {
            out.unsigned_integer(fidelity.update_period_exponent, 4);
        } else {
            out.reserved(4);
        }
    }
    if (fidelity.method == ccsds123::FidelityMethod::AbsoluteOnly ||
        fidelity.method == ccsds123::FidelityMethod::AbsoluteAndRelative) {
        error_limit_block(out, p, fidelity.absolute, false);
    }
    if (fidelity.method == ccsds123::FidelityMethod::RelativeOnly ||
        fidelity.method == ccsds123::FidelityMethod::AbsoluteAndRelative) {
        error_limit_block(out, p, fidelity.relative, true);
    }
}

/// 5.3.3.5.
inline void sample_representative(Bits &out, const Parameters &p) {
    if (!p.header.sample_representative_flag) {
        return;
    }
    const unsigned theta = p.predictor.representative_resolution;
    out.reserved(5);
    out.unsigned_integer(theta, 3);
    out.reserved(1);
    out.flag(p.header.band_varying_damping_flag);
    out.flag(p.header.damping_table_flag);
    out.reserved(1);
    if (p.header.band_varying_damping_flag) {
        out.reserved(4);
    } else {
        out.unsigned_integer(p.predictor.bands[0].damping, 4);
    }
    out.reserved(1);
    out.flag(p.header.band_varying_offset_flag);
    out.flag(p.header.offset_table_flag);
    out.reserved(1);
    if (p.header.band_varying_offset_flag) {
        out.reserved(4);
    } else {
        out.unsigned_integer(p.predictor.bands[0].offset, 4);
    }
    if (p.header.damping_table_flag) {
        for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
            out.unsigned_integer(p.predictor.bands[z].damping, theta);
        }
        out.fill();
    }
    if (p.header.offset_table_flag) {
        for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
            out.unsigned_integer(p.predictor.bands[z].offset, theta);
        }
        out.fill();
    }
}

/// Tables 5-13, 5-14 and 5-15.
inline void entropy_coder_metadata(Bits &out, const Parameters &p) {
    const ccsds123::EncodingParams &e = p.encoding;
    if (e.coder == ccsds123::EntropyCoderType::SampleAdaptive) {
        out.modulo(e.sample_adaptive.unary_length_limit, 5);
        out.unsigned_integer(e.sample_adaptive.rescaling_counter_size - 4U, 3);
        out.modulo(e.sample_adaptive.initial_count_exponent, 3);
        if (e.sample_adaptive.use_accumulator_constant) {
            out.unsigned_integer(e.sample_adaptive.accumulator_constant, 4);
        } else {
            out.unsigned_integer(0b1111, 4);
        }
        out.flag(p.header.accumulator_init_table_flag);
        if (p.header.accumulator_init_table_flag) {
            for (std::uint32_t z = 0; z <= p.image.nz - 1; ++z) {
                out.unsigned_integer(e.sample_adaptive.accumulator_table[z], 4);
            }
            out.fill();
        }
    } else if (e.coder == ccsds123::EntropyCoderType::Hybrid) {
        out.modulo(e.hybrid.unary_length_limit, 5);
        out.unsigned_integer(e.hybrid.rescaling_counter_size - 4U, 3);
        out.modulo(e.hybrid.initial_count_exponent, 3);
        out.reserved(5);
    } else {
        out.reserved(1);
        switch (e.block_adaptive.block_size) {
        case 8:
            out.unsigned_integer(0b00, 2);
            break;
        case 16:
            out.unsigned_integer(0b01, 2);
            break;
        case 32:
            out.unsigned_integer(0b10, 2);
            break;
        default:
            out.unsigned_integer(0b11, 2);
            break;
        }
        out.flag(e.block_adaptive.restricted_code_options && p.image.dynamic_range <= 4);
        out.modulo(e.block_adaptive.reference_sample_interval, 12);
    }
}

/// The whole header, table 5-1.
///
/// @param[in] p valid parameters.
/// @return its bytes.
[[nodiscard]] inline std::vector<std::uint8_t> encode(const Parameters &p) {
    Bits out;
    image_metadata(out, p);
    primary(out, p);
    weight_tables(out, p);
    quantization(out, p);
    sample_representative(out, p);
    entropy_coder_metadata(out, p);
    return out.bytes();
}

/// @param[in] p valid parameters.
/// @return the number of bytes of the Image Metadata part.
[[nodiscard]] inline std::size_t image_metadata_size(const Parameters &p) {
    Bits out;
    image_metadata(out, p);
    return out.size() / 8U;
}

} // namespace reference123::header

#endif // CCSDS123X0B2_FUZZ_HEADER_REFERENCE_HPP
