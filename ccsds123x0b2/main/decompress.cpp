// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The decompressor tool: a CCSDS 123.0-B-2 compressed image file to a raw image file. A thin layer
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
using tool123::CommandLine;
using tool123::fail;
using tool123::OptionSpec;

constexpr std::string_view kHelp =
    R"(usage: ccsds123x0b2_decompress [options] INPUT OUTPUT

Reconstructs the raw image OUTPUT from the CCSDS 123.0-B-2 compressed image INPUT. The image
dimensions, the dynamic range, the sample type and the coding parameters come from the header of
INPUT. Defaults are in brackets. LIST is numbers separated by commas, or @FILE: a text file with
the numbers separated by white space or commas.

Raw file
  --layout bsq|bip|bil        sample order of the raw file [bsq]
  --endian big|little         byte order of the raw file [big]
  --sample-bytes 1|2|4        bytes per sample [smallest that holds D bits]; signed samples are
                              two's complement over all these bytes

Tables that the header may omit. Each is needed exactly when the compressor left it out
(--omit-table of the compressor) and takes the same LIST as there. A table that the header
does carry is used instead of the one given here.
  --weight-init LIST          custom weight initialization vectors
  --weight-offsets LIST       weight exponent offsets
  --damping-per-band LIST     NZ damping values
  --offset-per-band LIST      NZ offset values
  --accumulator-per-band LIST NZ accumulator initialization values k'' (sample-adaptive)
)";

constexpr auto kOptions = std::to_array<OptionSpec>({
    {.name = "layout", .has_value = true},
    {.name = "endian", .has_value = true},
    {.name = "sample-bytes", .has_value = true},
    {.name = "weight-init", .has_value = true},
    {.name = "weight-offsets", .has_value = true},
    {.name = "damping-per-band", .has_value = true},
    {.name = "offset-per-band", .has_value = true},
    {.name = "accumulator-per-band", .has_value = true},
});

/// The memory of the header tables.
struct HeaderBuffers {
    std::vector<BandParams> bands;
    std::vector<std::uint8_t> accumulator_table;
    std::vector<ccsds123::SupplementaryTable> tables;
    tool123::Buffer<std::uint32_t> elements;

    [[nodiscard]] bool allocate(const ccsds123::HeaderSizes &sizes) {
        bands.assign(sizes.image.nz, BandParams{});
        accumulator_table.assign(sizes.image.nz, 0U);
        tables.resize(sizes.supplementary_table_count);
        return elements.allocate(sizes.supplementary_element_count);
    }

    [[nodiscard]] ccsds123::HeaderMemory memory(const ccsds123::SideInformation &supplied) {
        return ccsds123::HeaderMemory{
            .bands = {bands.data(), bands.size()},
            .accumulator_table = {accumulator_table.data(), accumulator_table.size()},
            .tables = {tables.data(), tables.size()},
            .table_elements = {elements.span().data(), elements.span().size()},
            .supplied = supplied};
    }
};

/// Puts the tables of the command line into the memory of the header.
///
/// @param[in] line the command line.
/// @param[in] predictor P and the prediction mode of the header.
/// @param[in,out] buffers the memory of the header tables.
/// @param[out] supplied which tables were given.
/// @return whether every list could be read.
bool read_side_information(const CommandLine &line, const ccsds123::PredictorParams &predictor,
                           HeaderBuffers &buffers, ccsds123::SideInformation &supplied) {
    const std::span<BandParams> bands(buffers.bands);
    supplied.weight_init = line.has("weight-init");
    supplied.weight_exponent_offsets = line.has("weight-offsets");
    supplied.damping = line.has("damping-per-band");
    supplied.offsets = line.has("offset-per-band");
    supplied.accumulator_init = line.has("accumulator-per-band");
    if (supplied.weight_init && !tool123::read_weight_init(line, "weight-init", predictor, bands)) {
        return false;
    }
    if (supplied.weight_exponent_offsets &&
        !tool123::read_weight_offsets(line, "weight-offsets", predictor, bands)) {
        return false;
    }
    if (supplied.damping && !tool123::read_per_band(line, "damping-per-band", 255, bands,
                                                    [](BandParams &band, std::int64_t value) {
                                                        band.damping =
                                                            static_cast<std::uint8_t>(value);
                                                    })) {
        return false;
    }
    if (supplied.offsets && !tool123::read_per_band(line, "offset-per-band", 255, bands,
                                                    [](BandParams &band, std::int64_t value) {
                                                        band.offset =
                                                            static_cast<std::uint8_t>(value);
                                                    })) {
        return false;
    }
    return !supplied.accumulator_init ||
           tool123::read_per_band(line, "accumulator-per-band", 255,
                                  std::span<std::uint8_t>(buffers.accumulator_table),
                                  [](std::uint8_t &entry, std::int64_t value) {
                                      entry = static_cast<std::uint8_t>(value);
                                  });
}

bool run(const CommandLine &line, ccsds123::RawFormat format) {
    std::vector<std::uint8_t> compressed;
    if (!tool123::read_file(line.positional()[0], compressed)) {
        return false;
    }
    const auto sizes = ccsds123::read_sizes(compressed);
    if (!sizes.has_value()) {
        return fail(tool123::describe(sizes.error()));
    }
    HeaderBuffers buffers;
    if (!buffers.allocate(*sizes)) {
        return false;
    }
    // A first reading, without side information, tells P and the prediction mode, which give
    // the layout of the tables of the command line.
    ccsds123::Parameters parameters;
    const auto first = ccsds123::read_parameters(compressed, buffers.memory({}), parameters);
    if (!first.has_value() && first.error() != ccsds123::Error::MissingSideInformation) {
        return fail(tool123::describe(first.error()));
    }
    ccsds123::SideInformation supplied;
    if (!read_side_information(line, parameters.predictor, buffers, supplied) ||
        !tool123::read_sample_bytes(line, parameters.image.dynamic_range, format)) {
        return false;
    }
    const ccsds123::HeaderMemory memory = buffers.memory(supplied);
    const auto second = ccsds123::read_parameters(compressed, memory, parameters);
    if (!second.has_value()) {
        return fail(tool123::describe(second.error()));
    }
    const auto needed = ccsds123::decompression_sizes(parameters);
    if (!needed.has_value()) {
        return fail(tool123::describe(needed.error()));
    }
    if (!ccsds123::is_valid_raw_format(parameters.image, format)) {
        return fail(tool123::describe(ccsds123::Error::InvalidRawImage));
    }
    tool123::WorkspaceBuffers workspace;
    tool123::Buffer<std::uint8_t> raw;
    if (!workspace.allocate((*needed).workspace) ||
        !raw.allocate(ccsds123::raw_image_size(parameters.image, format))) {
        return false;
    }
    const auto result =
        ccsds123::decompress(compressed, memory, format, workspace.workspace(), raw.span());
    if (!result.has_value()) {
        return fail(tool123::describe(result.error()));
    }
    return tool123::write_file(line.positional()[1], raw.span());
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
    ccsds123::RawFormat format;
    if (!tool123::read_layout_and_endian(line, format)) {
        return 2;
    }
    return run(line, format) ? 0 : 1;
}
