// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the Source Data Field of the Compression Identification Packet (6.3.3) through the
// library (write_cip, read_cip). Input format: format_cip.hpp.
//
// Properties:
//   - fields that are valid are written to the bits that literal_headers.hpp gives (8 octets, 10
//     with the Extended Parameters subfield exactly when J > 16, r > 256 or the Restricted set),
//     then the ICS; invalid fields (and an ICS that does not begin with '10') are refused; a
//     smaller output is refused;
//   - what is written is read back to the same fields, with the ICS found after them; every
//   beginning
//     shorter than the fields is refused as truncated;
//   - decode first: for any octets, a refusal is a truncation, an invalid field or an unsupported
//     value, never anything else; what is read is written again to the same octets (the codes
//     of an absent preprocessor, which the CIP ignores, excepted) and read again to the same
//     fields.
//
// @req 6.3.3, 6.2.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/ccsds121.hpp>
#include <devtool/fuzz.hpp>

#include "container_run.hpp"
#include "format_cip.hpp"
#include "literal_headers.hpp"
#include "output_support.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds121::CipFields;
using ccsds121::Error;
using testing121::require;

/// @return whether two sets of fields are the same.
bool same(const CipFields &a, const CipFields &b) {
    return a.packet_count == b.packet_count && a.technique == b.technique &&
           a.cds_per_packet == b.cds_per_packet && a.params.resolution == b.params.resolution &&
           a.params.block_size == b.params.block_size &&
           a.params.reference_interval == b.params.reference_interval &&
           a.params.restricted == b.params.restricted && a.params.sense == b.params.sense &&
           a.params.preprocessor == b.params.preprocessor;
}

/// The sequence flags of the packets of a group (6.2.2.2): 01 for the CIP, 10 for the last packet
/// with data, 00 for the others.
void check_sequence_flags(std::uint32_t packet_count) {
    using ccsds121::SequenceFlags;
    require(ccsds121::group_sequence_flags(0U, packet_count) == SequenceFlags::First);
    require(static_cast<unsigned>(SequenceFlags::First) == 1U &&
            static_cast<unsigned>(SequenceFlags::Last) == 2U &&
            static_cast<unsigned>(SequenceFlags::Continuing) == 0U &&
            static_cast<unsigned>(SequenceFlags::Single) == 3U);
    require(ccsds121::group_sequence_flags(packet_count, packet_count) == SequenceFlags::Last);
    if (packet_count > 1U) {
        require(ccsds121::group_sequence_flags(1U, packet_count) == SequenceFlags::Continuing);
    }
}

void check_fields(const inputfmt::cip::Input &in) {
    const bool ics_valid = in.ics.empty() || (in.ics[0] >> 6U) == 0b10U;
    const bool valid =
        ccsds121::validate_cip_fields(in.fields) == ccsds121::Status::Ok && ics_valid;
    std::vector<std::uint8_t> out(32, 0xAAU);
    const auto written = ccsds121::write_cip(in.fields, in.ics, out);
    require(written.has_value() == valid);
    if (!valid) {
        require(written.error() == Error::InvalidParameter);
        return;
    }
    const std::string literal = literal121::cip(in.fields);
    require(literal.size() % 8U == 0U);
    const std::size_t field_bytes = literal.size() / 8U;
    require(*written == field_bytes + in.ics.size());
    require(field_bytes == (ccsds121::extended_required(in.fields.params) ? 10U : 8U));
    require(testing121::bits_text(std::span(out).first(field_bytes), literal.size()) == literal);
    require(std::equal(in.ics.begin(), in.ics.end(),
                       out.begin() + static_cast<std::ptrdiff_t>(field_bytes)));
    const std::span<const std::uint8_t> field(out.data(), *written);

    const auto small = ccsds121::write_cip(in.fields, in.ics, std::span(out).first(*written - 1U));
    require(!small.has_value() && small.error() == Error::OutputOverflow);

    check_sequence_flags(in.fields.packet_count);
    const auto read = ccsds121::read_cip(field);
    require(read.has_value() && same(read->fields, in.fields));
    require(read->fields.has_ics == !in.ics.empty());
    require(std::equal(read->ics.begin(), read->ics.end(), in.ics.begin(), in.ics.end()));
    for (std::size_t cut = 0; cut < 8U; ++cut) {
        const auto part = ccsds121::read_cip(field.first(cut));
        require(!part.has_value() && part.error() == Error::TruncatedData);
    }
    require(testing121::cip_output(std::span<const std::uint8_t>(inputfmt::cip::serialize_fields(
                in.fields, in.ics))) == "cip " + testing121::hex(field) + "\n");
}

/// The reader of the core with a length that is not a whole number of octets, after the fields of
/// the first and of the second form: one bit more is no subfield and no ICS.
void check_odd_lengths(std::span<const std::uint8_t> raw) {
    for (const std::uint64_t total : {65U, 81U}) {
        if (total > std::uint64_t{raw.size()} * 8U) {
            continue;
        }
        ccsds121::UnpackerSource source(raw);
        CipFields fields;
        const ccsds121::Status status = ccsds121::read_cip_fields(source, total, fields);
        require(status != ccsds121::Status::Ok || total == 81U);
        require(status != ccsds121::Status::InvalidParameter);
    }
}

void check_bytes(const inputfmt::cip::Input &in) {
    check_odd_lengths(in.raw);
    const auto read = ccsds121::read_cip(in.raw);
    if (!read.has_value()) {
        require(read.error() == Error::TruncatedData || read.error() == Error::InvalidCodedData ||
                read.error() == Error::Unsupported);
        require(read.error() != Error::TruncatedData || in.raw.size() < 10U);
        require(in.raw.size() >= 8U || read.error() == Error::TruncatedData);
        return;
    }
    const CipFields &f = read->fields;
    require(ccsds121::validate_cip_fields(f) == ccsds121::Status::Ok);
    check_sequence_flags(f.packet_count);
    const std::size_t field_bytes = ccsds121::cip_fields_bits(f.params) / 8U;
    require(in.raw.size() == field_bytes + read->ics.size());
    require(read->ics.empty() == !f.has_ics);
    require(read->ics.empty() || (read->ics[0] >> 6U) == 0b10U);
    std::vector<std::uint8_t> again(in.raw.size() + 1U, 0U);
    const auto written = ccsds121::write_cip(f, read->ics, again);
    require(written.has_value() && *written == in.raw.size());
    if (f.params.preprocessor != ccsds121::PreprocessorMode::Absent) {
        require(std::equal(in.raw.begin(), in.raw.end(), again.begin()));
    }
    const auto second = ccsds121::read_cip(std::span<const std::uint8_t>(again).first(*written));
    require(second.has_value() && same(second->fields, f));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::cip::Input in = inputfmt::cip::parse({data, size});
    if (in.bytes_mode) {
        check_bytes(in);
    } else {
        check_fields(in);
    }
    return 0;
}
