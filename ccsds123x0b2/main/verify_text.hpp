// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Compares the text descriptions that come with external vectors with what the library reads from
// the compressed image: lines "name = value" about the header, and one text file per
// supplementary information table. Tool code: the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_VERIFY_TEXT_HPP
#define CCSDS123X0B2_MAIN_VERIFY_TEXT_HPP

#include "verify_support.hpp"

#include <cmath>
#include <cstdlib>

namespace verify123 {

/// @param[in] text any text.
/// @return the text without the white space around it.
inline std::string trimmed(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1U));
}

/// @param[in] text any text.
/// @param[in] separator a character.
/// @return the pieces between the separators.
inline std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> pieces;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find(separator, start), text.size());
        pieces.emplace_back(text.substr(start, end - start));
        start = end + 1U;
    }
    return pieces;
}

/// @param[in] text lines "name = value"; other lines are ignored.
/// @return the values by name.
inline std::map<std::string, std::string> named_values(const std::string &text) {
    std::map<std::string, std::string> values;
    for (const std::string &line : split(text, '\n')) {
        const std::size_t equals = line.find('=');
        if (equals != std::string::npos) {
            values[trimmed(std::string_view(line).substr(0, equals))] =
                trimmed(std::string_view(line).substr(equals + 1U));
        }
    }
    return values;
}

/// Numbers separated by commas, as the header descriptions write a vector.
class List {
  public:
    template <typename Number> void add(Number number) {
        text_ += (text_.empty() ? "" : ",") + std::to_string(number);
    }
    [[nodiscard]] const std::string &text() const { return text_; }

  private:
    std::string text_;
};

/// The values of a header under the names of the header descriptions. A name maps to nothing when
/// the header does not carry the value.
class HeaderNames {
  public:
    /// @param[in] header a header that was read.
    explicit HeaderNames(const Header &header) : header_(header), params_(header.params) {
        add_image();
        add_predictor();
        weight_tables();
        if (params_.predictor.fidelity.method != ccsds123::FidelityMethod::Lossless) {
            quantization();
        }
        representatives();
        add_coder();
    }

    /// @return the values by name; an empty optional is a value that is not to be compared.
    [[nodiscard]] const std::map<std::string, std::optional<std::string>> &values() const {
        return values_;
    }

  private:
    template <typename Number> void put(const std::string &name, Number number) {
        values_[name] = std::to_string(static_cast<long long>(number));
    }
    void flag(const std::string &name, bool value) { put(name, value ? 1 : 0); }

    void add_image() {
        const ccsds123::ImageParams &image = params_.image;
        const ccsds123::EncodingParams &encoding = params_.encoding;
        put("user_defined_data", params_.header.user_defined_data);
        put("large_n_x", image.nx);
        put("large_n_y", image.ny);
        put("large_n_z", image.nz);
        flag("sample_type", image.signed_samples);
        put("large_d", image.dynamic_range);
        put("sample_encoding_order", static_cast<int>(encoding.order));
        if (encoding.order == ccsds123::SampleOrder::BandInterleaved) {
            put("large_m", encoding.interleaving_depth);
        } else {
            values_["large_m"] = std::nullopt; // the header field is all zeros with BSQ
        }
        put("large_b", encoding.output_word_size);
        put("entropy_coder_type", static_cast<int>(encoding.coder));
        put("quantizer_fidelity_control_method",
            static_cast<int>(params_.predictor.fidelity.method));
        const auto &tables = params_.header.supplementary_tables;
        put("supplementary_information_table_count", tables.size());
        for (std::size_t i = 0; i < tables.size(); ++i) {
            table_description("supplementary_information_table_headers[" + std::to_string(i) + "].",
                              tables[i]);
        }
    }

    void table_description(const std::string &prefix, const ccsds123::SupplementaryTable &table) {
        put(prefix + "table_type", static_cast<int>(table.type));
        put(prefix + "table_purpose", table.purpose);
        put(prefix + "table_structure", static_cast<int>(table.structure));
        put(prefix + "supplementary_user_defined_data", table.user_defined_data);
        if (table.type == ccsds123::TableType::Float) {
            put(prefix + "large_d_large_f", table.significand_bit_depth);
            put(prefix + "large_d_large_e", table.exponent_bit_depth);
            put(prefix + "beta", table.exponent_bias);
        } else {
            put(prefix + "large_d_large_i", table.bit_depth);
        }
    }

    void add_predictor() {
        const ccsds123::PredictorParams &predictor = params_.predictor;
        flag("sample_representative_flag", params_.header.sample_representative_flag);
        put("large_p", predictor.prediction_bands);
        put("prediction_mode", static_cast<int>(predictor.mode));
        flag("weight_exponent_offset_flag", params_.header.weight_exponent_offset_flag);
        put("local_sum_type", static_cast<int>(predictor.local_sum_type));
        put("large_r", predictor.register_size);
        put("large_omega", predictor.weight_resolution);
        put("log_two_t_inc", predictor.update_interval_log2);
        put("v_min", predictor.update_exponent_initial);
        put("v_max", predictor.update_exponent_final);
        flag("weight_exponent_offset_table_flag", params_.header.weight_exponent_offset_table_flag);
        put("weight_initialization_method", static_cast<int>(predictor.weight_init_method));
        flag("weight_initialization_table_flag", params_.header.weight_init_table_flag);
        const bool custom = predictor.weight_init_method == ccsds123::WeightInitMethod::Custom;
        put("large_q", custom ? predictor.weight_init_resolution : 0);
    }

    void weight_tables() {
        const ccsds123::PredictorParams &predictor = params_.predictor;
        const bool full = predictor.mode == ccsds123::PredictionMode::Full;
        List initial;
        List offsets;
        for (std::uint32_t z = 0; z < params_.image.nz; ++z) {
            const ccsds123::BandParams &band = header_.bands[z];
            if (full) {
                for (const std::int32_t component : band.directional_weight_init) {
                    initial.add(component);
                }
                offsets.add(static_cast<int>(band.intra_band_offset));
            }
            const unsigned previous = ccsds123::previous_bands(predictor.prediction_bands, z);
            for (unsigned i = 0; i < previous; ++i) {
                initial.add(band.central_weight_init[i]);
                offsets.add(static_cast<int>(band.inter_band_offset[i]));
            }
        }
        if (predictor.weight_init_method == ccsds123::WeightInitMethod::Custom) {
            values_["large_lambda_vector"] = initial.text();
        }
        if (params_.header.weight_exponent_offset_flag) {
            values_["zeta_vector"] = offsets.text();
        }
    }

    void quantization() {
        const ccsds123::FidelityParams &fidelity = params_.predictor.fidelity;
        const bool absolute = ccsds123::uses_absolute_limits(fidelity.method);
        const bool relative = ccsds123::uses_relative_limits(fidelity.method);
        if (params_.encoding.order == ccsds123::SampleOrder::BandInterleaved) {
            flag("periodic_updating_flag", fidelity.periodic_update);
            put("u", fidelity.periodic_update ? fidelity.update_period_exponent : 0);
        }
        error_limits("absolute", "large_d_large_a", "a_vector", fidelity.absolute, absolute,
                     &ccsds123::BandParams::absolute_error_limit);
        error_limits("relative", "large_d_large_r", "r_vector", fidelity.relative, relative,
                     &ccsds123::BandParams::relative_error_limit);
    }

    void error_limits(const std::string &kind, const std::string &depth_name,
                      const std::string &vector_name, const ccsds123::ErrorLimitParams &limits,
                      bool used, std::uint16_t ccsds123::BandParams::*of_band) {
        const std::string assignment = kind + "_error_limit_assignment_method";
        if (!used) {
            values_[assignment] = std::nullopt;
            values_[depth_name] = std::nullopt;
            values_[vector_name] = std::nullopt;
            return;
        }
        put(assignment, static_cast<int>(limits.assignment));
        put(depth_name, limits.bit_depth);
        if (params_.predictor.fidelity.periodic_update) {
            values_[vector_name] = std::nullopt; // the values are in the body
        } else {
            // The descriptions give one value per band, also for the one constant A* or R*.
            const bool per_band =
                limits.assignment == ccsds123::ErrorLimitAssignment::BandDependent;
            List list;
            for (std::uint32_t z = 0; z < params_.image.nz; ++z) {
                list.add(per_band ? header_.bands[z].*of_band : limits.constant);
            }
            values_[vector_name] = list.text();
        }
    }

    void representatives() {
        const ccsds123::HeaderParams &header = params_.header;
        if (!header.sample_representative_flag) {
            put("large_theta", 0);
            return;
        }
        put("large_theta", params_.predictor.representative_resolution);
        flag("band_varying_damping_flag", header.band_varying_damping_flag);
        flag("damping_table_flag", header.damping_table_flag);
        flag("band_varying_offset_flag", header.band_varying_offset_flag);
        flag("offset_table_flag", header.offset_table_flag);
        List damping;
        List offset;
        for (std::uint32_t z = 0; z < params_.image.nz; ++z) {
            damping.add(static_cast<int>(header_.bands[z].damping));
            offset.add(static_cast<int>(header_.bands[z].offset));
        }
        values_["phi_vector"] = damping.text();
        values_["psi_vector"] = offset.text();
    }

    void add_coder() {
        const ccsds123::EncodingParams &encoding = params_.encoding;
        if (encoding.coder == ccsds123::EntropyCoderType::SampleAdaptive) {
            const ccsds123::SampleAdaptiveParams &coder = encoding.sample_adaptive;
            put("large_u_max", coder.unary_length_limit);
            put("gamma_star", coder.rescaling_counter_size);
            put("gamma_0", coder.initial_count_exponent);
            flag("band_varying_k_flag", !coder.use_accumulator_constant);
            flag("accumulator_initialization_table_flag",
                 params_.header.accumulator_init_table_flag);
            List list;
            for (std::uint32_t z = 0; z < params_.image.nz; ++z) {
                list.add(static_cast<int>(coder.use_accumulator_constant
                                              ? coder.accumulator_constant
                                              : header_.accumulator_table[z]));
            }
            values_["k_prime_prime_vector"] = list.text();
        } else if (encoding.coder == ccsds123::EntropyCoderType::Hybrid) {
            put("large_u_max", encoding.hybrid.unary_length_limit);
            put("gamma_star", encoding.hybrid.rescaling_counter_size);
            put("gamma_0", encoding.hybrid.initial_count_exponent);
        } else {
            put("large_j", encoding.block_adaptive.block_size);
            flag("restricted_code_options_flag", encoding.block_adaptive.restricted_code_options);
            put("r", encoding.block_adaptive.reference_sample_interval);
        }
    }

    const Header &header_;
    const ccsds123::Parameters &params_;
    std::map<std::string, std::optional<std::string>> values_;
};

/// Compares a header description with a header that was read. Names that the description gives and
/// the header does not carry are counted as notes.
///
/// @param[in] text the description.
/// @param[in] header the header, read with its side information.
/// @param[in] omitted names of vectors whose values the caller does not know, because the header
///            omits their table and no file gives it.
/// @param[in,out] report receives notes about names that are not compared.
/// @return an empty string when every compared value agrees, else the first difference.
inline std::string compare_header_text(const std::string &text, const Header &header,
                                       const std::set<std::string> &omitted, Report &report) {
    const HeaderNames names(header);
    const std::map<std::string, std::string> described = named_values(text);
    std::string first_difference;
    for (const auto &[name, value] : described) {
        const auto found = names.values().find(name);
        if (found == names.values().end()) {
            report.note("header text, name that the header does not carry here: " + name);
            continue;
        }
        const std::optional<std::string> &ours = found->second;
        if (!ours.has_value() || omitted.contains(name)) {
            continue;
        }
        if (*ours != value && first_difference.empty()) {
            first_difference = name + ": text has " + value.substr(0, 60) + ", header has " +
                               (*ours).substr(0, 60);
        }
    }
    for (const auto &[name, ours] : names.values()) {
        if (ours.has_value() && !described.contains(name) && first_difference.empty()) {
            first_difference = name + " is not in the text";
        }
    }
    return first_difference;
}

/// @param[in] table a table.
/// @param[in] pattern the header bit pattern of an element.
/// @param[in] text how the description writes the element.
/// @return whether they are the same value. @req 3.5.2.3
inline bool same_element(const ccsds123::SupplementaryTable &table, std::uint32_t pattern,
                         const std::string &text) {
    if (table.type == ccsds123::TableType::UnsignedInteger) {
        return text == std::to_string(pattern);
    }
    if (table.type == ccsds123::TableType::SignedInteger) {
        const std::int64_t half = std::int64_t{1} << (table.bit_depth - 1U);
        const std::int64_t value =
            std::int64_t{pattern} - (std::int64_t{pattern} >= half ? 2 * half : 0);
        return text == std::to_string(value);
    }
    const unsigned fraction_bits = table.significand_bit_depth;
    const std::uint32_t fraction = pattern & ((std::uint32_t{1} << fraction_bits) - 1U);
    const std::uint32_t exponent_mask = (std::uint32_t{1} << table.exponent_bit_depth) - 1U;
    const std::uint32_t exponent = (pattern >> fraction_bits) & exponent_mask;
    const bool negative = (pattern >> (fraction_bits + table.exponent_bit_depth)) != 0U;
    if (exponent == exponent_mask) {
        std::string expected = negative ? "-" : "";
        if (fraction == 0U) {
            expected += "INF";
        } else {
            std::array<char, 16> digits{};
            const auto end =
                std::to_chars(digits.data(), digits.data() + digits.size(), fraction, 16).ptr;
            expected += "NAN(0x" + std::string(digits.data(), end) + ")";
        }
        return text == expected;
    }
    const int bias = static_cast<int>(table.exponent_bias);
    const double scale =
        std::ldexp(static_cast<double>(fraction), -static_cast<int>(fraction_bits));
    const double magnitude = exponent == 0U
                                 ? std::ldexp(scale, 1 - bias)
                                 : std::ldexp(1.0 + scale, static_cast<int>(exponent) - bias);
    char *end = nullptr;
    const double described = std::strtod(text.c_str(), &end);
    return !text.empty() && *end == '\0' && std::signbit(described) == negative &&
           std::fabs(described) == magnitude;
}

/// Compares the text of a supplementary information table: one line per band or frame, with the
/// values of a line separated by commas in order of increasing x; a table of one dimension has one
/// value per line.
///
/// @param[in] text the description.
/// @param[in] table the table that was read.
/// @return an empty string when they agree, else the first difference.
inline std::string compare_table_text(const std::string &text,
                                      const ccsds123::SupplementaryTable &table) {
    std::size_t index = 0;
    for (const std::string &line : split(text, '\n')) {
        if (trimmed(line).empty()) {
            continue;
        }
        for (const std::string &element : split(line, ',')) {
            if (index >= table.elements.size()) {
                return "the text has more elements than the table";
            }
            if (!same_element(table, table.elements[index], trimmed(element))) {
                return "element " + std::to_string(index) + ": text has " + trimmed(element) +
                       ", header pattern is " + std::to_string(table.elements[index]);
            }
            ++index;
        }
    }
    if (index != table.elements.size()) {
        return "the text has " + std::to_string(index) + " elements, the table " +
               std::to_string(table.elements.size());
    }
    return {};
}

} // namespace verify123

#endif // CCSDS123X0B2_MAIN_VERIFY_TEXT_HPP
