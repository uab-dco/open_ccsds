// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The output functions of fuzz_cip and fuzz_container, and what the two harnesses share. The
// outputs are text, so that expected outputs worked out by hand can be read and reviewed; the
// harnesses call them and check properties, and main/check_expected.cpp compares the same text with
// sample/out/. Test code, not library code.
//
//   fuzz_cip        mode 0: "invalid" for fields that are refused, otherwise the octets of the
//                   Source Data Field in hexadecimal ("cip <hex>"). Mode 1: the refusal
//                   ("truncated", "invalid", "unsupported") or one line that names the fields.
//   fuzz_container  mode 0: "invalid", or "file <hex>". Mode 1: the refusal of the header, or
//                   "header ..." and then "ok <bytes> bytes" or the refusal of the decoding.
//                   Mode 2: "invalid", or one line "packet <samples> <hex>" per packet.
#ifndef CCSDS121X0B3_FUZZ_CONTAINER_RUN_HPP
#define CCSDS121X0B3_FUZZ_CONTAINER_RUN_HPP

#include <ccsds121x0b3/ccsds121.hpp>

#include "format_cip.hpp"
#include "format_container.hpp"
#include "literal_encoder.hpp"
#include "literal_headers.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace testing121 {

/// Decoding in a harness never gets more output room than this many samples (the encoder format
/// makes at most 4096), so that a header that asks for 2^48 samples costs nothing.
inline constexpr std::uint64_t kDecodeLimit = 8192;

/// @param[in] bytes any bytes.
/// @return them in lower-case hexadecimal.
[[nodiscard]] inline std::string hex(std::span<const std::uint8_t> bytes) {
    static constexpr std::string_view digits = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t b : bytes) {
        out.push_back(digits[b >> 4U]);
        out.push_back(digits[b & 0xFU]);
    }
    return out;
}

/// @param[in] error an error of the library.
/// @return its name in the outputs.
[[nodiscard]] inline std::string error_name(ccsds121::Error error) {
    switch (error) {
    case ccsds121::Error::InvalidParameter:
        return "invalid parameter";
    case ccsds121::Error::InvalidSamples:
        return "invalid samples";
    case ccsds121::Error::OutputOverflow:
        return "overflow";
    case ccsds121::Error::InvalidCodedData:
        return "invalid";
    case ccsds121::Error::TruncatedData:
        return "truncated";
    case ccsds121::Error::Unsupported:
        return "unsupported";
    }
    return "unknown";
}

/// @param[in] p valid parameters.
/// @return the parameters as words, for the outputs.
[[nodiscard]] inline std::string describe(const ccsds121::Params &p) {
    const char *mode =
        p.preprocessor == ccsds121::PreprocessorMode::Absent
            ? "absent"
            : (p.preprocessor == ccsds121::PreprocessorMode::Bypass ? "bypass" : "unit-delay");
    return std::string("n=") + std::to_string(p.resolution) + " J=" + std::to_string(p.block_size) +
           " r=" + std::to_string(p.reference_interval) +
           " set=" + (p.restricted ? "restricted" : "basic") +
           " sense=" + (p.sense == ccsds121::Sense::Signed ? "signed" : "unsigned") +
           " preprocessor=" + mode;
}

/// @param[in] data an input of fuzz_cip.
/// @return the output of the harness.
[[nodiscard]] inline std::string cip_output(std::span<const std::uint8_t> data) {
    const inputfmt::cip::Input in = inputfmt::cip::parse(data);
    if (in.bytes_mode) {
        const auto read = ccsds121::read_cip(in.raw);
        if (!read.has_value()) {
            return error_name(read.error()) + "\n";
        }
        const ccsds121::CipFields &f = read->fields;
        return "packets=" + std::to_string(f.packet_count) +
               " technique=" + std::to_string(static_cast<unsigned>(f.technique)) + " " +
               describe(f.params) + " l=" + std::to_string(f.cds_per_packet) +
               " ics=" + std::to_string(read->ics.size()) + "\n";
    }
    std::vector<std::uint8_t> out(32, 0U);
    const auto written = ccsds121::write_cip(in.fields, in.ics, out);
    if (!written.has_value()) {
        return "invalid\n";
    }
    return "cip " + hex(std::span(out).first(*written)) + "\n";
}

/// @param[in] data an input of fuzz_container.
/// @return the output of the harness.
[[nodiscard]] inline std::string container_output(std::span<const std::uint8_t> data) {
    const inputfmt::container::Input in = inputfmt::container::parse(data);
    const ccsds121::Params &p = in.coded.params;
    if (in.mode == inputfmt::container::kDecodeFirst) {
        const auto header = ccsds121::parse_file_header(in.bytes);
        if (!header.has_value()) {
            return error_name(header.error()) + "\n";
        }
        std::string out = "header " + describe(header->params) +
                          " B=" + std::to_string(header->word_size) +
                          " N=" + std::to_string(header->sample_count) + "\n";
        if (header->sample_count > kDecodeLimit) {
            return out + "too many samples\n";
        }
        std::vector<std::int64_t> samples(header->sample_count);
        const auto file = ccsds121::decompress_file(in.bytes, samples);
        if (!file.has_value()) {
            return out + error_name(file.error()) + "\n";
        }
        return out + "ok " + std::to_string(file->bytes) + " bytes\n";
    }
    if (ccsds121::validate_params(p) != ccsds121::Status::Ok || in.coded.samples.empty()) {
        return "invalid\n";
    }
    std::vector<std::uint8_t> bytes(ccsds121::max_file_bytes(p, in.coded.samples.size(), 8U) + 8U,
                                    0U);
    if (in.mode == inputfmt::container::kFile) {
        const auto size = ccsds121::compress_file(p, in.word_size, in.coded.samples, bytes);
        if (!size.has_value()) {
            return "invalid\n";
        }
        return "file " + hex(std::span(bytes).first(*size)) + "\n";
    }
    std::string out;
    std::span<const std::int64_t> left(in.coded.samples);
    while (!left.empty()) {
        const auto packet = ccsds121::compress_packet(p, in.cds_per_packet, left, bytes);
        if (!packet.has_value()) {
            return "invalid\n";
        }
        out += "packet " + std::to_string(packet->samples) + " " +
               hex(std::span(bytes).first(packet->bytes)) + "\n";
        left = left.subspan(static_cast<std::size_t>(packet->samples));
    }
    return out;
}

} // namespace testing121

#endif // CCSDS121X0B3_FUZZ_CONTAINER_RUN_HPP
