// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the AAT side information of a collection header (core/side_info_aat.hpp). Input format:
// format_header.hpp (AatSideInput).
//
// Properties:
//   - the side information that the core writes (tables 5-6 and 5-7: K, F, Psi, NZ modulo 2^16, the
//     Repeat field, then for each stored region the bit depth of the elements of V and of Q, modulo
//     2^5, and the elements in two's complement, V then Q in raster order) equals the bits that the
//     reference builds field by field; the bit depth written is the smallest that holds every
//     element (the reader accepts any from 1 to 32);
//   - the reader returns the same fields and elements; with Repeat set only one region is stored;
//   - the reader refuses a reserved bit that is set, a Region Height of 6 or 7, K = 0, an Input Z
//   Size
//     that is not NZ modulo 2^16, and reports truncated data for every shorter length; too small a
//     memory is refused as InsufficientMemory;
//   - the writer refuses K of 0 or above 65535, F that is not a power of two up to 32, Psi above 31
//   and
//     elements out of the 32-bit range.
//
// @req 5.4.4.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_header.hpp"
#include "output_side.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using namespace ccsds122x1;
using testing122x1::require;

/// The refusals of the reader and the writer on the first collection of an input.
///
/// @param[in] in the input.
// NOLINTNEXTLINE(readability-function-size): a list of refusals, one per line
void check_refusals(const inputfmt::header::AatSideInput &in) {
    const AatSideContext context{.bands = static_cast<std::uint32_t>(in.bands),
                                 .outputs = static_cast<std::uint32_t>(in.outputs)};
    const AatSideFields fields = testing122x1::aat_fields(in, 0);
    std::vector<std::int32_t> vectors = in.collections[0].vectors;
    std::vector<std::int32_t> matrices = in.collections[0].matrices;
    const AatCollectionInfo info{.vectors = ArrayView<std::int32_t>(vectors.data(), vectors.size()),
                                 .matrices =
                                     ArrayView<std::int32_t>(matrices.data(), matrices.size())};
    std::vector<std::uint8_t> bytes(aat_side_info_bits(context, fields, info) / 8U + 8U);
    BitWriter writer(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
    require(write_aat_side_info(writer, context, fields, info) == Status::Ok);
    const std::size_t length = (writer.bit_count() + 7U) / 8U;
    const std::vector<std::uint8_t> exact(bytes.begin(),
                                          bytes.begin() + static_cast<std::ptrdiff_t>(length));
    std::vector<std::int32_t> back_vectors(vectors.size());
    std::vector<std::int32_t> back_matrices(matrices.size());
    const auto read = [&](const std::vector<std::uint8_t> &data, std::size_t vector_room) {
        AatSideFields out;
        BitReader reader(ArrayView<const std::uint8_t>(data.data(), data.size()));
        const AatCollectionInfo back{
            .vectors = ArrayView<std::int32_t>(back_vectors.data(), vector_room),
            .matrices = ArrayView<std::int32_t>(back_matrices.data(), back_matrices.size())};
        return read_aat_side_info(reader, context, out, back);
    };
    require(read(exact, back_vectors.size()) == Status::Ok);
    for (std::size_t cut = 0; cut < length; ++cut) {
        const std::vector<std::uint8_t> shorter(exact.begin(),
                                                exact.begin() + static_cast<std::ptrdiff_t>(cut));
        require(read(shorter, back_vectors.size()) == Status::TruncatedData);
    }
    require(read(exact, back_vectors.size() - 1U) == Status::InsufficientMemory);
    {
        // too small a memory for the matrices
        AatSideFields out;
        BitReader reader(ArrayView<const std::uint8_t>(exact.data(), exact.size()));
        const AatCollectionInfo small{
            .vectors = ArrayView<std::int32_t>(back_vectors.data(), back_vectors.size()),
            .matrices = ArrayView<std::int32_t>(back_matrices.data(), back_matrices.size() - 1U)};
        require(read_aat_side_info(reader, context, out, small) == Status::InsufficientMemory);
    }
    // reserved bits: bit 40 is Repeat, bits 41 to 47 are reserved
    std::vector<std::uint8_t> changed = exact;
    changed[5] ^= 0x01U;
    require(read(changed, back_vectors.size()) == Status::InvalidCodedData);
    // the reserved bits of the prefix of the first stored region: 48 to 50 and 56 to 58
    for (const std::size_t at : {std::size_t{6}, std::size_t{7}}) {
        changed = exact;
        changed[at] ^= 0x80U;
        require(read(changed, back_vectors.size()) == Status::InvalidCodedData);
    }
    // Region Height 6 and 7: bits 16 to 18
    for (const unsigned code : {6U, 7U}) {
        changed = exact;
        changed[2] = static_cast<std::uint8_t>((changed[2] & 0x1FU) | (code << 5U));
        require(read(changed, back_vectors.size()) == Status::InvalidCodedData);
    }
    // K = 0
    changed = exact;
    changed[0] = 0;
    changed[1] = 0;
    require(read(changed, back_vectors.size()) == Status::InvalidCodedData);
    // Input Z Size different from NZ modulo 2^16
    changed = exact;
    changed[4] ^= 0x01U;
    require(read(changed, back_vectors.size()) == Status::InvalidCodedData);
    // the writer
    const auto refuse = [&](const AatSideFields &f, const AatCollectionInfo &i) {
        BitWriter w(ArrayView<std::uint8_t>(bytes.data(), bytes.size()));
        return write_aat_side_info(w, context, f, i) == Status::InvalidParameter &&
               w.bit_count() == 0;
    };
    AatSideFields bad = fields;
    bad.regions = 0;
    require(refuse(bad, info));
    bad.regions = 65536;
    require(refuse(bad, info));
    for (const unsigned height : {0U, 3U, 64U}) {
        bad = fields;
        bad.region_height = height;
        require(refuse(bad, info));
    }
    bad = fields;
    bad.psi = 32;
    require(refuse(bad, info));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    require(testing122x1::side_aat_output(input) == testing122x1::side_aat_reference_output(input));
    check_refusals(inputfmt::header::parse_aat_side(input));
    return 0;
}
