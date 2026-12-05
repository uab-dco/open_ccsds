// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the Mandatory Metadata, the Setup Metadata and the Padding of a collection header
// (core/collection_header.hpp, core/bit_io.hpp). Input format: format_header.hpp.
//
// Properties, for every R (1 to 65536), NTZ (1 to 65536), U and D (also the pairs that the standard
// refuses), sample type, depth 1 to 16, word size W 1 to 8, spectral transform, first and last
// flags, with and without the Setup Metadata, and any number of bits that stand for the side
// information:
//   - the header that the core writes equals the header that the reference builds field by field
//   from
//     tables 5-1 and 5-2 (R, NTZ, n and W modulo 2^16, 2^16, 2^4 and 2^3), with the padding
//     of 5.4.5 (zero bits, the smallest number that makes a multiple of 8 W bits, none when it
//     already is), and the writer refuses what the standard does not allow (U - D above 5);
//   - the reader returns the fields (a modulo of zero is 2^16, 2^16, 16 and 8);
//   - for every bit of the header, inverted: the reader and the reference reader agree; a reserved
//     bit (5 of the Mandatory Metadata, 3 + 3 of the Setup Metadata) or a padding bit that is set
//     is refused; so is a pair U, D that the standard does not allow;
//   - for every length shorter than the header, the reader reports truncated data;
//   - the values that a writer must refuse are refused (R and NTZ outside 1 to 2^16, n outside 1 to
//     16, W outside 1 to 8, U or D above 15, U - D above 5, a spectral transform of 4 or more).
//
// @req 5.4.1, 5.4.2, 5.4.3, 5.4.5
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds122x1b1/core/collection_header.hpp>
#include <devtool/fuzz.hpp>

#include "format_header.hpp"
#include "output_header.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using testing122x1::require;

/// What the writer must refuse.
// NOLINTNEXTLINE(readability-function-size): a list of refusals, one per line
void check_refusals() {
    using namespace ccsds122x1;
    std::vector<std::uint8_t> memory(64);
    const auto writer = [&]() {
        return BitWriter(ArrayView<std::uint8_t>(memory.data(), memory.size()));
    };
    for (const std::uint32_t segments : {0U, 65537U, 4294967295U}) {
        MandatoryMetadata m;
        m.segments_per_band = segments;
        BitWriter w = writer();
        require(write_mandatory_metadata(w, m) == Status::InvalidParameter && w.bit_count() == 0);
    }
    const SetupMetadata good;
    require(validate_setup_metadata(good) == Status::Ok);
    SetupMetadata s = good;
    for (const std::uint32_t bands : {0U, 65537U}) {
        s = good;
        s.transformed_bands = bands;
        require(validate_setup_metadata(s) == Status::InvalidParameter);
    }
    for (const unsigned depth : {0U, 17U}) {
        s = good;
        s.bit_depth = depth;
        require(validate_setup_metadata(s) == Status::InvalidParameter);
    }
    for (const unsigned word : {0U, 9U}) {
        s = good;
        s.word_size = word;
        require(validate_setup_metadata(s) == Status::InvalidParameter);
    }
    s = good;
    s.upshift = 16;
    require(validate_setup_metadata(s) == Status::InvalidParameter);
    s = good;
    s.downshift = 16;
    require(validate_setup_metadata(s) == Status::InvalidParameter);
    s = good;
    s.upshift = 6;
    require(validate_setup_metadata(s) == Status::InvalidParameter);
    s = good;
    // A value outside the enum, to see it refused.
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    s.transform = static_cast<SpectralTransform>(4);
    require(validate_setup_metadata(s) == Status::InvalidParameter);
    BitWriter w = writer();
    require(write_setup_metadata(w, s) == Status::InvalidParameter && w.bit_count() == 0);
    // a memory that is too small: the writer notes it and keeps counting
    BitWriter small(ArrayView<std::uint8_t>(memory.data(), 3));
    const MandatoryMetadata m;
    require(write_mandatory_metadata(small, m) == Status::Ok && small.overflowed() &&
            small.bit_count() == kMandatoryMetadataBits);
}

/// Every inverted bit and every cut of the header of an input, core against reference.
///
/// @param[in] in the input (without a flip or a cut of its own).
void check_every_change(const inputfmt::header::HeaderInput &in) {
    using namespace testing122x1;
    const WrittenHeader header = core_header(in);
    if (header.refused) {
        return;
    }
    BitList list;
    for (const std::uint8_t byte : header.bytes) {
        list.put(byte, 8);
    }
    for (std::size_t bit = 0; bit < header.bits; ++bit) {
        std::vector<std::uint8_t> changed = header.bytes;
        changed[bit / 8U] ^= static_cast<std::uint8_t>(128U >> (bit % 8U));
        BitList changed_list = list;
        changed_list.bits[bit] = !changed_list.bits[bit];
        const DecodedHeader got = core_decode(in, changed);
        const DecodedHeader want = reference_decode(in, changed_list, -1);
        require(got.text == want.text && got.status == want.status);
        const bool reserved =
            (bit >= 27 && bit < 32) || (in.setup_present && ((bit >= 32 + 25 && bit < 32 + 28) ||
                                                             (bit >= 32 + 35 && bit < 32 + 38)));
        // The filler stands for the side information: zeros that the reader skips. What follows it
        // is the padding, and a padding bit that is set is refused.
        const std::size_t parts = 32U + (in.setup_present ? 40U : 0U) + in.filler;
        if (reserved || bit >= parts) {
            require(got.status == "invalid");
        }
    }
    for (std::size_t cut = 0; cut < header.bytes.size(); ++cut) {
        const std::vector<std::uint8_t> shorter(
            header.bytes.begin(), header.bytes.begin() + static_cast<std::ptrdiff_t>(cut));
        const DecodedHeader got = core_decode(in, shorter);
        require(got.status == "truncated");
        require(got.text == reference_decode(in, list, static_cast<long>(cut)).text);
    }
    const DecodedHeader whole = core_decode(in, header.bytes);
    require(whole.status == "ok");
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::header_output(input) == testing122x1::header_reference_output(input));
    check_refusals();
    inputfmt::header::HeaderInput in = inputfmt::header::parse_header(input);
    in.flip = inputfmt::header::kNoFlip;
    in.cut = inputfmt::header::kNoCut;
    check_every_change(in);
    return 0;
}
