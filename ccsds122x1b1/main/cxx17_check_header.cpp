// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Shows that the hardware-ready core compiles as strict C++17: this program includes the headers of
// the collection header, its side information, the collection plan and the flips of a collection,
// and runs a header through the writer and the reader. It is compiled with -std=c++17 -Wpedantic
// and warnings as errors (see ../CMakeLists.txt), and run as a test.
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/bit_io.hpp>
#include <ccsds122x1b1/core/collection_header.hpp>
#include <ccsds122x1b1/core/collection_plan.hpp>
#include <ccsds122x1b1/core/pot_flips.hpp>
#include <ccsds122x1b1/core/side_info_aat.hpp>
#include <ccsds122x1b1/core/side_info_pot.hpp>

#include <array>
#include <cstdint>

static_assert(__cplusplus == 201703L, "the core check is compiled as strict C++17");

// Padding (5.4.5): 32 + 40 bits is 72 = 9 bytes, so 7 bytes of padding to a word of 8 bytes.
static_assert(ccsds122x1::padding_bits(72U, 1U) == 0U && ccsds122x1::padding_bits(72U, 8U) == 56U &&
              ccsds122x1::padding_bits(73U, 1U) == 7U);
static_assert(ccsds122x1::kMandatoryMetadataBits + ccsds122x1::kSetupMetadataBits == 72U);
static_assert(ccsds122x1::signed_width(0) == 1U && ccsds122x1::signed_width(-1) == 1U &&
              ccsds122x1::signed_width(1) == 2U && ccsds122x1::signed_width(-128) == 8U &&
              ccsds122x1::signed_width(128) == 9U);

namespace {

/// Writes the mandatory and setup parts and a pair of side information and reads them back.
///
/// @return whether everything came back.
bool run() {
    std::array<std::uint8_t, 32> bytes{};
    ccsds122x1::BitWriter writer(ccsds122x1::ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
    ccsds122x1::MandatoryMetadata mandatory;
    mandatory.segments_per_band = 65536U;
    mandatory.first_collection = true;
    mandatory.setup_present = true;
    ccsds122x1::SetupMetadata setup;
    setup.transformed_bands = 3U;
    setup.upshift = 2U;
    setup.bit_depth = 16U;
    setup.word_size = 8U;
    setup.transform = ccsds122x1::SpectralTransform::Aat;
    bool ok = ccsds122x1::write_mandatory_metadata(writer, mandatory) == ccsds122x1::Status::Ok &&
              ccsds122x1::write_setup_metadata(writer, setup) == ccsds122x1::Status::Ok;
    const ccsds122x1::AatSideContext context{3U, 1U};
    ccsds122x1::AatSideFields fields;
    fields.region_height = 8U;
    fields.psi = 3U;
    fields.repeat = true;
    fields.regions = 2U;
    std::array<std::int32_t, 3> vector{1, -2, 3};
    std::array<std::int32_t, 3> matrix{4, 5, -6};
    const ccsds122x1::AatCollectionInfo info{
        ccsds122x1::ArrayView<std::int32_t>(vector.data(), vector.size()),
        ccsds122x1::ArrayView<std::int32_t>(matrix.data(), matrix.size())};
    ok = ok &&
         ccsds122x1::write_aat_side_info(writer, context, fields, info) == ccsds122x1::Status::Ok;
    ccsds122x1::write_padding(writer, setup.word_size);
    ok = ok && !writer.overflowed() && writer.bit_count() % 64U == 0U;

    ccsds122x1::BitReader reader(
        ccsds122x1::ArrayView<const std::uint8_t>(bytes.data(), bytes.size()));
    ccsds122x1::MandatoryMetadata mandatory_back;
    ccsds122x1::SetupMetadata setup_back;
    ok = ok &&
         ccsds122x1::read_mandatory_metadata(reader, mandatory_back) == ccsds122x1::Status::Ok &&
         ccsds122x1::read_setup_metadata(reader, setup_back) == ccsds122x1::Status::Ok &&
         mandatory_back.segments_per_band == 65536U && setup_back.word_size == 8U &&
         setup_back.bit_depth == 16U;
    ccsds122x1::AatSideFields fields_back;
    std::array<std::int32_t, 3> vector_back{};
    std::array<std::int32_t, 3> matrix_back{};
    const ccsds122x1::AatCollectionInfo back{
        ccsds122x1::ArrayView<std::int32_t>(vector_back.data(), vector_back.size()),
        ccsds122x1::ArrayView<std::int32_t>(matrix_back.data(), matrix_back.size())};
    ok = ok &&
         ccsds122x1::read_aat_side_info(reader, context, fields_back, back) ==
             ccsds122x1::Status::Ok &&
         ccsds122x1::read_padding(reader, setup_back.word_size) == ccsds122x1::Status::Ok &&
         vector_back == vector && matrix_back == matrix && fields_back.repeat;
    return ok;
}

} // namespace

int main() { return run() ? 0 : 1; }
