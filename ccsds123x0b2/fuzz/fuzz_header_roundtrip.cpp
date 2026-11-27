// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: parameters to header to parameters, over arbitrary valid parameter sets. Input
// format: format_header.hpp. The caller of the reader is played as a decompressor would: it
// sizes the memory with read_header_sizes, puts the side information that the header needs into
// it, and declares it.
//
// Properties:
//   - read_header_sizes gives the image, tau and the number of elements, and consumes the Image
//     Metadata part;
//   - read_header returns Ok, consumes the whole header, writes exactly the members that the
//     header determines (all others keep the markers put there beforehand) with the values they
//     had, and writing what it returns gives the same bytes;
//   - leaving out the declaration of any needed side information gives MissingSideInformation;
//     declaring more than needed changes nothing;
//   - side information with an invalid value gives the status of the validate function;
//   - every truncated header (a set of prefixes) gives TruncatedData;
//   - memory one entry short gives InsufficientMemory.
//
// @req 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_header.hpp"
#include "header_support.hpp"

#include <algorithm>
#include <numeric>

namespace {

using ccsds123::BandParams;
using ccsds123::EntropyCoderType;
using ccsds123::ErrorLimitAssignment;
using ccsds123::SideInformation;
using ccsds123::Status;
using inputfmt::header::ParameterSet;
using testing123::require;
using namespace testing123::header;

/// One parameter set with its header and what a caller of the reader needs.
struct Round {
    ParameterSet set;
    std::vector<std::uint8_t> bytes;
    SideInformation need;
    Capacity capacity; ///< the smallest memory that reads the header
    std::size_t image_metadata_size = 0;
};

/// Fills the memory as a decompressor with that side information would: markers everywhere
/// else.
void prepare(const Round &round, const SideInformation &given, Storage &storage) {
    const ParameterSet &set = round.set;
    const bool full = set.predictor.mode == ccsds123::PredictionMode::Full;
    for (std::uint32_t z = 0; z < storage.bands.size() && z < set.image.nz; ++z) {
        BandParams &band = storage.bands[z];
        const BandParams &from = set.bands[z];
        band = marker_band();
        const unsigned previous = ccsds123::previous_bands(set.predictor.prediction_bands, z);
        if (given.weight_init) {
            if (full) {
                band.directional_weight_init = from.directional_weight_init;
            }
            std::copy_n(from.central_weight_init.begin(), previous,
                        band.central_weight_init.begin());
        }
        if (given.weight_exponent_offsets) {
            if (full) {
                band.intra_band_offset = from.intra_band_offset;
            }
            std::copy_n(from.inter_band_offset.begin(), previous, band.inter_band_offset.begin());
        }
        if (given.damping) {
            band.damping = from.damping;
        }
        if (given.offsets) {
            band.offset = from.offset;
        }
    }
    if (given.accumulator_init) {
        std::copy_n(set.accumulators.begin(),
                    std::min(set.accumulators.size(), storage.accumulators.size()),
                    storage.accumulators.begin());
    }
}

/// The values of a band that read_header has to give, starting from the markers.
BandParams expected_band(const Round &round, std::uint32_t z) {
    const ParameterSet &set = round.set;
    const BandParams &from = set.bands[z];
    const ccsds123::FidelityParams &fidelity = set.predictor.fidelity;
    const bool full = set.predictor.mode == ccsds123::PredictionMode::Full;
    const unsigned previous = ccsds123::previous_bands(set.predictor.prediction_bands, z);
    BandParams band = marker_band();
    if (!fidelity.periodic_update) {
        if (ccsds123::uses_absolute_limits(fidelity.method) &&
            fidelity.absolute.assignment == ErrorLimitAssignment::BandDependent) {
            band.absolute_error_limit = from.absolute_error_limit;
        }
        if (ccsds123::uses_relative_limits(fidelity.method) &&
            fidelity.relative.assignment == ErrorLimitAssignment::BandDependent) {
            band.relative_error_limit = from.relative_error_limit;
        }
    }
    band.damping = from.damping;
    band.offset = from.offset;
    if (!set.header.weight_exponent_offset_flag) {
        band.intra_band_offset = 0;
        band.inter_band_offset.fill(0);
    } else {
        if (full) {
            band.intra_band_offset = from.intra_band_offset;
        }
        std::copy_n(from.inter_band_offset.begin(), previous, band.inter_band_offset.begin());
    }
    if (set.predictor.weight_init_method == ccsds123::WeightInitMethod::Custom) {
        if (full) {
            band.directional_weight_init = from.directional_weight_init;
        }
        std::copy_n(from.central_weight_init.begin(), previous, band.central_weight_init.begin());
    }
    return band;
}

void expect_limits(const ccsds123::ErrorLimitParams &from, bool periodic,
                   ccsds123::ErrorLimitParams &limits) {
    limits.bit_depth = from.bit_depth;
    limits.assignment = from.assignment;
    if (!periodic && from.assignment == ErrorLimitAssignment::BandIndependent) {
        limits.constant = from.constant;
    }
}

void expect_predictor(const Round &round, ccsds123::PredictorParams &q) {
    const ccsds123::PredictorParams &from = round.set.predictor;
    q.prediction_bands = from.prediction_bands;
    q.mode = from.mode;
    q.local_sum_type = from.local_sum_type;
    q.weight_resolution = from.weight_resolution;
    q.register_size = from.register_size;
    q.update_interval_log2 = from.update_interval_log2;
    q.update_exponent_initial = from.update_exponent_initial;
    q.update_exponent_final = from.update_exponent_final;
    q.weight_init_method = from.weight_init_method;
    if (from.weight_init_method == ccsds123::WeightInitMethod::Custom) {
        q.weight_init_resolution = from.weight_init_resolution;
    }
    // Without the subpart, Theta is not recorded: with zero damping and offset it has no effect.
    q.representative_resolution = round.set.header.sample_representative_flag
                                      ? from.representative_resolution
                                      : std::uint8_t{0};
    q.fidelity.method = from.fidelity.method;
    q.fidelity.periodic_update = from.fidelity.periodic_update;
    if (from.fidelity.periodic_update) {
        q.fidelity.update_period_exponent = from.fidelity.update_period_exponent;
    }
    if (ccsds123::uses_absolute_limits(from.fidelity.method)) {
        expect_limits(from.fidelity.absolute, from.fidelity.periodic_update, q.fidelity.absolute);
    }
    if (ccsds123::uses_relative_limits(from.fidelity.method)) {
        expect_limits(from.fidelity.relative, from.fidelity.periodic_update, q.fidelity.relative);
    }
}

void expect_encoding(const Round &round, const Storage &storage, ccsds123::EncodingParams &e) {
    const ccsds123::EncodingParams &from = round.set.encoding;
    e.order = from.order;
    if (from.order == ccsds123::SampleOrder::BandInterleaved) {
        e.interleaving_depth = from.interleaving_depth;
    }
    e.output_word_size = from.output_word_size;
    e.coder = from.coder;
    if (from.coder == EntropyCoderType::SampleAdaptive) {
        const ccsds123::SampleAdaptiveParams &s = from.sample_adaptive;
        e.sample_adaptive.unary_length_limit = s.unary_length_limit;
        e.sample_adaptive.rescaling_counter_size = s.rescaling_counter_size;
        e.sample_adaptive.initial_count_exponent = s.initial_count_exponent;
        e.sample_adaptive.use_accumulator_constant = s.use_accumulator_constant;
        if (s.use_accumulator_constant) {
            e.sample_adaptive.accumulator_constant = s.accumulator_constant;
        } else {
            e.sample_adaptive.accumulator_table = {round.set.accumulators.data(),
                                                   storage.accumulators.size()};
        }
    } else if (from.coder == EntropyCoderType::Hybrid) {
        e.hybrid.unary_length_limit = from.hybrid.unary_length_limit;
        e.hybrid.rescaling_counter_size = from.hybrid.rescaling_counter_size;
        e.hybrid.initial_count_exponent = from.hybrid.initial_count_exponent;
    } else {
        e.block_adaptive = from.block_adaptive;
    }
}

/// Compares what read_header returned with what it has to return.
void check_result(const Round &round, const Storage &storage, const Parsed &parsed) {
    std::vector<BandParams> bands;
    bands.reserve(round.set.image.nz);
    for (std::uint32_t z = 0; z < round.set.image.nz; ++z) {
        bands.push_back(expected_band(round, z));
    }
    std::vector<ccsds123::SupplementaryTable> tables = round.set.tables;
    for (ccsds123::SupplementaryTable &table : tables) {
        const ccsds123::SupplementaryTable unused;
        if (table.type == ccsds123::TableType::Float) {
            table.bit_depth = unused.bit_depth;
        } else {
            table.significand_bit_depth = unused.significand_bit_depth;
            table.exponent_bit_depth = unused.exponent_bit_depth;
            table.exponent_bias = unused.exponent_bias;
        }
    }
    Parsed expected = marker_parsed();
    expected.image = round.set.image;
    expect_predictor(round, expected.predictor);
    expected.predictor.bands = {bands.data(), bands.size()};
    expect_encoding(round, storage, expected.encoding);
    expected.header = round.set.header;
    expected.header.supplementary_tables = {tables.data(), tables.size()};
    require_same(parsed, expected);
    // The views refer to the caller's memory.
    require(parsed.predictor.bands.data() == storage.bands.data());
}

Status read_with(const Round &round, const SideInformation &given, const Capacity &capacity,
                 std::span<const std::uint8_t> bytes) {
    Storage storage(capacity);
    prepare(round, given, storage);
    Parsed parsed = marker_parsed();
    return read(bytes, storage, given, parsed);
}

void check_sizes(const Round &round) {
    testing123::SimpleBitSource source(round.bytes);
    ccsds123::HeaderSizes sizes;
    require(ccsds123::read_header_sizes(source, sizes) == Status::Ok);
    require_same_image(sizes.image, round.set.image);
    require(sizes.supplementary_table_count == round.capacity.tables);
    require(sizes.supplementary_element_count == round.capacity.elements);
    require(source.position() == static_cast<std::int64_t>(round.image_metadata_size) * 8);
}

void check_round_trip(const Round &round) {
    Storage storage(round.capacity);
    prepare(round, round.need, storage);
    Parsed parsed = marker_parsed();
    std::int64_t bits_read = 0;
    require(read(round.bytes, storage, round.need, parsed, &bits_read) == Status::Ok);
    require(bits_read == static_cast<std::int64_t>(round.bytes.size()) * 8);
    check_result(round, storage, parsed);
    require(valid(parsed.image, parsed.predictor, parsed.encoding, parsed.header));
    require(write(parsed.image, parsed.predictor, parsed.encoding, parsed.header) == round.bytes);
}

void check_declarations(const Round &round) {
    SideInformation everything;
    for (const auto kind : kSideKinds) {
        everything.*kind = true;
        if (round.need.*kind) {
            SideInformation without = round.need;
            without.*kind = false;
            require(read_with(round, without, round.capacity, round.bytes) ==
                    Status::MissingSideInformation);
        }
    }
    // Declared but not put in the memory, side information that is not needed is not looked at.
    Storage storage(round.capacity);
    prepare(round, round.need, storage);
    Parsed parsed = marker_parsed();
    require(read(round.bytes, storage, everything, parsed) == Status::Ok);
    check_result(round, storage, parsed);
}

/// Puts one invalid value in place of a side value of a band.
void check_bad_band_value(const Round &round, std::uint32_t z, void (*spoil)(BandParams &),
                          Status expected) {
    Storage storage(round.capacity);
    prepare(round, round.need, storage);
    spoil(storage.bands[z]);
    Parsed parsed = marker_parsed();
    require(read(round.bytes, storage, round.need, parsed) == expected);
}

void check_bad_side_values(const Round &round) {
    const std::uint32_t last = round.set.image.nz - 1U;
    const bool full = round.set.predictor.mode == ccsds123::PredictionMode::Full;
    if (round.need.weight_init) {
        // INT32_MAX is no Q-bit integer, Q being at most 22.
        check_bad_band_value(
            round, last,
            [](BandParams &band) {
                band.directional_weight_init[0] = INT32_MAX;
                band.central_weight_init[0] = INT32_MAX;
            },
            Status::InvalidPredictorParameter);
    }
    if (round.need.weight_exponent_offsets) {
        check_bad_band_value(
            round, full ? 0U : last,
            [](BandParams &band) {
                band.intra_band_offset = 6;
                band.inter_band_offset[0] = -7;
            },
            Status::InvalidPredictorParameter);
    }
    if (round.need.damping) {
        check_bad_band_value(
            round, last, [](BandParams &band) { band.damping = 16; },
            Status::InvalidPredictorParameter);
    }
    if (round.need.offsets) {
        check_bad_band_value(
            round, last, [](BandParams &band) { band.offset = 16; },
            Status::InvalidPredictorParameter);
    }
    if (round.need.accumulator_init) {
        Storage storage(round.capacity);
        prepare(round, round.need, storage);
        storage.accumulators[last] = 15U;
        Parsed parsed = marker_parsed();
        require(read(round.bytes, storage, round.need, parsed) == Status::InvalidEncodingParameter);
    }
}

/// The lengths of the prefixes that are tried: the shortest ones, the longest one and some
/// picked by the seed. Long headers get fewer of them, to keep one execution short. Each length is
/// given once, in increasing order. Not a std::set, whose nodes MemorySanitizer cannot follow
/// (test_text.hpp).
std::vector<std::size_t> cuts(const Round &round, std::uint32_t seed) {
    const std::size_t size = round.bytes.size();
    const bool small = size <= 2048U;
    std::vector<std::size_t> lengths = {0U, size - 1U};
    for (std::size_t n = 0; n < std::min<std::size_t>(size, small ? 16U : 4U); ++n) {
        lengths.push_back(n);
    }
    std::uint64_t state = seed;
    for (unsigned i = 0; i < (small ? 12U : 2U); ++i) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        lengths.push_back(static_cast<std::size_t>((state >> 16U) % size));
    }
    std::ranges::sort(lengths);
    const auto repeated = std::ranges::unique(lengths);
    lengths.erase(repeated.begin(), repeated.end());
    return lengths;
}

void check_truncation(const Round &round, std::uint32_t seed) {
    for (const std::size_t length : cuts(round, seed)) {
        // A copy of exactly that length, so that the sanitizers see a read past it.
        const std::vector<std::uint8_t> prefix(
            round.bytes.begin(), round.bytes.begin() + static_cast<std::ptrdiff_t>(length));
        require(read_with(round, round.need, round.capacity, prefix) == Status::TruncatedData);
        testing123::SimpleBitSource source(prefix);
        ccsds123::HeaderSizes sizes;
        require(ccsds123::read_header_sizes(source, sizes) ==
                (length < round.image_metadata_size ? Status::TruncatedData : Status::Ok));
    }
}

void check_short_memory(const Round &round) {
    constexpr std::array<std::size_t Capacity::*, 4> arrays = {
        &Capacity::bands, &Capacity::accumulators, &Capacity::tables, &Capacity::elements};
    for (const auto array : arrays) {
        Capacity capacity = round.capacity;
        if (capacity.*array > 0U) {
            --(capacity.*array);
            require(read_with(round, round.need, capacity, round.bytes) ==
                    Status::InsufficientMemory);
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::header::Input in = inputfmt::header::parse({data, size});
    Round round;
    round.set = inputfmt::header::parameters(in);
    const ParameterSet &set = round.set;
    require(valid(set.image, set.predictor, set.encoding, set.header));
    round.bytes = write(set.image, set.predictor, set.encoding, set.header);
    round.need = needed_side_information(set.image, set.predictor, set.encoding, set.header);
    const bool uses_accumulators = set.encoding.coder == EntropyCoderType::SampleAdaptive &&
                                   !set.encoding.sample_adaptive.use_accumulator_constant;
    const std::size_t elements =
        std::accumulate(set.elements.begin(), set.elements.end(), std::size_t{0},
                        [](std::size_t sum, const std::vector<std::uint32_t> &table) {
                            return sum + table.size();
                        });
    round.capacity = Capacity{.bands = set.image.nz,
                              .accumulators = uses_accumulators ? set.image.nz : 0U,
                              .tables = set.tables.size(),
                              .elements = elements};
    round.image_metadata_size =
        reference123::header::image_metadata_size({.image = set.image,
                                                   .predictor = set.predictor,
                                                   .encoding = set.encoding,
                                                   .header = set.header});
    check_sizes(round);
    check_round_trip(round);
    check_declarations(round);
    check_bad_side_values(round);
    check_truncation(round, in.seed);
    check_short_memory(round);
    return 0;
}
