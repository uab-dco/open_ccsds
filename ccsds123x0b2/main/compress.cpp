// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The compressor tool: a raw image file to a CCSDS 123.0-B-2 compressed image file. A thin layer
// over ccsds123x0b2/ccsds123.hpp. The command line is described in --help (kHelp below) and in
// ccsds123x0b2/doc/tools.md.
//
// cppcheck reports that `return fail(...)` always returns false, which is what fail() is for.
// cppcheck-suppress-file knownConditionTrueFalse
// On this long file it also stops following all branches and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "tool_support.hpp"

#include <array>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

using ccsds123::BandParams;
using ccsds123::ErrorLimitAssignment;
using tool123::CommandLine;
using tool123::fail;
using tool123::OptionSpec;
using tool123::read_number;
using tool123::read_word;

constexpr std::string_view kHelp =
    R"(usage: ccsds123x0b2_compress --nx N --ny N --nz N --depth D [options] INPUT OUTPUT

Compresses the raw image INPUT (NX*NY*NZ samples and nothing else) into the CCSDS 123.0-B-2
compressed image OUTPUT. Defaults are in brackets. Options that the chosen coder or mode does
not use are ignored. LIST is numbers separated by commas, or @FILE: a text file with the numbers
separated by white space or commas.

Image and raw file
  --nx N --ny N --nz N        width, height and number of bands, 1 to 65536 (required)
  --depth D                   dynamic range in bits, 2 to 32 (required)
  --signed                    signed samples [unsigned]
  --layout bsq|bip|bil        sample order of the raw file [bsq]
  --endian big|little         byte order of the raw file [big]
  --sample-bytes 1|2|4        bytes per sample in the raw file [smallest that holds D bits];
                              signed samples are two's complement over all these bytes

Predictor
  --bands P                   previous bands used for prediction, 0 to 15 [0]
  --mode full|reduced         prediction mode [reduced]
  --local-sum TYPE            wide-neighbor, narrow-neighbor, wide-column, narrow-column
                              [wide-column]
  --omega N                   weight resolution, 4 to 19 [14]
  --register-size R           max(32, D+Omega+2) to 64 [64]
  --tinc-log2 N               log2 of the weight update interval, 4 to 11 [6]
  --vmin N  --vmax N          weight update scaling exponents, -6 to 9 [-1, 3]
  --weight-init LIST          custom weight initialization: for each band z, in full mode the
                              N, W, NW values, then those of bands z-1 to z-min(z,P) [default
                              initialization]
  --weight-init-resolution Q  3 to Omega+3; required with --weight-init
  --weight-offsets LIST       weight exponent offsets, -6 to 5: for each band z, in full mode
                              the intra-band one, then those of bands z-1 to z-min(z,P) [all 0]
  --theta N                   sample representative resolution, 0 to 4 [0]
  --damping V                 damping of every band, 0 to 2^Theta-1 [0]
  --damping-per-band LIST     NZ damping values (band-varying damping)
  --offset V                  offset of every band, 0 to 2^Theta-1 [0]
  --offset-per-band LIST      NZ offset values (band-varying offset)
  --no-representative-subpart leave the Sample Representative subpart out of the header (only
                              when every damping and offset is 0); it is present when Theta > 0

Quantizer fidelity: lossless unless a bit depth of error limits is given
  --absolute-depth DA         use absolute error limits of DA bits, 1 to min(D-1,16)
  --absolute-limits LIST      one value, or NZ values with --absolute-per-band
  --absolute-per-band         band-dependent absolute limits [band-independent]
  --relative-depth DR         use relative error limits of DR bits
  --relative-limits LIST      one value, or NZ values with --relative-per-band
  --relative-per-band         band-dependent relative limits
  --update-period U           periodic error limit updating every 2^U frames, U = 0 to 9 (BI
                              order only). Each limit LIST then holds the values of every
                              period: for period 0, 1, ... one value, or NZ values

Encoder
  --order bi|bsq              sample encoding order of the compressed image [bi]
  --interleaving M            sub-frame interleaving depth, 1 to NZ, BI order [1]; M = 1 is
                              BIL, M = NZ is BIP
  --word-size B               output word size in bytes, 1 to 8 [1]
  --coder sample-adaptive|hybrid|block-adaptive
                              entropy coder [sample-adaptive]
  --umax N                    unary length limit, 8 to 32 [18] (sample-adaptive, hybrid)
  --gamma-star N              rescaling counter size, max(4,gamma0+1) to 11 [6] (same coders)
  --gamma0 N                  initial count exponent, 1 to 8 [1] (same coders)
  --accumulator-constant K    sample-adaptive: 0 to min(D-2,14) [0]
  --accumulator-per-band LIST sample-adaptive: NZ values k'' instead of the constant
  --initial-accumulators LIST hybrid: one value for every band, or NZ values, below
                              2^(D+gamma0) [0]
  --block-size J              block-adaptive: 8, 16, 32 or 64 [16]
  --reference-interval r      block-adaptive: 1 to 4096 [4096]
  --restricted                block-adaptive: restricted set of code options (D <= 4)

Header
  --user-data N               user-defined data, 0 to 255 [0]
  --table FILE                a supplementary information table; up to 15, in the order given.
                              FILE holds words separated by white space or commas:
                                TYPE PURPOSE STRUCTURE USER DEPTHS... ELEMENTS...
                              TYPE: unsigned, signed or float; PURPOSE: 0 to 4 or 10 to 15;
                              STRUCTURE: 0d, 1d, 2d-zx or 2d-yx; USER: 0 to 15; DEPTHS: DI for
                              the integer types; DF DE BIAS for float. ELEMENTS, in header
                              order: integers (decimal or 0x...); a float element is its bit
                              pattern: sign, DE exponent bits, DF significand bits
  --omit-table NAME           leave a table out of the header, so that the decompressor must be
                              given it: weight-init, weight-offsets, damping, offset or
                              accumulator. May be repeated
)";

constexpr auto kOptions = std::to_array<OptionSpec>({
    {.name = "nx", .has_value = true},
    {.name = "ny", .has_value = true},
    {.name = "nz", .has_value = true},
    {.name = "depth", .has_value = true},
    {.name = "signed", .has_value = false},
    {.name = "layout", .has_value = true},
    {.name = "endian", .has_value = true},
    {.name = "sample-bytes", .has_value = true},
    {.name = "bands", .has_value = true},
    {.name = "mode", .has_value = true},
    {.name = "local-sum", .has_value = true},
    {.name = "omega", .has_value = true},
    {.name = "register-size", .has_value = true},
    {.name = "tinc-log2", .has_value = true},
    {.name = "vmin", .has_value = true},
    {.name = "vmax", .has_value = true},
    {.name = "weight-init", .has_value = true},
    {.name = "weight-init-resolution", .has_value = true},
    {.name = "weight-offsets", .has_value = true},
    {.name = "theta", .has_value = true},
    {.name = "damping", .has_value = true},
    {.name = "damping-per-band", .has_value = true},
    {.name = "offset", .has_value = true},
    {.name = "offset-per-band", .has_value = true},
    {.name = "no-representative-subpart", .has_value = false},
    {.name = "absolute-depth", .has_value = true},
    {.name = "absolute-limits", .has_value = true},
    {.name = "absolute-per-band", .has_value = false},
    {.name = "relative-depth", .has_value = true},
    {.name = "relative-limits", .has_value = true},
    {.name = "relative-per-band", .has_value = false},
    {.name = "update-period", .has_value = true},
    {.name = "order", .has_value = true},
    {.name = "interleaving", .has_value = true},
    {.name = "word-size", .has_value = true},
    {.name = "coder", .has_value = true},
    {.name = "umax", .has_value = true},
    {.name = "gamma-star", .has_value = true},
    {.name = "gamma0", .has_value = true},
    {.name = "accumulator-constant", .has_value = true},
    {.name = "accumulator-per-band", .has_value = true},
    {.name = "initial-accumulators", .has_value = true},
    {.name = "block-size", .has_value = true},
    {.name = "reference-interval", .has_value = true},
    {.name = "restricted", .has_value = false},
    {.name = "user-data", .has_value = true},
    {.name = "table", .has_value = true, .repeatable = true},
    {.name = "omit-table", .has_value = true, .repeatable = true},
});

/// The parameters of the library and the memory that their views refer to.
struct Setup {
    ccsds123::Parameters parameters;
    ccsds123::RawFormat format;
    std::vector<BandParams> bands;
    std::vector<std::uint8_t> accumulator_table;
    std::vector<std::uint64_t> initial_accumulators;
    std::vector<ccsds123::SupplementaryTable> tables;
    std::vector<std::vector<std::uint32_t>> table_elements;
    std::vector<std::uint16_t> absolute_limits; ///< periodic values
    std::vector<std::uint16_t> relative_limits; ///< periodic values
};

bool read_image(const CommandLine &line, Setup &setup) {
    constexpr auto kRequired = std::to_array<const char *>({"nx", "ny", "nz", "depth"});
    const auto missing =
        std::ranges::find_if_not(kRequired, [&line](const char *name) { return line.has(name); });
    if (missing != kRequired.end()) {
        return fail(std::string("option --") + *missing + " is required");
    }
    ccsds123::ImageParams &image = setup.parameters.image;
    image.signed_samples = line.has("signed");
    if (!read_number(line, "nx", image.nx) || !read_number(line, "ny", image.ny) ||
        !read_number(line, "nz", image.nz) || !read_number(line, "depth", image.dynamic_range)) {
        return false;
    }
    // Before anything is sized by NZ.
    if (ccsds123::validate_image_params(image) != ccsds123::Status::Ok) {
        return fail(tool123::describe(ccsds123::Error::InvalidImageParameter));
    }
    return tool123::read_layout_and_endian(line, setup.format) &&
           tool123::read_sample_bytes(line, image.dynamic_range, setup.format);
}

bool read_predictor_structure(const CommandLine &line, ccsds123::PredictorParams &predictor) {
    using ccsds123::LocalSumType;
    using ccsds123::PredictionMode;
    return read_number(line, "bands", predictor.prediction_bands) &&
           read_word<PredictionMode>(
               line, "mode", {{"full", PredictionMode::Full}, {"reduced", PredictionMode::Reduced}},
               predictor.mode) &&
           read_word<LocalSumType>(line, "local-sum",
                                   {{"wide-neighbor", LocalSumType::WideNeighbor},
                                    {"narrow-neighbor", LocalSumType::NarrowNeighbor},
                                    {"wide-column", LocalSumType::WideColumn},
                                    {"narrow-column", LocalSumType::NarrowColumn}},
                                   predictor.local_sum_type) &&
           read_number(line, "omega", predictor.weight_resolution) &&
           read_number(line, "register-size", predictor.register_size) &&
           read_number(line, "tinc-log2", predictor.update_interval_log2) &&
           read_number(line, "vmin", predictor.update_exponent_initial) &&
           read_number(line, "vmax", predictor.update_exponent_final);
}

bool read_weights(const CommandLine &line, Setup &setup) {
    ccsds123::PredictorParams &predictor = setup.parameters.predictor;
    ccsds123::HeaderParams &header = setup.parameters.header;
    // P above 15 is refused later; the lists below must not be sized by it.
    if (predictor.prediction_bands > ccsds123::kMaxPredictionBands) {
        return fail("option --bands: P is 0 to 15");
    }
    if (line.has("weight-init") != line.has("weight-init-resolution")) {
        return fail("--weight-init and --weight-init-resolution go together");
    }
    if (line.has("weight-init")) {
        predictor.weight_init_method = ccsds123::WeightInitMethod::Custom;
        header.weight_init_table_flag = true;
        if (!read_number(line, "weight-init-resolution", predictor.weight_init_resolution) ||
            !tool123::read_weight_init(line, "weight-init", predictor, setup.bands)) {
            return false;
        }
    }
    if (line.has("weight-offsets")) {
        header.weight_exponent_offset_flag = true;
        header.weight_exponent_offset_table_flag = true;
        return tool123::read_weight_offsets(line, "weight-offsets", predictor, setup.bands);
    }
    return true;
}

/// --damping and --damping-per-band, or the same for the offset.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): the two flags, in the order of table 5-12
bool read_representative_value(const CommandLine &line, const std::string &name,
                               std::uint8_t BandParams::*member, bool &band_varying,
                               bool &table_flag, std::span<BandParams> bands) {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const std::string per_band = name + "-per-band";
    if (line.has(name) && line.has(per_band)) {
        return fail("--" + name + " and --" + per_band + " exclude each other");
    }
    if (line.has(per_band)) {
        band_varying = true;
        table_flag = true;
        return tool123::read_per_band(line, per_band, 255, bands,
                                      [member](BandParams &band, std::int64_t value) {
                                          band.*member = static_cast<std::uint8_t>(value);
                                      });
    }
    std::uint8_t fixed = 0;
    if (!read_number(line, name, fixed)) {
        return false;
    }
    for (BandParams &band : bands) {
        band.*member = fixed;
    }
    return true;
}

bool read_representatives(const CommandLine &line, Setup &setup) {
    ccsds123::PredictorParams &predictor = setup.parameters.predictor;
    ccsds123::HeaderParams &header = setup.parameters.header;
    if (!read_number(line, "theta", predictor.representative_resolution)) {
        return false;
    }
    header.sample_representative_flag =
        predictor.representative_resolution > 0U && !line.has("no-representative-subpart");
    return read_representative_value(line, "damping", &BandParams::damping,
                                     header.band_varying_damping_flag, header.damping_table_flag,
                                     setup.bands) &&
           read_representative_value(line, "offset", &BandParams::offset,
                                     header.band_varying_offset_flag, header.offset_table_flag,
                                     setup.bands);
}

/// The options of one kind of error limit, "absolute" or "relative".
bool read_error_limits(const CommandLine &line, const std::string &kind, bool periodic,
                       ccsds123::ErrorLimitParams &limits, std::uint16_t BandParams::*member,
                       std::vector<std::uint16_t> &values, std::span<BandParams> bands) {
    const std::string limits_option = kind + "-limits";
    const std::string per_band_option = kind + "-per-band";
    if (!line.has(kind + "-depth")) {
        if (line.has(limits_option) || line.has(per_band_option)) {
            return fail("--" + limits_option + " and --" + per_band_option + " need --" + kind +
                        "-depth");
        }
        return true;
    }
    if (!line.has(limits_option)) {
        return fail("--" + kind + "-depth needs --" + limits_option);
    }
    if (!read_number(line, kind + "-depth", limits.bit_depth)) {
        return false;
    }
    const bool per_band = line.has(per_band_option);
    limits.assignment =
        per_band ? ErrorLimitAssignment::BandDependent : ErrorLimitAssignment::BandIndependent;
    std::vector<std::int64_t> list;
    if (!tool123::read_list(line, limits_option, 0, 0xFFFF, list)) {
        return false;
    }
    if (periodic) { // the library checks how many values there are
        values.assign(list.begin(), list.end());
        return true;
    }
    if (list.size() != (per_band ? bands.size() : 1U)) {
        return fail("--" + limits_option + " needs " +
                    std::to_string(per_band ? bands.size() : 1U) + " values");
    }
    if (per_band) {
        for (std::size_t z = 0; z < bands.size(); ++z) {
            bands[z].*member = static_cast<std::uint16_t>(list[z]);
        }
    } else {
        limits.constant = static_cast<std::uint16_t>(list[0]);
    }
    return true;
}

bool read_fidelity(const CommandLine &line, Setup &setup) {
    using ccsds123::FidelityMethod;
    ccsds123::FidelityParams &fidelity = setup.parameters.predictor.fidelity;
    const bool absolute = line.has("absolute-depth");
    const bool relative = line.has("relative-depth");
    if (absolute) {
        fidelity.method =
            relative ? FidelityMethod::AbsoluteAndRelative : FidelityMethod::AbsoluteOnly;
    } else if (relative) {
        fidelity.method = FidelityMethod::RelativeOnly;
    }
    fidelity.periodic_update = line.has("update-period");
    if (fidelity.periodic_update && !absolute && !relative) {
        return fail("--update-period needs error limits");
    }
    return read_number(line, "update-period", fidelity.update_period_exponent) &&
           read_error_limits(line, "absolute", fidelity.periodic_update, fidelity.absolute,
                             &BandParams::absolute_error_limit, setup.absolute_limits,
                             setup.bands) &&
           read_error_limits(line, "relative", fidelity.periodic_update, fidelity.relative,
                             &BandParams::relative_error_limit, setup.relative_limits, setup.bands);
}

bool read_sample_adaptive(const CommandLine &line, Setup &setup) {
    ccsds123::SampleAdaptiveParams &params = setup.parameters.encoding.sample_adaptive;
    if (!read_number(line, "umax", params.unary_length_limit) ||
        !read_number(line, "gamma-star", params.rescaling_counter_size) ||
        !read_number(line, "gamma0", params.initial_count_exponent)) {
        return false;
    }
    if (line.has("accumulator-constant") && line.has("accumulator-per-band")) {
        return fail("--accumulator-constant and --accumulator-per-band exclude each other");
    }
    if (!line.has("accumulator-per-band")) {
        return read_number(line, "accumulator-constant", params.accumulator_constant);
    }
    params.use_accumulator_constant = false;
    setup.accumulator_table.resize(setup.bands.size());
    params.accumulator_table = {setup.accumulator_table.data(), setup.accumulator_table.size()};
    setup.parameters.header.accumulator_init_table_flag =
        setup.parameters.encoding.coder == ccsds123::EntropyCoderType::SampleAdaptive;
    return tool123::read_per_band(
        line, "accumulator-per-band", 255, std::span<std::uint8_t>(setup.accumulator_table),
        [](std::uint8_t &entry, std::int64_t value) { entry = static_cast<std::uint8_t>(value); });
}

bool read_hybrid(const CommandLine &line, Setup &setup) {
    ccsds123::HybridParams &params = setup.parameters.encoding.hybrid;
    if (!read_number(line, "umax", params.unary_length_limit) ||
        !read_number(line, "gamma-star", params.rescaling_counter_size) ||
        !read_number(line, "gamma0", params.initial_count_exponent)) {
        return false;
    }
    std::vector<std::int64_t> list = {0};
    if (line.has("initial-accumulators") &&
        !tool123::read_list(line, "initial-accumulators", 0,
                            std::numeric_limits<std::int64_t>::max(), list)) {
        return false;
    }
    if (list.size() != 1U && list.size() != setup.bands.size()) {
        return fail("--initial-accumulators needs one value or NZ values");
    }
    setup.initial_accumulators.assign(setup.bands.size(), static_cast<std::uint64_t>(list[0]));
    for (std::size_t z = 0; list.size() > 1U && z < list.size(); ++z) {
        setup.initial_accumulators[z] = static_cast<std::uint64_t>(list[z]);
    }
    params.initial_accumulators = {setup.initial_accumulators.data(),
                                   setup.initial_accumulators.size()};
    return true;
}

bool read_encoding(const CommandLine &line, Setup &setup) {
    using ccsds123::EntropyCoderType;
    using ccsds123::SampleOrder;
    ccsds123::EncodingParams &encoding = setup.parameters.encoding;
    ccsds123::BlockAdaptiveParams &block = encoding.block_adaptive;
    block.restricted_code_options = line.has("restricted");
    return read_word<SampleOrder>(
               line, "order",
               {{"bi", SampleOrder::BandInterleaved}, {"bsq", SampleOrder::BandSequential}},
               encoding.order) &&
           read_number(line, "interleaving", encoding.interleaving_depth) &&
           read_number(line, "word-size", encoding.output_word_size) &&
           read_word<EntropyCoderType>(line, "coder",
                                       {{"sample-adaptive", EntropyCoderType::SampleAdaptive},
                                        {"hybrid", EntropyCoderType::Hybrid},
                                        {"block-adaptive", EntropyCoderType::BlockAdaptive}},
                                       encoding.coder) &&
           read_number(line, "block-size", block.block_size) &&
           read_number(line, "reference-interval", block.reference_sample_interval) &&
           (encoding.coder != EntropyCoderType::SampleAdaptive ||
            read_sample_adaptive(line, setup)) &&
           (encoding.coder != EntropyCoderType::Hybrid || read_hybrid(line, setup));
}

/// Reads the words of a --table file into a table and its elements.
bool parse_table(const std::string &path, const std::vector<std::string> &words,
                 ccsds123::SupplementaryTable &table, std::vector<std::uint32_t> &elements) {
    using ccsds123::TableStructure;
    using ccsds123::TableType;
    std::size_t next = 0;
    bool good = true;
    // The next word as a number from low to high.
    const auto number = [&](std::int64_t low, std::int64_t high) -> std::int64_t {
        const auto value =
            next < words.size() ? tool123::parse_integer(words[next], low, high) : std::nullopt;
        ++next;
        good = good && value.has_value();
        return value.value_or(0);
    };
    const std::string type = next < words.size() ? words[next++] : "";
    if (type != "unsigned" && type != "signed" && type != "float") {
        return fail(path + ": the table type is unsigned, signed or float");
    }
    table.type = type == "unsigned" ? TableType::UnsignedInteger
                 : type == "signed" ? TableType::SignedInteger
                                    : TableType::Float;
    table.purpose = static_cast<std::uint8_t>(number(0, 15));
    const std::string structure = next < words.size() ? words[next++] : "";
    constexpr std::array<std::string_view, 4> kStructures = {"0d", "1d", "2d-zx", "2d-yx"};
    const auto *const found = std::ranges::find(kStructures, structure);
    if (found == kStructures.end()) {
        return fail(path + ": the table structure is 0d, 1d, 2d-zx or 2d-yx");
    }
    table.structure = static_cast<TableStructure>(found - kStructures.begin());
    table.user_defined_data = static_cast<std::uint8_t>(number(0, 15));
    if (table.type == TableType::Float) {
        table.significand_bit_depth = static_cast<std::uint8_t>(number(1, 23));
        table.exponent_bit_depth = static_cast<std::uint8_t>(number(2, 8));
        table.exponent_bias = static_cast<std::uint8_t>(number(0, 255));
    } else {
        table.bit_depth = static_cast<std::uint8_t>(number(1, 32));
    }
    if (!good) {
        return fail(path + ": the description of the table is incomplete or out of range");
    }
    const unsigned width = ccsds123::supplementary_element_width(table);
    const auto half = static_cast<std::int64_t>(std::uint64_t{1} << (width - 1U));
    const bool is_signed = table.type == TableType::SignedInteger;
    while (next < words.size()) {
        const std::int64_t value =
            number(is_signed ? -half : 0, is_signed ? half - 1 : 2 * half - 1);
        // A negative value becomes its two's complement of DI bits.
        elements.push_back(static_cast<std::uint32_t>(static_cast<std::uint64_t>(value) &
                                                      ccsds123::max_unsigned_of_width(width)));
    }
    return good ? true : fail(path + ": an element is not a number in the range of the table");
}

bool read_header_options(const CommandLine &line, Setup &setup) {
    ccsds123::HeaderParams &header = setup.parameters.header;
    if (!read_number(line, "user-data", header.user_defined_data)) {
        return false;
    }
    const std::vector<std::string> files = line.values("table");
    if (files.size() > ccsds123::kMaxSupplementaryTables) {
        return fail("at most 15 supplementary information tables");
    }
    setup.tables.resize(files.size());
    setup.table_elements.resize(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        std::vector<std::string> words;
        if (!tool123::read_words(files[i], words) ||
            !parse_table(files[i], words, setup.tables[i], setup.table_elements[i])) {
            return false;
        }
        setup.tables[i].elements = {setup.table_elements[i].data(), setup.table_elements[i].size()};
    }
    header.supplementary_tables = {setup.tables.data(), setup.tables.size()};
    for (const std::string &name : line.values("omit-table")) {
        bool *flag = nullptr;
        if (name == "weight-init") {
            flag = &header.weight_init_table_flag;
        } else if (name == "weight-offsets") {
            flag = &header.weight_exponent_offset_table_flag;
        } else if (name == "damping") {
            flag = &header.damping_table_flag;
        } else if (name == "offset") {
            flag = &header.offset_table_flag;
        } else if (name == "accumulator") {
            flag = &header.accumulator_init_table_flag;
        } else {
            return fail("--omit-table: '" + name + "' is not a table");
        }
        if (!*flag) {
            return fail("--omit-table " + name + ": the header has no such table to omit");
        }
        *flag = false;
    }
    return true;
}

bool read_setup(const CommandLine &line, Setup &setup) {
    if (!read_image(line, setup)) {
        return false;
    }
    setup.bands.assign(setup.parameters.image.nz, BandParams{});
    setup.parameters.predictor.bands = {setup.bands.data(), setup.bands.size()};
    return read_predictor_structure(line, setup.parameters.predictor) &&
           read_weights(line, setup) && read_representatives(line, setup) &&
           read_fidelity(line, setup) && read_encoding(line, setup) &&
           read_header_options(line, setup);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): input before output, as on the command line
bool run(const Setup &setup, const std::string &input, const std::string &output) {
    const auto sizes = ccsds123::compression_sizes(setup.parameters);
    if (!sizes.has_value()) {
        return fail(tool123::describe(sizes.error()));
    }
    std::vector<std::uint8_t> raw;
    tool123::WorkspaceBuffers workspace;
    tool123::Buffer<std::uint8_t> compressed;
    if (!tool123::read_file(input, raw) || !workspace.allocate((*sizes).workspace) ||
        !compressed.allocate((*sizes).compressed_bytes)) {
        return false;
    }
    const ccsds123::PeriodicLimits limits{.absolute = setup.absolute_limits,
                                          .relative = setup.relative_limits};
    const auto size = ccsds123::compress(setup.parameters, raw, setup.format, workspace.workspace(),
                                         compressed.span(), limits);
    if (!size.has_value()) {
        return fail(tool123::describe(size.error()));
    }
    return tool123::write_file(output, compressed.span().first(*size));
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string_view> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    CommandLine line;
    if (!line.parse(arguments, kOptions)) {
        return 2;
    }
    if (line.help()) {
        static_cast<void>(std::fwrite(kHelp.data(), 1, kHelp.size(), stdout));
        return 0;
    }
    if (line.positional().size() != 2U) {
        static_cast<void>(fail("an input and an output file are required; see --help"));
        return 2;
    }
    Setup setup;
    if (!read_setup(line, setup)) {
        return 2;
    }
    return run(setup, line.positional()[0], line.positional()[1]) ? 0 : 1;
}
