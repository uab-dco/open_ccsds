// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the packaging of the coded data through the library: the file format of section 7
// (compress_file, parse_file_header, decompress_file) and the packets of 5.3 (compress_packet,
// decompress_packet). Input format: format_container.hpp, three modes.
//
// Properties, mode 0 (a file from parameters and samples):
//   - the file is the 96 bits of literal_headers.hpp, the coded data sets of the literal model of
//   the
//     coder (and of the independent reference model) for the padded input, and zero fill bits up to
//     a multiple of B bytes of the whole file; refused parameters, B and N = 0 are refused;
//   - it decodes to the samples and to its own size, also with other bytes after it and when two
//     files follow one another; room for fewer than N samples is refused; every strict beginning is
//     refused as truncated; a fill bit that is one is invalid.
// Mode 1 (decode first): the header is read or refused; when the file is accepted it decodes again
//   after being compressed anew (to a possibly different but equivalent stream), and every strict
//   beginning of the accepted file is truncated.
// Mode 2 (packets): packets that cover the input one after another, each ending on a byte boundary,
//   each with l CDSes except the last (fewer), each decoded alone from its bytes to the samples it
//   covers (also with more zero fill after it, and not with a fill bit that is one); the coded data
//   sets equal those of the reference model for the samples of the packet, except a run of
//   all-zeros blocks that the end of the packet cuts (which is not ROS).
//
// @req 5.3, 7.2, G120 5.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/ccsds121.hpp>
#include <devtool/fuzz.hpp>

#include "coder_run.hpp"
#include "container_run.hpp"
#include "format_container.hpp"
#include "literal_encoder.hpp"
#include "literal_headers.hpp"
#include "output_support.hpp"
#include "reference/encoder.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using ccsds121::Error;
using ccsds121::Params;
using testing121::require;
using Bytes = std::vector<std::uint8_t>;
using Samples = std::vector<std::int64_t>;

/// @param[in] size the number of bytes of a file.
/// @return the cuts to try: all of them for a short file, otherwise a few.
std::vector<std::size_t> cuts_of(std::size_t size) {
    std::vector<std::size_t> cuts;
    for (std::size_t cut = 0; cut < size; ++cut) {
        if (size <= 96U || cut < 24U || size - cut < 24U || cut % 61U == 0U) {
            cuts.push_back(cut);
        }
    }
    return cuts;
}

void check_file(const inputfmt::container::Input &in, std::span<const std::uint8_t> input) {
    const Params &p = in.coded.params;
    const Samples &samples = in.coded.samples;
    const bool valid = ccsds121::validate_params(p) == ccsds121::Status::Ok && !samples.empty() &&
                       in.word_size >= 1U && in.word_size <= 8U;
    Bytes out(valid ? ccsds121::max_file_bytes(p, samples.size(), in.word_size) : 64U, 0xAAU);
    const auto made = ccsds121::compress_file(p, in.word_size, samples, out);
    require(made.has_value() == valid);
    if (!valid) {
        require(made.error() == Error::InvalidParameter);
        require(testing121::container_output(input) == "invalid\n");
        return;
    }
    const std::size_t size = *made;
    const Samples padded = literal121::pad(p, samples);
    std::string body;
    for (const literal121::Cds &cds : literal121::encode(p, padded)) {
        body += cds.bits;
    }
    ccsds121::FileHeader header;
    header.params = p;
    header.word_size = in.word_size;
    header.sample_count = samples.size();
    const std::string head = literal121::file_header(header);
    require(head.size() == 96U);
    const std::uint64_t bits = head.size() + body.size();
    require(size == ccsds121::file_size_bytes(bits, in.word_size));
    require(size % in.word_size == 0U && size <= out.size());
    const std::span<const std::uint8_t> file(out.data(), size);
    require(testing121::bits_text(file, size * 8U) ==
            head + body + std::string(size * 8U - bits, '0'));
    require(ref121::encode(testing121::model_params(p), padded).bits == body);
    require(testing121::container_output(input) == "file " + testing121::hex(file) + "\n");

    // The header alone, and decoding.
    const auto parsed = ccsds121::parse_file_header(file);
    require(parsed.has_value() && parsed->sample_count == samples.size() &&
            parsed->word_size == in.word_size && parsed->params.resolution == p.resolution &&
            parsed->params.block_size == p.block_size &&
            parsed->params.reference_interval == p.reference_interval &&
            parsed->params.restricted == p.restricted && parsed->params.sense == p.sense &&
            parsed->params.preprocessor == p.preprocessor);
    Samples back(samples.size());
    const auto decoded = ccsds121::decompress_file(file, back);
    require(decoded.has_value() && decoded->bytes == size && back == samples);
    Bytes longer(file.begin(), file.end());
    longer.insert(longer.end(), file.begin(), file.end()); // a second file after the first
    Samples second(samples.size());
    const auto first = ccsds121::decompress_file(longer, back);
    const auto next = ccsds121::decompress_file(std::span(longer).subspan(size), second);
    require(first.has_value() && first->bytes == size && next.has_value() && next->bytes == size &&
            second == samples);
    if (samples.size() > 1U) {
        Samples small(samples.size() - 1U);
        const auto room = ccsds121::decompress_file(file, small);
        require(!room.has_value() && room.error() == Error::OutputOverflow);
    }
    for (const std::size_t cut : cuts_of(size)) {
        const auto part = ccsds121::decompress_file(file.first(cut), back);
        require(!part.has_value() && part.error() == Error::TruncatedData);
    }
    // A sample outside the range, above and below, and a file that does not fit.
    Samples bad = samples;
    bad[0] = ccsds121::sample_max(p.resolution, p.sense) + 1;
    const auto above = ccsds121::compress_file(p, in.word_size, bad, out);
    require(!above.has_value() && above.error() == Error::InvalidSamples);
    bad[0] = ccsds121::sample_min(p.resolution, p.sense) - 1;
    const auto below = ccsds121::compress_file(p, in.word_size, bad, out);
    require(!below.has_value() && below.error() == Error::InvalidSamples);
    const auto full =
        ccsds121::compress_file(p, in.word_size, samples, std::span(out).first(size - 1U));
    require(!full.has_value() && full.error() == Error::OutputOverflow);
    if (size * 8U > bits) { // a fill bit that is one
        Bytes dirty(file.begin(), file.end());
        dirty[bits / 8U] = static_cast<std::uint8_t>(dirty[bits / 8U] | (0x80U >> (bits % 8U)));
        const auto wrong = ccsds121::decompress_file(dirty, back);
        require(!wrong.has_value() && wrong.error() == Error::InvalidCodedData);
    }
}

/// The checks of a header that the library makes before it writes one, at the edges of every
/// range (a sample count of 2^48 cannot be given as an array).
void check_header_validation() {
    ccsds121::FileHeader header;
    require(ccsds121::validate_file_header(header) == ccsds121::Status::Ok);
    header.sample_count = ccsds121::kMaxFileSamples;
    require(ccsds121::validate_file_header(header) == ccsds121::Status::Ok);
    header.sample_count = ccsds121::kMaxFileSamples + 1U;
    require(ccsds121::validate_file_header(header) == ccsds121::Status::InvalidParameter);
    header.sample_count = 0U;
    require(ccsds121::validate_file_header(header) == ccsds121::Status::InvalidParameter);
    header.sample_count = 1U;
    header.word_size = 0U;
    require(ccsds121::validate_file_header(header) == ccsds121::Status::InvalidParameter);
    header.word_size = 9U;
    require(ccsds121::validate_file_header(header) == ccsds121::Status::InvalidParameter);
    header.word_size = 8U;
    header.params.block_size = 12U;
    require(ccsds121::validate_file_header(header) == ccsds121::Status::InvalidParameter);
}

void check_decode_first(const inputfmt::container::Input &in, std::span<const std::uint8_t> input) {
    const std::string output = testing121::container_output(input);
    check_header_validation();
    const auto header = ccsds121::parse_file_header(in.bytes);
    if (!header.has_value()) {
        require(header.error() == Error::TruncatedData ||
                header.error() == Error::InvalidCodedData || header.error() == Error::Unsupported);
        require(header.error() != Error::TruncatedData || in.bytes.size() < 12U);
        Samples room(4);
        const auto file = ccsds121::decompress_file(in.bytes, room);
        require(!file.has_value() && file.error() == header.error());
        return;
    }
    require(ccsds121::validate_file_header(*header) == ccsds121::Status::Ok);
    if (header->sample_count > testing121::kDecodeLimit) {
        Samples room(testing121::kDecodeLimit);
        const auto file = ccsds121::decompress_file(in.bytes, room);
        require(!file.has_value() && file.error() == Error::OutputOverflow);
        return;
    }
    Samples samples(header->sample_count);
    const auto file = ccsds121::decompress_file(in.bytes, samples);
    if (!file.has_value()) {
        require(file.error() == Error::TruncatedData || file.error() == Error::InvalidCodedData);
        return;
    }
    require(file->bytes <= in.bytes.size() && file->bytes >= 12U &&
            file->bytes % file->header.word_size == 0U);
    require(output == "header " + testing121::describe(header->params) +
                          " B=" + std::to_string(header->word_size) +
                          " N=" + std::to_string(header->sample_count) + "\nok " +
                          std::to_string(file->bytes) + " bytes\n");
    // Compressed anew, the samples give the same file: the decompressor accepts only what the
    // compressor writes.
    Bytes again(ccsds121::max_file_bytes(header->params, samples.size(), header->word_size), 0U);
    const auto made = ccsds121::compress_file(header->params, header->word_size, samples, again);
    require(made.has_value() && *made == file->bytes);
    const std::span<const std::uint8_t> exact = in.bytes.first(file->bytes);
    require(std::ranges::equal(std::span(again).first(*made), exact));
    Samples scratch(samples.size());
    for (const std::size_t cut : cuts_of(exact.size())) {
        const auto part = ccsds121::decompress_file(exact.first(cut), scratch);
        require(!part.has_value() && part.error() == Error::TruncatedData);
    }
}

/// The refusals of the packet functions, each for one reason alone.
void check_packet_refusals(const Params &p, std::uint32_t l, std::span<const std::int64_t> left,
                           std::size_t bytes, std::span<const std::uint8_t> packet) {
    Bytes out(1U << 16U, 0U);
    Samples room(left.size());
    Params bad = p;
    bad.block_size = 12U;
    const auto refused = [](const auto &result, Error error) {
        return !result.has_value() && result.error() == error;
    };
    require(refused(ccsds121::compress_packet(bad, l, left, out), Error::InvalidParameter));
    require(refused(ccsds121::compress_packet(p, 0U, left, out), Error::InvalidParameter));
    require(refused(ccsds121::compress_packet(p, 4097U, left, out), Error::InvalidParameter));
    require(refused(ccsds121::compress_packet(p, l, {}, out), Error::InvalidParameter));
    require(refused(ccsds121::decompress_packet(bad, l, left.size(), packet, room),
                    Error::InvalidParameter));
    require(refused(ccsds121::decompress_packet(p, 0U, left.size(), packet, room),
                    Error::InvalidParameter));
    require(refused(ccsds121::decompress_packet(p, 4097U, left.size(), packet, room),
                    Error::InvalidParameter));
    require(refused(ccsds121::decompress_packet(p, l, 0U, packet, room), Error::InvalidParameter));
    require(refused(ccsds121::compress_packet(p, l, left, std::span(out).first(bytes - 1U)),
                    Error::OutputOverflow));
    Samples wrong(left.begin(), left.end());
    wrong[0] = ccsds121::sample_max(p.resolution, p.sense) + 1;
    require(refused(ccsds121::compress_packet(p, l, wrong, out), Error::InvalidSamples));
}

void check_packets(const inputfmt::container::Input &in, std::span<const std::uint8_t> input) {
    const Params &p = in.coded.params;
    const Samples &samples = in.coded.samples;
    const std::uint32_t l = in.cds_per_packet;
    const bool valid = ccsds121::validate_params(p) == ccsds121::Status::Ok && !samples.empty() &&
                       l >= 1U && l <= 4096U;
    Bytes out(1U << 16U, 0xAAU);
    if (!valid) {
        const auto made = ccsds121::compress_packet(p, l, samples, out);
        require(!made.has_value() && made.error() == Error::InvalidParameter);
        require(testing121::container_output(input) == "invalid\n");
        return;
    }
    std::size_t at = 0;
    std::string listing;
    while (at < samples.size()) {
        const std::span<const std::int64_t> left = std::span(samples).subspan(at);
        const auto made = ccsds121::compress_packet(p, l, left, out);
        require(made.has_value());
        const bool last = made->samples == left.size();
        require(made->samples >= 1U && made->samples <= left.size());
        require(last || made->samples % p.block_size == 0U);
        require(made->bytes >= 1U && made->bytes <= out.size());
        const std::span<const std::uint8_t> packet(out.data(), made->bytes);
        listing += "packet " + std::to_string(made->samples) + " " + testing121::hex(packet) + "\n";

        // The independent model codes the same samples: the same CDSes, l of them (fewer in the
        // last packet), equal in bits except a cut run.
        const Samples covered(left.begin(),
                              left.begin() + static_cast<std::ptrdiff_t>(made->samples));
        const Samples padded = literal121::pad(p, covered);
        const ref121::Encoded model = ref121::encode(testing121::model_params(p), padded);
        const std::vector<literal121::Cds> literal = literal121::encode(p, padded);
        require(model.error.empty() && model.cds.size() == literal.size());
        require(last ? model.cds.size() <= l : model.cds.size() == l);
        bool cut_run = false;
        std::string bits;
        for (std::size_t i = 0; i < literal.size(); ++i) {
            cut_run = !last && i + 1U == literal.size() && model.cds[i].option == "ZB";
            require(cut_run || model.cds[i].bits == literal[i].bits);
            bits += cut_run ? std::string() : model.cds[i].bits;
        }
        const std::string text = testing121::bits_text(packet, made->bytes * 8U);
        require(text.starts_with(bits));
        if (!cut_run) {
            require(bits == model.bits && made->bytes == (bits.size() + 7U) / 8U);
            require(text.find('1', bits.size()) == std::string::npos);
        }

        // Decoded alone from its bytes.
        Samples back(left.size());
        const auto decoded = ccsds121::decompress_packet(p, l, left.size(), packet, back);
        require(decoded.has_value() && *decoded == made->samples);
        require(std::equal(covered.begin(), covered.end(), back.begin()));
        Bytes more(packet.begin(), packet.end());
        more.push_back(0U); // more fill than a byte boundary needs: accepted
        const auto padded_ok = ccsds121::decompress_packet(p, l, left.size(), more, back);
        require(padded_ok.has_value() && *padded_ok == made->samples);
        more.back() = 1U;
        const auto dirty = ccsds121::decompress_packet(p, l, left.size(), more, back);
        require(!dirty.has_value() && dirty.error() == Error::InvalidCodedData);
        const auto part =
            ccsds121::decompress_packet(p, l, left.size(), packet.first(made->bytes - 1U), back);
        require(!part.has_value() && part.error() == Error::TruncatedData);
        if (left.size() > 1U) {
            Samples small(left.size() - 1U);
            const auto room = ccsds121::decompress_packet(p, l, left.size(), packet, small);
            require(!room.has_value() && room.error() == Error::OutputOverflow);
        }
        if (at == 0U) {
            check_packet_refusals(p, l, left, made->bytes, packet);
        }
        at += static_cast<std::size_t>(made->samples);
    }
    require(testing121::container_output(input) == listing);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::container::Input in = inputfmt::container::parse(input);
    if (in.mode == inputfmt::container::kFile) {
        check_file(in, input);
    } else if (in.mode == inputfmt::container::kDecodeFirst) {
        check_decode_first(in, input);
    } else {
        check_packets(in, input);
    }
    return 0;
}
