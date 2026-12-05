// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: what the compressor and decompressor tools do, as library calls: samples to octets of
// the sample layout, to a file, back to samples and to octets. Input format:
// format_tools_roundtrip.hpp; the same input format as fuzz_encoder follows its two first bytes.
//
// Properties:
//   - the octets that the layout gives for the samples (written one bit at a time by a model) are
//     read back to the samples, and the samples that the file decodes to give the same octets;
//   - the file is one the decoder accepts whole (its size is the size of the file, no other octet
//     is needed), it fits the bound max_file_bytes, and its number of samples is within what
//     max_decodable_samples allows for a file of that size (the bound that the decompressor tool
//     applies before it asks for memory);
//   - the same file made from the octets through the path of the tools is the file made from the
//     samples directly;
//   - a file with one octet after it is decoded to the same samples and the same size (the tool
//     refuses the extra octet, the library leaves it to the caller).
//
// @req 7.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds121x0b3/ccsds121.hpp>
#include <devtool/fuzz.hpp>

#include "format_tools_roundtrip.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using testing121::require;
using Bytes = std::vector<std::uint8_t>;

/// The layout of the octets, written one bit at a time.
///
/// @param[in] samples samples in the range of n bits.
/// @param[in] n the resolution.
/// @param[in] big_endian the order of the octets.
/// @return the octets: ceil(n / 8) for each sample, the two's complement of the sample in them.
Bytes model_octets(const std::vector<std::int64_t> &samples, std::uint32_t n, bool big_endian) {
    const std::size_t width = (n + 7U) / 8U;
    Bytes out;
    for (const std::int64_t x : samples) {
        const std::int64_t modulus = std::int64_t{1} << (8U * width);
        const std::uint64_t pattern = static_cast<std::uint64_t>(x < 0 ? x + modulus : x);
        Bytes octets(width, 0U);
        for (std::size_t bit = 0; bit < 8U * width; ++bit) {
            if (((pattern >> bit) & 1U) != 0U) {
                octets[bit / 8U] = static_cast<std::uint8_t>(octets[bit / 8U] | (1U << (bit % 8U)));
            }
        }
        if (big_endian) {
            std::reverse(octets.begin(), octets.end());
        }
        out.insert(out.end(), octets.begin(), octets.end());
    }
    return out;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const inputfmt::tools::Input in = inputfmt::tools::parse({data, size});
    const ccsds121::Params &p = in.coded.params;
    const std::vector<std::int64_t> &samples = in.coded.samples;
    if (ccsds121::validate_params(p) != ccsds121::Status::Ok || samples.empty()) {
        return 0;
    }
    const ccsds121::ByteOrder order =
        in.big_endian ? ccsds121::ByteOrder::Big : ccsds121::ByteOrder::Little;
    const Bytes octets = model_octets(samples, p.resolution, in.big_endian);
    require(octets.size() == samples.size() * ccsds121::sample_bytes(p.resolution));

    // The compressor tool: octets to samples to a file.
    std::vector<std::int64_t> read(samples.size(), 0);
    require(ccsds121::read_samples(octets, p.resolution, p.sense, order, read).has_value() &&
            read == samples);
    Bytes file(ccsds121::max_file_bytes(p, read.size(), in.word_size), 0xAAU);
    const auto made = ccsds121::compress_file(p, in.word_size, read, file);
    require(made.has_value() && *made <= file.size() && *made % in.word_size == 0U);
    file.resize(*made);
    Bytes direct(file.size() + 8U, 0U);
    const auto again = ccsds121::compress_file(p, in.word_size, samples, direct);
    require(again.has_value() && *again == *made &&
            std::equal(file.begin(), file.end(), direct.begin()));

    // The decompressor tool: a file to samples to octets.
    const auto header = ccsds121::parse_file_header(file);
    require(header.has_value() && header->sample_count == samples.size());
    require(header->sample_count <= ccsds121::max_decodable_samples(file.size()));
    std::vector<std::int64_t> back(static_cast<std::size_t>(header->sample_count), 0);
    const auto decoded = ccsds121::decompress_file(file, back);
    require(decoded.has_value() && decoded->bytes == file.size() && back == samples);
    Bytes written(back.size() * ccsds121::sample_bytes(header->params.resolution), 0U);
    ccsds121::write_samples(back, header->params.resolution, order, written);
    require(written == octets);

    Bytes extra = file;
    extra.push_back(0x5AU);
    const auto longer = ccsds121::decompress_file(extra, back);
    require(longer.has_value() && longer->bytes == file.size() && back == samples);
    return 0;
}
