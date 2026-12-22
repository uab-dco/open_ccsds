// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: reading the header of arbitrary input. Input format: format_header_reader.hpp.
//
// Properties, for read_header_sizes and read_header with memory of exactly the sizes needed:
//   - they return; the first gives Ok, InvalidCodedData or TruncatedData, never more elements
//     than the input has bits;
//   - read_header gives Ok, InvalidCodedData, TruncatedData, InsufficientMemory or
//     MissingSideInformation; only invalid side values can give InvalidPredictorParameter or
//     InvalidEncodingParameter (so everything that the header itself can get wrong is found while
//     reading it). It never asks for more memory than read_header_sizes says;
//   - MissingSideInformation comes only when a needed table was not declared, and goes away when
//     it is;
//   - after Ok: the parameters pass the validate functions, the needed side information was
//     declared, writing them gives exactly the bytes that were read (so nothing is accepted that
//     the writer would not write), the reference writer agrees, and reading those bytes again
//     gives the same;
//   - with one memory array an entry short: InsufficientMemory, or the same status as before.
//
// @req 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_header_reader.hpp"
#include "header_support.hpp"

#include <algorithm>

namespace {

using ccsds123::BandParams;
using ccsds123::SideInformation;
using ccsds123::Status;
using testing123::require;
using namespace testing123::header;
namespace format = inputfmt::header_reader;

constexpr std::size_t kFallbackBands = 64;

SideInformation declared(unsigned control) {
    SideInformation supplied;
    for (std::size_t i = 0; i < kSideKinds.size(); ++i) {
        supplied.*kSideKinds[i] = ((control >> i) & 1U) != 0U;
    }
    return supplied;
}

/// Side values that are valid whatever the parameters are: all zeros. With invalid side values
/// the memory keeps its markers, none of which is valid.
void prepare(std::uint8_t control, Storage &storage) {
    if ((control & format::kInvalidSideValues) != 0U) {
        return;
    }
    for (BandParams &band : storage.bands) {
        band.damping = 0U;
        band.offset = 0U;
        band.intra_band_offset = 0;
        band.inter_band_offset.fill(0);
        band.directional_weight_init.fill(0);
        band.central_weight_init.fill(0);
    }
    std::ranges::fill(storage.accumulators, std::uint8_t{0});
}

/// The memory for an input: what read_header_sizes says, or, when it fails, per-band arrays for
/// the NZ of the Z Size field, but no more than 64 (read_header then fails in the Image Metadata
/// too, and large arrays would only slow the fuzzer down), and a little room for tables.
Capacity capacity_for(const std::vector<std::uint8_t> &data, Status sizes_status,
                      const ccsds123::HeaderSizes &sizes) {
    if (sizes_status == Status::Ok) {
        require(sizes.supplementary_element_count <= data.size() * 8U);
        return Capacity{.bands = sizes.image.nz,
                        .accumulators = sizes.image.nz,
                        .tables = sizes.supplementary_table_count,
                        .elements = static_cast<std::size_t>(sizes.supplementary_element_count)};
    }
    // Z Size is in bytes 5 and 6 (table 5-3).
    const std::size_t z_size = data.size() > 6U ? (std::size_t{data[5]} << 8U) | data[6] : 1U;
    const std::size_t nz = z_size == 0U ? kFallbackBands : std::min(z_size, kFallbackBands);
    return Capacity{.bands = nz, .accumulators = nz, .tables = 15U, .elements = 4096U};
}

void require_status_allowed(Status status, std::uint8_t control) {
    const bool from_input = status == Status::Ok || status == Status::InvalidCodedData ||
                            status == Status::TruncatedData ||
                            status == Status::InsufficientMemory ||
                            status == Status::MissingSideInformation;
    const bool from_side_values =
        (control & format::kInvalidSideValues) != 0U &&
        (status == Status::InvalidPredictorParameter || status == Status::InvalidEncodingParameter);
    require(from_input || from_side_values);
}

void check_accepted(const std::vector<std::uint8_t> &data, std::uint8_t control,
                    const Capacity &capacity, const Parsed &parsed, std::int64_t bits_read) {
    require(valid(parsed.image, parsed.predictor, parsed.encoding, parsed.header));
    require(covers(declared(control), needed_side_information(parsed.image, parsed.predictor,
                                                              parsed.encoding, parsed.header)));
    const std::vector<std::uint8_t> written =
        write(parsed.image, parsed.predictor, parsed.encoding, parsed.header);
    require(bits_read == static_cast<std::int64_t>(written.size()) * 8);
    require(written.size() <= data.size());
    require(std::equal(written.begin(), written.end(), data.begin()));
    require(written == reference123::header::encode({.image = parsed.image,
                                                     .predictor = parsed.predictor,
                                                     .encoding = parsed.encoding,
                                                     .header = parsed.header}));
    Storage storage(capacity);
    prepare(control, storage);
    Parsed again = marker_parsed();
    require(read(written, storage, declared(control), again) == Status::Ok);
    require_same(again, parsed);
}

void check_missing(const std::vector<std::uint8_t> &data, std::uint8_t control,
                   const Capacity &capacity, const Parsed &parsed) {
    require(!covers(declared(control), needed_side_information(parsed.image, parsed.predictor,
                                                               parsed.encoding, parsed.header)));
    Storage storage(capacity);
    prepare(control, storage);
    Parsed again = marker_parsed();
    const Status status = read(data, storage, declared(format::kSupplyAll), again);
    require(status != Status::MissingSideInformation);
    require_status_allowed(status, control);
    require((control & format::kInvalidSideValues) != 0U || status == Status::Ok);
}

void check_short_memory(const std::vector<std::uint8_t> &data, const format::Input &in,
                        Capacity capacity, Status status) {
    constexpr std::array<std::size_t Capacity::*, 4> arrays = {
        &Capacity::bands, &Capacity::accumulators, &Capacity::tables, &Capacity::elements};
    const auto array = arrays[in.shorten % arrays.size()];
    if (capacity.*array == 0U) {
        return;
    }
    --(capacity.*array);
    Storage storage(capacity);
    prepare(in.control, storage);
    Parsed parsed = marker_parsed();
    const Status shortened = read(data, storage, declared(in.control), parsed);
    require(shortened == status || shortened == Status::InsufficientMemory);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const format::Input in = format::parse({data, size});
    // in.data is a copy of exactly the length of the compressed image.
    testing123::SimpleBitSource source(in.data);
    ccsds123::HeaderSizes sizes;
    const Status sizes_status = ccsds123::read_header_sizes(source, sizes);
    require(sizes_status == Status::Ok || sizes_status == Status::InvalidCodedData ||
            sizes_status == Status::TruncatedData);

    const Capacity capacity = capacity_for(in.data, sizes_status, sizes);
    Storage storage(capacity);
    prepare(in.control, storage);
    Parsed parsed = marker_parsed();
    std::int64_t bits_read = 0;
    const Status status = read(in.data, storage, declared(in.control), parsed, &bits_read);
    require_status_allowed(status, in.control);
    if (sizes_status == Status::Ok) {
        require(status != Status::InsufficientMemory);
    } else {
        require(status == sizes_status || status == Status::InsufficientMemory);
    }
    if (status == Status::Ok) {
        check_accepted(in.data, in.control, capacity, parsed, bits_read);
    } else if (status == Status::MissingSideInformation) {
        check_missing(in.data, in.control, capacity, parsed);
    }
    if ((in.control & format::kShortMemory) != 0U) {
        check_short_memory(in.data, in, capacity, status);
    }
    return 0;
}
