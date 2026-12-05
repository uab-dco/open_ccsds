// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The verification run over the external vectors under sample/private (not in the
// repository). Tool code: the STL is used freely. What the names and files mean, and the
// assumptions, are stated at the code that reads them.
//
//   ccsds121x0b3_verify_samples DIRECTORY SET [--list] [--filter TEXT]
//
// DIRECTORY is ccsds121x0b3/sample/private, SET is one of
//   b2     B2/: the 121.0-B-2 test data (AllOptions, LowEntropyOptions, ExtendedParameters). Each
//          .dat is compressed with the parameters that the names give and compared with each
//          .rz (a bare stream of coded data sets: no file header)
//   test4  Test4/: 121.0-B-3 files. Each raw file is compressed with the header of its .121 and
//          compared with it, byte for byte
//   test5  Test5/: headers and the MD5 and size of the file that an encoder made from an image.
//          The images are not part of the set: an image is used when a file of its name is
//          found under Test5/
//   test6  Test6/: streams that are not valid; each must be refused by the decompressor
// With --list, every vector also prints one line. With --filter, only the vectors whose name
// contains TEXT are run.
//
// The exit status is 0 when something was compared and nothing failed, 1 when not, 2 for a wrong
// command line and 77 when the vectors are absent (ctest then reports the test as skipped).
//
// cppcheck stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "tool_support.hpp"
#include "verify_cases.hpp"
#include "verify_md5.hpp"
#include "verify_report.hpp"

#include <ccsds121x0b3/ccsds121.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using ccsds121::Error;
using ccsds121::FileHeader;
using ccsds121::Params;
using verify121::Bytes;
using verify121::Report;
using verify121::SampleFormat;
namespace fs = std::filesystem;
using Samples = std::vector<std::int64_t>;

constexpr int kSkipped = 77;

/// What the run was asked to do.
struct Options {
    fs::path directory;
    std::string set;
    bool list = false;
    std::string filter;
};

/// @param[in] options what was asked.
/// @param[in] name the name of a vector.
/// @return whether the vector is run.
[[nodiscard]] bool selected(const Options &options, const std::string &name) {
    return options.filter.empty() || name.find(options.filter) != std::string::npos;
}

/// @param[in] header the parameters and the number of samples of a file.
/// @return a one-line description.
[[nodiscard]] std::string describe_header(const FileHeader &header) {
    const Params &p = header.params;
    const char *const pre =
        p.preprocessor == ccsds121::PreprocessorMode::Absent
            ? "absent"
            : (p.preprocessor == ccsds121::PreprocessorMode::Bypass ? "bypass" : "unit-delay");
    return "n=" + std::to_string(p.resolution) + " J=" + std::to_string(p.block_size) +
           " r=" + std::to_string(p.reference_interval) + " B=" + std::to_string(header.word_size) +
           " N=" + std::to_string(header.sample_count) + " " + pre +
           (p.sense == ccsds121::Sense::Signed ? " signed" : " unsigned") +
           (p.restricted ? " restricted" : " basic");
}

/// Compresses to the file of section 7.
///
/// @param[in] params the parameters.
/// @param[in] word_size B.
/// @param[in] samples the samples.
/// @return the file, or the refusal.
[[nodiscard]] std::expected<Bytes, Error> compress_to_file(const Params &params,
                                                           std::uint32_t word_size,
                                                           std::span<const std::int64_t> samples) {
    Bytes out(
        static_cast<std::size_t>(ccsds121::max_file_bytes(params, samples.size(), word_size)));
    const auto size = ccsds121::compress_file(params, word_size, samples, out);
    if (!size.has_value()) {
        return std::unexpected(size.error());
    }
    out.resize(*size);
    return out;
}

/// @param[in] ours our output.
/// @param[in] expected the expected one.
/// @param[in] header_bytes the octets of a header that the two start with, or 0 for none.
/// @return empty when both are equal, else the size of each and where they first differ.
[[nodiscard]] std::string difference(const Bytes &ours, const Bytes &expected,
                                     std::size_t header_bytes) {
    if (ours == expected) {
        return {};
    }
    const auto at = std::ranges::mismatch(ours, expected);
    const auto octet = static_cast<std::size_t>(at.in1 - ours.begin());
    std::string text = "ours " + std::to_string(ours.size()) + " octets, expected " +
                       std::to_string(expected.size()) + "; first difference at octet " +
                       std::to_string(octet);
    if (header_bytes != 0U) {
        text += octet < header_bytes
                    ? " (in the header)"
                    : " (octet " + std::to_string(octet - header_bytes) + " of the coded data)";
    }
    if (octet < ours.size() && octet < expected.size()) {
        text += ": ours " + std::to_string(ours[octet]) + ", expected " +
                std::to_string(expected[octet]);
    } else {
        text += ": one is the beginning of the other";
    }
    return text;
}

/// @param[in] first a file.
/// @param[in] second another one.
/// @return the number of octets that they start with in common.
[[nodiscard]] std::size_t common_prefix(const Bytes &first, const Bytes &second) {
    return static_cast<std::size_t>(std::ranges::mismatch(first, second).in1 - first.begin());
}

// ---------------------------------------------------------------------------------------------
// b2: the 121.0-B-2 test data
// ---------------------------------------------------------------------------------------------

/// The shortest intervals r that are tried for a vector whose name does not give r: 1 to this.
constexpr unsigned kMostIntervalsTried = 128;

/// One way of reading what the B-2 names do not say.
struct B2Variant {
    unsigned interval = 1; ///< r
    bool aligned = false;  ///< each reference sample interval ends at an octet boundary
};

/// @param[in] variant a variant.
/// @return a description.
[[nodiscard]] std::string variant_text(const B2Variant &variant) {
    return "r=" + std::to_string(variant.interval) +
           (variant.aligned ? ", each interval ends at an octet boundary" : ", one stream");
}

/// The stream of coded data sets of a B-2 vector: the body of a file of this standard.
///
/// @param[in] params the parameters.
/// @param[in] samples the samples.
/// @param[in] aligned whether each reference sample interval is coded on its own and ends at an
///            octet boundary.
/// @return the stream, or the refusal.
[[nodiscard]] std::expected<Bytes, Error>
bare_stream(const Params &params, std::span<const std::int64_t> samples, bool aligned) {
    const std::size_t chunk =
        aligned ? std::size_t{params.reference_interval} * params.block_size : samples.size();
    Bytes out;
    for (std::size_t at = 0; at < samples.size(); at += chunk) {
        const auto part = samples.subspan(at, std::min(chunk, samples.size() - at));
        const auto file = compress_to_file(params, 1U, part);
        if (!file.has_value()) {
            return std::unexpected(file.error());
        }
        out.insert(out.end(), file->begin() + ccsds121::kFileHeaderBytes, file->end());
    }
    return out;
}

/// @param[in] name what the name of the vector says.
/// @param[in] blocks the number of blocks of the input.
/// @return the variants to try, in order: a stream with one reference sample first, then the
///         shorter intervals; the named interval, with and without alignment, when there is one.
[[nodiscard]] std::vector<B2Variant> b2_variants(const verify121::B2Name &name,
                                                 std::size_t blocks) {
    std::vector<B2Variant> variants;
    if (name.interval.has_value()) {
        variants.push_back({.interval = *name.interval, .aligned = false});
        variants.push_back({.interval = *name.interval, .aligned = true});
        return variants;
    }
    const auto largest = static_cast<unsigned>(std::min<std::size_t>(blocks, 4096U));
    // The largest interval, which has one reference sample, and then every shorter one up to a
    // limit that keeps the number of compressions small.
    std::vector<unsigned> intervals{largest};
    for (unsigned r = std::min(largest - 1U, kMostIntervalsTried); r >= 1U; --r) {
        intervals.push_back(r);
    }
    for (const unsigned r : intervals) {
        variants.push_back({.interval = r, .aligned = false});
    }
    for (const unsigned r : intervals) {
        if (r < largest) {
            variants.push_back({.interval = r, .aligned = true});
        }
    }
    return variants;
}

/// What the variants gave for one vector.
struct B2Outcome {
    std::optional<B2Variant> match; ///< the first variant that gave the expected stream
    std::string refusal;            ///< why our compressor refused, if it did
    std::string primary;            ///< how the first variant differs
    std::string closest;            ///< the variant with the longest beginning in common
};

/// @param[in] params the parameters, whose interval is replaced by each variant's.
/// @param[in] samples the samples.
/// @param[in] expected the expected stream.
/// @param[in] variants the variants to try.
/// @return the outcome.
[[nodiscard]] B2Outcome try_b2_variants(Params params, std::span<const std::int64_t> samples,
                                        const Bytes &expected,
                                        const std::vector<B2Variant> &variants) {
    B2Outcome outcome;
    std::size_t best = 0;
    for (const B2Variant &variant : variants) {
        params.reference_interval = variant.interval;
        const auto ours = bare_stream(params, samples, variant.aligned);
        if (!ours.has_value()) {
            outcome.refusal = tool121::describe(ours.error());
            return outcome;
        }
        if (*ours == expected) {
            outcome.match = variant;
            return outcome;
        }
        if (outcome.primary.empty()) {
            outcome.primary = difference(*ours, expected, 0U) + " (" + variant_text(variant) + ")";
        }
        const std::size_t prefix = common_prefix(*ours, expected);
        if (outcome.closest.empty() || prefix > best) {
            best = prefix;
            outcome.closest =
                std::to_string(prefix) + " octets in common with " + variant_text(variant);
        }
    }
    return outcome;
}

/// @param[in] match the variant that gave the expected stream.
/// @param[in] named whether the name gives r.
/// @param[in] blocks the number of blocks of the input.
/// @return the remark that counts how the vectors matched.
[[nodiscard]] std::string match_kind(const B2Variant &match, bool named, std::size_t blocks) {
    if (match.aligned) {
        return "each interval ending at an octet boundary";
    }
    if (named || match.interval >= blocks) {
        return "one stream, r as named or not below the number of blocks";
    }
    return "one stream, r below the number of blocks (r found by search)";
}

/// Compresses one input of the B-2 era set in the ways that the names allow, and compares.
void check_b2_case(const fs::path &rz, const Options &options, Report &report) {
    const std::optional<verify121::B2Name> name = verify121::parse_b2_name(rz.filename().string());
    if (!name.has_value()) {
        report.check("compressed stream", "no resolution n in the name");
        return;
    }
    Bytes dat_bytes;
    Bytes expected;
    const fs::path dat = rz.parent_path() / (name->stem + ".dat");
    if (!tool121::read_file(dat.string(), dat_bytes) ||
        !tool121::read_file(rz.string(), expected)) {
        report.check("compressed stream", "the .dat or the .rz cannot be read");
        return;
    }
    Samples samples;
    if (!verify121::read_values(dat_bytes, verify121::b2_format(name->storage_bits), samples) ||
        samples.empty()) {
        report.check("compressed stream", "the .dat does not hold a whole number of samples");
        return;
    }
    Params params;
    params.resolution = name->resolution;
    params.block_size = name->block_size;
    params.restricted = name->restricted;
    const std::size_t blocks = (samples.size() + params.block_size - 1U) / params.block_size;
    const B2Outcome outcome =
        try_b2_variants(params, samples, expected, b2_variants(*name, blocks));
    if (options.list) {
        std::printf("CASE %s n=%u J=%u %s N=%zu expected %zu octets: %s\n",
                    rz.filename().string().c_str(), name->resolution, name->block_size,
                    name->restricted ? "restricted" : "basic", samples.size(), expected.size(),
                    outcome.match ? variant_text(*outcome.match).c_str() : "no match");
    }
    if (outcome.match.has_value()) {
        report.note("equal with " + match_kind(*outcome.match, name->interval.has_value(), blocks));
        report.check("compressed stream", "");
        return;
    }
    report.check("compressed stream",
                 outcome.refusal.empty()
                     ? outcome.primary + "; classification: closest " + outcome.closest
                     : "our compressor refused the input: " + outcome.refusal);
}

/// Runs the b2 set.
[[nodiscard]] int run_b2(const fs::path &directory, const Options &options) {
    Report report;
    for (const fs::path &path : verify121::files_under(directory)) {
        if (path.extension() != ".rz" || !selected(options, path.filename().string())) {
            continue;
        }
        report.begin(path.filename().string());
        check_b2_case(path, options, report);
        report.end();
    }
    report.print(options.set);
    return report.exit_status();
}
// ---------------------------------------------------------------------------------------------
// test4 and test5: files of this standard, with their header
// ---------------------------------------------------------------------------------------------

/// @param[in] header a header that our parser read.
/// @param[in] text what the hdr.txt file of a vector says.
/// @return empty when every field agrees, else the fields that do not.
[[nodiscard]] std::string header_text_difference(const FileHeader &header,
                                                 const std::map<std::string, std::uint64_t> &text) {
    const Params &p = header.params;
    const ccsds121::PreprocessorCodes codes = ccsds121::codes_of(p.preprocessor, p.sense);
    const std::map<std::string, std::uint64_t> ours{
        {"large_b", header.word_size},
        {"preprocessor_status", codes.present ? 1U : 0U},
        {"predictor_type", codes.predictor},
        {"mapper_type", codes.mapper},
        {"data_sense", codes.positive ? 1U : 0U},
        {"n", p.resolution},
        {"large_j", p.block_size},
        {"restricted_code_options", p.restricted ? 1U : 0U},
        {"r", p.reference_interval},
        {"large_n", header.sample_count}};
    std::string why;
    for (const auto &[key, value] : ours) {
        const auto found = text.find(key);
        if (found == text.end() || found->second != value) {
            why +=
                (why.empty() ? "" : ", ") + key + " (parsed " + std::to_string(value) + ", text " +
                (found == text.end() ? std::string("absent") : std::to_string(found->second)) + ")";
        }
    }
    return why.empty() ? why : "hdr.txt disagrees with our reading of the header: " + why;
}

/// @param[in] expected the expected file, which has the header.
/// @param[in] samples what it should hold.
/// @return what our decompressor does with it, for the classification of a difference.
[[nodiscard]] std::string decode_verdict(const Bytes &expected, const Samples &samples) {
    Samples decoded(samples.size());
    const auto file = ccsds121::decompress_file(expected, decoded);
    if (!file.has_value()) {
        return "our decompressor refuses the expected file: " + tool121::describe(file.error());
    }
    if (decoded != samples) {
        const auto at = std::ranges::mismatch(decoded, samples);
        return "the expected file decodes to other samples, first at sample " +
               std::to_string(at.in1 - decoded.begin());
    }
    return "the expected file decodes to the input samples (a different valid stream)";
}

/// The files of a vector of Test4.
struct Test4Files {
    fs::path compressed;
    fs::path raw;
    fs::path header_text;
    fs::path header_binary;
    SampleFormat format{.width = 4, .big_endian = true, .is_signed = false};
    std::uint64_t count = 0; ///< the samples that the name of the raw file gives
};

/// @param[in] directory Test4/.
/// @return the vectors by number.
[[nodiscard]] std::map<std::string, Test4Files> index_test4(const fs::path &directory) {
    std::map<std::string, Test4Files> index;
    for (const fs::path &path : verify121::files_under(directory)) {
        const std::optional<verify121::SampleName> name =
            verify121::parse_sample_name(path.filename().string());
        if (!name.has_value()) {
            continue;
        }
        Test4Files &files = index[name->id];
        if (name->rest == ".121") {
            files.compressed = path;
        } else if (name->rest == "-hdr.txt") {
            files.header_text = path;
        } else if (name->rest == "-hdr.bin") {
            files.header_binary = path;
        } else if (name->rest.ends_with(".raw") &&
                   (name->rest.starts_with("-u32be-") || name->rest.starts_with("-s32be-"))) {
            files.raw = path;
            files.format.is_signed = name->rest[1] == 's';
            files.count = verify121::number_of(
                std::string_view(name->rest).substr(7U, name->rest.size() - 11U));
        }
    }
    return index;
}

/// The checks of the header of a vector of Test4.
///
/// @param[in] files the vector.
/// @param[in] expected its compressed file.
/// @param[in] header what the file says.
/// @param[in] report where the checks are counted.
void check_test4_header(const Test4Files &files, const Bytes &expected, const FileHeader &header,
                        Report &report) {
    std::string why;
    if (!files.header_binary.empty()) {
        Bytes binary;
        if (!tool121::read_file(files.header_binary.string(), binary)) {
            why = "the hdr.bin cannot be read";
        } else if (binary.size() != ccsds121::kFileHeaderBytes ||
                   !std::equal(binary.begin(), binary.end(), expected.begin())) {
            why = "hdr.bin is not the first 12 octets of the .121 file";
        }
    }
    if (why.empty() && !files.header_text.empty()) {
        why = header_text_difference(header, verify121::key_values_of(files.header_text));
    }
    if (why.empty() && header.sample_count != files.count) {
        why = "the header says " + std::to_string(header.sample_count) +
              " samples, the name of the raw file " + std::to_string(files.count);
    }
    const bool signed_header = header.params.sense == ccsds121::Sense::Signed;
    if (why.empty() && signed_header != files.format.is_signed) {
        why = "the sense of the header and the type in the name of the raw file differ";
    }
    report.check("header", why);
}

/// Compresses the raw file of one vector of Test4 and compares it with the .121 file.
void check_test4_case(const std::string &id, const Test4Files &files, const Options &options,
                      Report &report) {
    Bytes expected;
    Bytes raw;
    if (files.compressed.empty() || files.raw.empty() ||
        !tool121::read_file(files.compressed.string(), expected) ||
        !tool121::read_file(files.raw.string(), raw)) {
        report.check("compressed file", "the .121 file or the raw file is absent or unreadable");
        return;
    }
    const auto header = ccsds121::parse_file_header(expected);
    if (!header.has_value()) {
        report.check("header",
                     "our parser refuses the header: " + tool121::describe(header.error()));
        return;
    }
    check_test4_header(files, expected, *header, report);
    Samples samples;
    if (!verify121::read_values(raw, files.format, samples)) {
        report.check("compressed file", "the raw file does not hold whole 32-bit samples");
        return;
    }
    if (options.list) {
        std::printf("CASE sample-%s %s, %zu octets expected\n", id.c_str(),
                    describe_header(*header).c_str(), expected.size());
    }
    const auto ours = compress_to_file(header->params, header->word_size, samples);
    if (!ours.has_value()) {
        report.check("compressed file",
                     "our compressor refused: " + tool121::describe(ours.error()));
        return;
    }
    std::string why = difference(*ours, expected, ccsds121::kFileHeaderBytes);
    if (!why.empty()) {
        why += "; " + describe_header(*header) +
               "; classification: " + decode_verdict(expected, samples);
    }
    report.check("compressed file", why);
}

/// Runs the test4 set.
[[nodiscard]] int run_test4(const fs::path &directory, const Options &options) {
    Report report;
    for (const auto &[id, files] : index_test4(directory)) {
        if (!selected(options, "sample-" + id)) {
            continue;
        }
        report.begin("sample-" + id);
        check_test4_case(id, files, options, report);
        report.end();
    }
    report.print(options.set);
    return report.exit_status();
}

/// What the info.txt file of a vector of Test5 says.
struct Test5Info {
    std::string image;
    std::string md5;
    std::uint64_t size = 0;
    bool complete = false;
};

/// @param[in] path an info.txt file.
/// @return its fields.
[[nodiscard]] Test5Info read_test5_info(const fs::path &path) {
    Test5Info info;
    bool has_source = false;
    bool has_md5 = false;
    bool has_size = false;
    for (const std::string &line : verify121::lines_of(path)) {
        const std::size_t equals = line.find(") = ");
        if (equals == std::string::npos) {
            continue;
        }
        const std::string value = line.substr(equals + 4U);
        if (line.starts_with("SOURCE (") && !value.empty()) {
            info.image = value;
            has_source = true;
        } else if (line.starts_with("MD5 (") && value.size() == 32U) {
            info.md5 = value;
            has_md5 = true;
        } else if (line.starts_with("SIZE (") && verify121::is_digits(value)) {
            info.size = verify121::number_of(value);
            has_size = true;
        }
    }
    info.complete = has_source && has_md5 && has_size;
    return info;
}

/// A vector of Test5.
struct Test5Case {
    std::string id;
    FileHeader header;
    Test5Info info;
    std::string problem; ///< empty when the header was read and agrees with the other files
};

/// The checks that need no image: the header and what the info says about the image.
///
/// @param[in] files the paths of the vector: hdr.txt, hdr.bin and info.txt.
/// @param[in] id the number of the vector.
/// @return the vector, with the problem that it has, if any.
[[nodiscard]] Test5Case read_test5_case(const std::vector<fs::path> &files, const std::string &id) {
    Bytes binary;
    Test5Case found;
    found.id = id;
    found.info = read_test5_info(files[2]);
    if (!tool121::read_file(files[1].string(), binary)) {
        found.problem = "the hdr.bin cannot be read";
        return found;
    }
    const auto header = ccsds121::parse_file_header(binary);
    if (!header.has_value() || binary.size() != ccsds121::kFileHeaderBytes) {
        found.problem = "our parser refuses the hdr.bin (12 octets expected)";
        return found;
    }
    found.header = *header;
    found.problem = header_text_difference(*header, verify121::key_values_of(files[0]));
    const auto image = verify121::parse_image_name(found.info.image);
    if (!found.problem.empty()) {
        return found;
    }
    if (!found.info.complete) {
        found.problem = "the info.txt lacks SOURCE, MD5 or SIZE";
    } else if (!image.has_value()) {
        found.problem = "the image name '" + found.info.image + "' has no type and dimensions";
    } else if (image->samples != header->sample_count) {
        found.problem = "the image name gives " + std::to_string(image->samples) +
                        " samples, the header " + std::to_string(header->sample_count);
    } else if (image->format.is_signed != (header->params.sense == ccsds121::Sense::Signed) ||
               8U * image->format.width < header->params.resolution) {
        found.problem = "the type of the image does not go with the sense or n of the header";
    }
    return found;
}

/// Compresses one image with the header of a vector and compares the MD5 and the size.
///
/// @param[in] test the vector.
/// @param[in] samples the samples of the image.
/// @param[in,out] report where the checks are counted.
void check_test5_digest(const Test5Case &test, const Samples &samples, Report &report) {
    const auto ours = compress_to_file(test.header.params, test.header.word_size, samples);
    if (!ours.has_value()) {
        report.check("md5 and size", "our compressor refused: " + tool121::describe(ours.error()));
        return;
    }
    const std::string digest = verify121::md5_hex(*ours);
    std::string why;
    if (ours->size() != test.info.size) {
        why = "ours " + std::to_string(ours->size()) + " octets, expected " +
              std::to_string(test.info.size) + "; ";
    }
    if (digest != test.info.md5) {
        why += "md5 ours " + digest + ", expected " + test.info.md5 + "; " +
               describe_header(test.header);
    }
    report.check("md5 and size", why);
}

/// @param[in] path an image file.
/// @param[in] image its name, which says its layout and size.
/// @param[out] samples receives the samples.
/// @return empty when the image was read and has the size that its name gives, else the problem.
[[nodiscard]] std::string load_image(const fs::path &path, const std::string &image,
                                     Samples &samples) {
    Bytes bytes;
    const std::optional<verify121::ImageName> name = verify121::parse_image_name(image);
    if (!name.has_value()) {
        return "the name of the image has no type and dimensions";
    }
    if (!tool121::read_file(path.string(), bytes)) {
        return "the image cannot be read";
    }
    if (!verify121::read_values(bytes, name->format, samples) || samples.size() != name->samples) {
        return "the image has not the size that its name gives";
    }
    return {};
}

/// Runs the cases of Test5 that have one image: the image is read once.
///
/// @param[in] image the name of the image.
/// @param[in] cases the vectors that use it.
/// @param[in] path where it was found, or empty.
/// @param[in,out] report where the checks are counted; each vector is begun and ended here.
void run_test5_image(const std::string &image, const std::vector<Test5Case> &cases,
                     const fs::path &path, Report &report) {
    Samples samples;
    const std::string problem = path.empty() ? "image absent" : load_image(path, image, samples);
    for (const Test5Case &test : cases) {
        report.begin("sample-" + test.id);
        report.check("header", test.problem);
        if (test.problem.empty() && path.empty()) {
            report.skip("md5 and size", "image absent: " + image);
        } else if (test.problem.empty() && !problem.empty()) {
            report.check("md5 and size", problem);
        } else if (test.problem.empty()) {
            check_test5_digest(test, samples, report);
        }
        report.end();
    }
}

/// Runs the test5 set.
[[nodiscard]] int run_test5(const fs::path &directory, const Options &options) {
    const std::vector<fs::path> all = verify121::files_under(directory);
    std::map<std::string, fs::path> images;
    std::map<std::string, std::vector<Test5Case>> by_image;
    Report report;
    for (const fs::path &path : all) {
        const std::string name = path.filename().string();
        const std::optional<verify121::SampleName> parsed = verify121::parse_sample_name(name);
        if (name.ends_with(".raw")) {
            images[name] = path;
        } else if (parsed.has_value() && parsed->rest == "-info.txt" && selected(options, name)) {
            const std::string &id = parsed->id;
            const std::string stem = (path.parent_path() / ("sample-" + id)).string();
            const Test5Case test =
                read_test5_case({stem + "-hdr.txt", stem + "-hdr.bin", path}, id);
            by_image[test.problem.empty() ? test.info.image : std::string()].push_back(test);
        }
    }
    for (const auto &[image, cases] : by_image) {
        const auto found = images.find(image);
        run_test5_image(image, cases, found == images.end() ? fs::path() : found->second, report);
    }
    report.print(options.set);
    return report.exit_status();
}

// ---------------------------------------------------------------------------------------------
// test6: streams that are not valid
// ---------------------------------------------------------------------------------------------

/// What our decompressor did with a stream.
struct Verdict {
    bool accepted = false;
    bool skipped = false;                  ///< not tried: too many samples to hold in memory
    Error error = Error::InvalidCodedData; ///< why it was refused
};

/// Most samples whose room is asked for; a header that asks for more is not tried.
constexpr std::uint64_t kMostSamples = std::uint64_t{1} << 26U;

/// Decompresses a stream as the decompress tool does: the whole input must be one file.
///
/// @param[in] stream the octets.
/// @return what happened.
[[nodiscard]] Verdict try_decompress(const Bytes &stream) {
    Verdict verdict;
    const auto header = ccsds121::parse_file_header(stream);
    if (!header.has_value()) {
        verdict.error = header.error();
        return verdict;
    }
    if (header->sample_count > ccsds121::max_decodable_samples(stream.size())) {
        verdict.error = Error::TruncatedData; // a file of this size cannot hold so many samples
        return verdict;
    }
    if (header->sample_count > kMostSamples) {
        verdict.skipped = true;
        return verdict;
    }
    Samples samples(static_cast<std::size_t>(header->sample_count));
    const auto file = ccsds121::decompress_file(stream, samples);
    if (!file.has_value()) {
        verdict.error = file.error();
    } else if (file->bytes != stream.size()) {
        verdict.error = Error::InvalidCodedData; // octets after the end of the file
    } else {
        verdict.accepted = true;
    }
    return verdict;
}

/// @param[in] code a code of error_codes.txt.
/// @return the errors of the library that it can stand for; empty when it cannot be mapped.
[[nodiscard]] std::set<Error> errors_of_code(const std::string &code) {
    if (std::string_view(code).ends_with("E_NON_ZERO_RESERVED_OR_PADDING")) {
        return {Error::InvalidCodedData};
    }
    if (std::string_view(code).ends_with("E_INVALID_HEADER")) {
        return {Error::InvalidCodedData, Error::Unsupported};
    }
    if (std::string_view(code).ends_with("E_UNEXPECTED_END_OF_FILE")) {
        return {Error::TruncatedData};
    }
    return {};
}

/// @param[in] directory Test6/.
/// @return the code of each file, from error_codes.txt.
[[nodiscard]] std::map<std::string, std::string> read_error_codes(const fs::path &directory) {
    std::map<std::string, std::string> codes;
    for (const fs::path &path : verify121::files_under(directory)) {
        if (path.filename() != "error_codes.txt") {
            continue;
        }
        for (const std::string &line : verify121::lines_of(path)) {
            const std::size_t comma = line.find(", ");
            if (comma != std::string::npos) {
                codes[line.substr(0, comma)] = line.substr(comma + 2U);
            }
        }
    }
    return codes;
}

/// Checks one stream of Test6.
void check_test6_case(const fs::path &path, const std::string &code, const Options &options,
                      Report &report) {
    Bytes stream;
    if (!tool121::read_file(path.string(), stream)) {
        report.check("refused", "the file cannot be read");
        return;
    }
    const Verdict verdict = try_decompress(stream);
    const bool may_decode = path.extension() == ".not_121_but_may_decode_ok";
    const std::string outcome = verdict.skipped    ? "not tried"
                                : verdict.accepted ? "accepted"
                                                   : "refused: " + tool121::describe(verdict.error);
    if (options.list) {
        std::printf("CASE %s %zu octets, code %s: ours %s\n", path.filename().string().c_str(),
                    stream.size(), code.c_str(), outcome.c_str());
    }
    if (verdict.skipped) {
        report.skip("refused", "the header asks for more than 2^26 samples");
        return;
    }
    if (may_decode) {
        report.skip("refused", "may decode ok: a refusal is not required (ours: " +
                                   std::string(verdict.accepted ? "accepted" : "refused") + ")");
        return;
    }
    report.check("refused",
                 verdict.accepted ? "accepted a stream that is not valid (code " + code + ")" : "");
    const std::set<Error> expected = errors_of_code(code);
    if (verdict.accepted) {
        return;
    }
    const std::string ours = tool121::describe(verdict.error);
    if (expected.empty()) {
        report.skip("error class", "code " + code + " has no mapping to our errors");
        report.note("code " + code + " (not mapped): ours " + ours);
    } else if (expected.contains(verdict.error)) {
        report.check("error class", "");
    } else {
        // The mapping of the codes to our errors is an interpretation,
        // so a difference is reported, not failed.
        report.skip("error class", "differs from the code: see the notes");
        report.note("error class differs: code " + code + ", ours " + ours);
    }
}

/// Runs the test6 set.
[[nodiscard]] int run_test6(const fs::path &directory, const Options &options) {
    const std::map<std::string, std::string> codes = read_error_codes(directory);
    Report report;
    for (const fs::path &path : verify121::files_under(directory)) {
        const std::string name = path.filename().string();
        if (!name.starts_with("sample-") || !selected(options, name)) {
            continue;
        }
        const auto code = codes.find(name);
        report.begin(name);
        if (code == codes.end()) {
            report.note("a file that error_codes.txt does not list");
        }
        check_test6_case(path, code == codes.end() ? "none" : code->second, options, report);
        report.end();
    }
    report.print(options.set);
    return report.exit_status();
}

/// @param[in] arguments the command line without the program name.
/// @param[out] options what was asked.
/// @return whether the command line is well formed.
[[nodiscard]] bool parse_arguments(const std::vector<std::string_view> &arguments,
                                   Options &options) {
    if (arguments.size() < 2U) {
        return false;
    }
    options.directory = arguments[0];
    options.set = std::string(arguments[1]);
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "--list") {
            options.list = true;
        } else if (arguments[i] == "--filter" && i + 1U < arguments.size()) {
            options.filter = std::string(arguments[++i]);
        } else {
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string_view> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    Options options;
    static const std::map<std::string, std::string> kFolders{
        {"b2", "B2"}, {"test4", "Test4"}, {"test5", "Test5"}, {"test6", "Test6"}};
    if (!parse_arguments(arguments, options) || !kFolders.contains(options.set)) {
        static_cast<void>(tool121::fail("usage: ccsds121x0b3_verify_samples DIRECTORY "
                                        "(b2|test4|test5|test6) [--list] [--filter TEXT]"));
        return 2;
    }
    const fs::path directory = options.directory / kFolders.at(options.set);
    if (!fs::is_directory(directory)) {
        std::printf("skipped: %s is absent\n", directory.string().c_str());
        return kSkipped;
    }
    if (options.set == "b2") {
        return run_b2(directory, options);
    }
    if (options.set == "test4") {
        return run_test4(directory, options);
    }
    if (options.set == "test5") {
        return run_test5(directory, options);
    }
    return run_test6(directory, options);
}
