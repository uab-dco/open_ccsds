// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the validation of the header content, with invalid values. A valid image, predictor
// and encoder get arbitrary header options, supplementary tables and band values. Input format:
// format_tools_header_params.hpp.
//
// Properties:
//   - validate_header_params() accepts exactly what a plain list of the constraints of 3.5 and
//     5.3, written here apart from the library, accepts;
//   - compression_sizes() of the library then succeeds, else it reports
//     InvalidHeaderParameter, and compress() reports the same.
//
// @req 3.5 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_tools_header_params.hpp"
#include "test_support.hpp"

#include <ccsds123x0b2/ccsds123.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

namespace fmt = inputfmt::tools_header_params;
using testing123::require;

/// The parameters of a case and the memory they refer to.
struct Case {
    ccsds123::Parameters parameters;
    std::vector<ccsds123::BandParams> bands;
    std::vector<ccsds123::SupplementaryTable> tables;
    std::vector<std::vector<std::uint32_t>> elements;
    std::vector<std::uint8_t> accumulators;
    std::vector<std::uint64_t> initial;
};

void build_coding(const fmt::Input &input, Case &c) {
    ccsds123::ImageParams &image = c.parameters.image;
    image.nx = 1U + input.nx % 4U;
    image.ny = 1U + input.ny % 4U;
    image.nz = 1U + input.nz % 5U;
    image.dynamic_range = 8U;
    ccsds123::PredictorParams &predictor = c.parameters.predictor;
    predictor.prediction_bands = static_cast<std::uint8_t>(input.bands % 4U);
    predictor.mode = (input.modes & 1U) != 0U && image.nx > 1U ? ccsds123::PredictionMode::Full
                                                               : ccsds123::PredictionMode::Reduced;
    if ((input.modes & 2U) != 0U) {
        predictor.weight_init_method = ccsds123::WeightInitMethod::Custom;
        predictor.weight_init_resolution = 5U;
    }
    if ((input.modes & 4U) == 0U) {
        predictor.fidelity.method = ccsds123::FidelityMethod::AbsoluteOnly;
        predictor.fidelity.absolute.bit_depth = 2U;
    }
    predictor.representative_resolution = static_cast<std::uint8_t>(input.theta % 5U);
    ccsds123::EncodingParams &encoding = c.parameters.encoding;
    encoding.coder = (input.modes & 8U) != 0U ? ccsds123::EntropyCoderType::SampleAdaptive
                                              : ccsds123::EntropyCoderType::Hybrid;
    c.accumulators.assign(image.nz, 3U);
    encoding.sample_adaptive.use_accumulator_constant = (input.modes & 16U) != 0U;
    encoding.sample_adaptive.accumulator_table = {c.accumulators.data(), c.accumulators.size()};
    c.initial.assign(image.nz, 0U);
    encoding.hybrid.initial_accumulators = {c.initial.data(), c.initial.size()};
}

void build_bands(const fmt::Input &input, Case &c) {
    const unsigned theta = c.parameters.predictor.representative_resolution;
    const bool lossless =
        c.parameters.predictor.fidelity.method == ccsds123::FidelityMethod::Lossless;
    const unsigned limit = 1U << theta;
    const unsigned base = input.records[0].base;
    ccsds123::BandParams other;
    other.damping = static_cast<std::uint8_t>((base & 3U) % limit);
    other.offset = static_cast<std::uint8_t>(lossless ? 0U : ((base >> 2U) & 3U) % limit);
    c.bands.assign(c.parameters.image.nz, other);
    ccsds123::BandParams &chosen = c.bands[input.band % c.bands.size()];
    chosen.damping = static_cast<std::uint8_t>(input.damping % limit);
    chosen.offset = static_cast<std::uint8_t>(lossless ? 0U : input.offset % limit);
    const auto weight = static_cast<std::int8_t>(static_cast<int>((input.weight & 15U) % 12U) - 6);
    if ((input.weight & 16U) != 0U) {
        chosen.intra_band_offset = weight;
    } else {
        chosen.inter_band_offset[(input.weight >> 5U) % 4U] = weight;
    }
    c.parameters.predictor.bands = {c.bands.data(), c.bands.size()};
}

void build_header(const fmt::Input &input, Case &c) {
    ccsds123::HeaderParams &h = c.parameters.header;
    const unsigned bits = input.flags;
    const auto flag = [bits](unsigned bit) { return ((bits >> bit) & 1U) != 0U; };
    h.weight_exponent_offset_flag = flag(0);
    h.weight_exponent_offset_table_flag = flag(1);
    h.weight_init_table_flag = flag(2);
    h.sample_representative_flag = flag(3);
    h.band_varying_damping_flag = flag(4);
    h.damping_table_flag = flag(5);
    h.band_varying_offset_flag = flag(6);
    h.offset_table_flag = flag(7);
    h.accumulator_init_table_flag = flag(8);

    const unsigned count = input.tables % (fmt::kMaxTables + 1U);
    c.tables.resize(count);
    c.elements.resize(count);
    for (unsigned i = 0; i < count; ++i) {
        const fmt::Table &record = input.records[i];
        ccsds123::SupplementaryTable &table = c.tables[i];
        // The enumerations have a fixed underlying type, so these conversions are defined.
        // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
        table.type = static_cast<ccsds123::TableType>(record.type % 4U);
        table.structure = static_cast<ccsds123::TableStructure>(record.structure % 5U);
        // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
        table.purpose = static_cast<std::uint8_t>(record.purpose % 18U);
        table.user_defined_data = static_cast<std::uint8_t>(record.user % 20U);
        table.bit_depth = static_cast<std::uint8_t>(record.depth % 35U);
        table.significand_bit_depth = static_cast<std::uint8_t>(record.significand % 26U);
        table.exponent_bit_depth = static_cast<std::uint8_t>(record.exponent % 11U);
        table.exponent_bias = record.bias;
        std::uint64_t size =
            ccsds123::supplementary_element_count(c.parameters.image, table.structure);
        if (record.count % 8U == 6U && size > 0U) {
            --size;
        } else if (record.count % 8U == 7U) {
            ++size;
        }
        c.elements[i].assign(static_cast<std::size_t>(size), 0U);
        if (!c.elements[i].empty()) {
            c.elements[i][record.index % c.elements[i].size()] = record.element;
        }
        table.elements = {c.elements[i].data(), c.elements[i].size()};
    }
    h.supplementary_tables = {c.tables.data(), c.tables.size()};
}

// The constraints, from the text.

/// 3.5.2 and table 5-4.
[[nodiscard]] bool table_allowed(const ccsds123::ImageParams &image,
                                 const ccsds123::SupplementaryTable &table) {
    const auto type = static_cast<unsigned>(table.type);
    const auto structure = static_cast<unsigned>(table.structure);
    const unsigned purpose = table.purpose;
    if (type > 2U || structure > 3U || table.user_defined_data > 15U) {
        return false;
    }
    // table 3-1: 5 to 9 are reserved, and the field of 4 bits ends at 15
    if ((purpose >= 5U && purpose <= 9U) || purpose > 15U) {
        return false;
    }
    unsigned width = 0;
    if (type == 2U) { // floating point: DF, DE and the bias
        const unsigned df = table.significand_bit_depth;
        const unsigned de = table.exponent_bit_depth;
        if (df < 1U || df > 23U || de < 2U || de > 8U || table.exponent_bias >= (1U << de)) {
            return false;
        }
        width = 1U + de + df;
    } else {
        if (table.bit_depth < 1U || table.bit_depth > 32U) {
            return false;
        }
        width = table.bit_depth;
    }
    const std::uint64_t nz = image.nz;
    const std::uint64_t counts[] = {1U, nz, nz * image.nx, std::uint64_t{image.ny} * image.nx};
    if (table.elements.size() != counts[structure]) {
        return false;
    }
    for (std::size_t i = 0; i < table.elements.size(); ++i) {
        if (width < 32U && table.elements[i] >= (std::uint64_t{1} << width)) {
            return false;
        }
    }
    return true;
}

/// 5.3.3 and 5.3.4: which flags may be set.
[[nodiscard]] bool flags_allowed(const ccsds123::Parameters &p) {
    const ccsds123::HeaderParams &h = p.header;
    const bool custom = p.predictor.weight_init_method == ccsds123::WeightInitMethod::Custom;
    const bool table_possible = p.encoding.coder == ccsds123::EntropyCoderType::SampleAdaptive &&
                                !p.encoding.sample_adaptive.use_accumulator_constant;
    const auto implies = [](bool a, bool b) { return !a || b; };
    return implies(h.weight_exponent_offset_table_flag, h.weight_exponent_offset_flag) &&
           implies(h.weight_init_table_flag, custom) &&
           implies(h.accumulator_init_table_flag, table_possible) &&
           implies(h.sample_representative_flag, p.predictor.representative_resolution > 0U) &&
           implies(h.band_varying_damping_flag, h.sample_representative_flag) &&
           implies(h.band_varying_offset_flag, h.sample_representative_flag) &&
           implies(h.damping_table_flag, h.band_varying_damping_flag) &&
           implies(h.offset_table_flag, h.band_varying_offset_flag);
}

/// The values of the bands agree with the flags (tables 5-6 and 5-12).
[[nodiscard]] bool bands_allowed(const ccsds123::Parameters &p) {
    const ccsds123::HeaderParams &h = p.header;
    const ccsds123::PredictorParams &predictor = p.predictor;
    for (std::uint32_t z = 0; z < p.image.nz; ++z) {
        const ccsds123::BandParams &band = predictor.bands[z];
        if (!h.sample_representative_flag && (band.damping != 0U || band.offset != 0U)) {
            return false;
        }
        if (!h.band_varying_damping_flag && band.damping != predictor.bands[0].damping) {
            return false;
        }
        if (!h.band_varying_offset_flag && band.offset != predictor.bands[0].offset) {
            return false;
        }
        if (!h.weight_exponent_offset_flag) {
            if (predictor.mode == ccsds123::PredictionMode::Full && band.intra_band_offset != 0) {
                return false;
            }
            for (unsigned i = 0; i < std::min<std::uint32_t>(z, predictor.prediction_bands); ++i) {
                if (band.inter_band_offset[i] != 0) {
                    return false;
                }
            }
        }
    }
    return true;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const fmt::Input input = fmt::parse({data, size});
    Case c;
    build_coding(input, c);
    build_bands(input, c);
    build_header(input, c);
    const ccsds123::Parameters &p = c.parameters;
    require(ccsds123::validate_image_params(p.image) == ccsds123::Status::Ok);
    require(ccsds123::validate_predictor_params(p.image, p.predictor) == ccsds123::Status::Ok);
    require(ccsds123::validate_encoding_params(p.image, p.predictor, p.encoding) ==
            ccsds123::Status::Ok);

    bool allowed =
        p.header.supplementary_tables.size() <= 15U && flags_allowed(p) && bands_allowed(p);
    for (std::size_t i = 0; i < p.header.supplementary_tables.size(); ++i) {
        allowed = allowed && table_allowed(p.image, p.header.supplementary_tables[i]);
    }
    const ccsds123::Status status =
        ccsds123::validate_header_params(p.image, p.predictor, p.encoding, p.header);
    require(status == (allowed ? ccsds123::Status::Ok : ccsds123::Status::InvalidHeaderParameter));
    const auto sizes = ccsds123::compression_sizes(p);
    require(sizes.has_value() == allowed);
    if (!allowed) {
        require(sizes.error() == ccsds123::Error::InvalidHeaderParameter);
        const auto result = ccsds123::compress(p, {}, {}, {}, {});
        require(!result.has_value() && result.error() == ccsds123::Error::InvalidHeaderParameter);
    }
    return 0;
}
