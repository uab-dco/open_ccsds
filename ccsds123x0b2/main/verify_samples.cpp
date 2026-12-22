// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The verification run over external vectors for CCSDS 123.0-B-2. The vectors are not in the
// repository; without them the run says so and exits with the status that
// ctest reads as "skipped".
//
//   ccsds123x0b2_verify_samples ROOT SET [VECTOR]
//
// ROOT is ccsds123x0b2/sample/private. SET is one of
//
//   Test1     compressed images with raw images and side files: decompression against the raw
//             image (equal, or within the error limits), compression against the compressed
//             image, header bytes, header text and supplementary table texts
//   Test2     headers alone: header round trip and header text
//   Test3     files that are not compliant: each must be refused
//   20180213, 20180302, 20180420, 20181031
//             compressed images with raw images: header round trip, decompression, compression
//             and, where a parameter file lists them, the mapped quantizer indices
//
// VECTOR runs the one vector of that name. Where a vector and the interpretation of the
// standard that the library follows are known to disagree (kCrossVectors, kAcceptedTest3), the
// run counts a disagreement, never a pass. Exit status: 0 nothing but passes, recorded
// disagreements and
// skips, 1 something failed (or nothing was compared), 2 wrong command line, 77 the files are
// absent.
// Tool code: the STL is used freely.

// cppcheck reports that it analyzes only part of the branches of this file; it is a note about
// its own limit, not a finding.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "verify_files.hpp"
#include "verify_support.hpp"
#include "verify_text.hpp"

#include <array>

namespace {

using ccsds123::Error;
using verify123::apply_optional_tables;
using verify123::Bytes;
using verify123::Header;
using verify123::Limits;
using verify123::omitted_tables;
using verify123::Report;
using verify123::side_limits;
using verify123::take_numbers;
using verify123::to_byte_boundary;
namespace fs = std::filesystem;

constexpr int kSkipped = 77;

/// What is known about a compressed image with its raw image, apart from the files themselves.
struct Expected {
    Bytes compressed;
    Bytes raw;
    ccsds123::RawFormat format;
    /// The periodic error limit values and the hybrid initial accumulator values that
    /// compression needs, when a file gives them; else the values that decompression recovers
    /// are used.
    std::optional<Limits> limits;
    std::optional<std::vector<std::uint64_t>> accumulators;
    /// delta_z(t) in BSQ order, when a file lists them.
    std::optional<std::vector<std::uint64_t>> mapped_indices;
};

/// Checks both directions of one compressed image.
///
/// @param[in] expected the files.
/// @param[in,out] header the header of the compressed image, read with its side information.
/// @param[in,out] report the results.
void check_image(const Expected &expected, Header &header, Report &report) {
    const bool lossless =
        header.params.predictor.fidelity.method == ccsds123::FidelityMethod::Lossless;
    const auto decoded = verify123::decompress_image(expected.compressed, header, expected.format);
    if (!decoded.has_value()) {
        report.check("decompress", false, verify123::error_name(decoded.error()));
    } else if (lossless) {
        report.check("decompress equal", (*decoded).raw == expected.raw,
                     verify123::difference((*decoded).raw, expected.raw));
    }

    const bool periodic = header.params.predictor.fidelity.periodic_update;
    const bool hybrid = header.params.encoding.coder == ccsds123::EntropyCoderType::Hybrid;
    Limits limits;
    std::vector<std::uint64_t> accumulators;
    if (expected.limits.has_value()) {
        limits = *expected.limits;
        if (decoded.has_value() && periodic) {
            report.check("limits in the body",
                         (*decoded).limits.absolute == limits.absolute &&
                             (*decoded).limits.relative == limits.relative,
                         "the decoded error limit values differ from the side file");
        }
    } else if (periodic) {
        if (!decoded.has_value()) {
            report.skip("compress bytes", "no error limit values: decompression failed");
            return;
        }
        limits = (*decoded).limits;
        report.note("compression with error limit values recovered by decompression");
    }
    if (expected.accumulators.has_value()) {
        accumulators = *expected.accumulators;
        if (decoded.has_value() && hybrid) {
            report.check("initial accumulators", (*decoded).hybrid_accumulators == accumulators,
                         "the recovered initial accumulator values differ from the side file");
        }
    } else if (hybrid) {
        if (!decoded.has_value()) {
            report.skip("compress bytes", "no initial accumulators: decompression failed");
            return;
        }
        accumulators = (*decoded).hybrid_accumulators;
        report.note("compression with initial accumulator values recovered by decompression");
    }

    ccsds123::Parameters params = header.params;
    params.encoding.hybrid.initial_accumulators = {accumulators.data(), accumulators.size()};
    const auto compressed =
        verify123::compress_image(params, expected.raw, expected.format, limits);
    if (!compressed.has_value()) {
        report.check("compress bytes", false, verify123::error_name(compressed.error()));
    } else {
        report.check("compress bytes", *compressed == expected.compressed,
                     verify123::difference(*compressed, expected.compressed));
    }

    // Near-lossless: the decompressed image against the compressor's reconstruction and the
    // error limits. With listed mapped indices it runs for lossless images too.
    if (!decoded.has_value() || (lossless && !expected.mapped_indices.has_value())) {
        return;
    }
    std::vector<std::uint32_t> mapped;
    const std::string why = verify123::ErrorBoundCheck::run(params, expected.format, expected.raw,
                                                            (*decoded).raw, limits, mapped);
    if (!lossless) {
        report.check("decompress within limits", why.empty(), why);
    }
    if (expected.mapped_indices.has_value()) {
        const std::vector<std::uint64_t> &listed = *expected.mapped_indices;
        std::size_t at = 0;
        while (at < listed.size() && at < mapped.size() && listed[at] == mapped[at]) {
            ++at;
        }
        report.check("mapped indices", listed.size() == mapped.size() && at == listed.size(),
                     "first difference at BSQ index " + std::to_string(at) + " of " +
                         std::to_string(listed.size()));
    }
}

/// Checks that the header of a compressed image is written again byte for byte.
bool check_header_round_trip(std::span<const std::uint8_t> bytes,
                             const ccsds123::Parameters &params, Report &report) {
    const Bytes again = verify123::written_header(params);
    const bool same =
        again.size() <= bytes.size() && std::equal(again.begin(), again.end(), bytes.begin());
    return report.check("header round trip", same, verify123::difference(again, bytes));
}

// ---------------------------------------------------------------------------------------------
// Test1

/// The files of a Test1 vector other than the compressed image.
struct Test1Files {
    fs::path directory;
    std::string name;

    [[nodiscard]] std::optional<Bytes> bytes(const std::string &suffix) const {
        return verify123::read_file(directory / (name + suffix));
    }
    [[nodiscard]] std::optional<std::string> text(const std::string &suffix) const {
        return verify123::read_text(directory / (name + suffix));
    }
};

/// Checks the supplementary information tables against their texts. A table that the header does
/// not have comes with an empty file.
void check_table_texts(const Test1Files &files, const Header &header, Report &report) {
    const auto &tables = header.params.header.supplementary_tables;
    std::string why;
    for (std::size_t i = 0; i <= 15U && why.empty(); ++i) {
        const std::string suffix = "-sit_" + std::to_string(i) + ".txt";
        const std::optional<std::string> text = files.text(suffix);
        if (i < tables.size()) {
            why =
                text.has_value() ? verify123::compare_table_text(*text, tables[i]) : "no text file";
        } else if (text.has_value() && !verify123::trimmed(*text).empty()) {
            why = "text for a table that the header does not have";
        }
        if (!why.empty()) {
            why.insert(0, ": ");
            why.insert(0, std::to_string(i));
            why.insert(0, "table ");
        }
    }
    if (tables.size() == 0U && why.empty()) {
        report.skip("supplementary tables", "the header has none");
    } else {
        report.check("supplementary tables", why.empty(), why);
    }
}

/// @return whether the raw file name gives the type and the dimensions of the image:
///         NAME-{s,u}32be-ZxYxX.raw.
bool raw_name_matches(const std::string &raw_name, const ccsds123::ImageParams &image) {
    std::string tail = image.signed_samples ? "-s32be-" : "-u32be-";
    tail += std::to_string(image.nz);
    tail += "x";
    tail += std::to_string(image.ny);
    tail += "x";
    tail += std::to_string(image.nx);
    tail += ".raw";
    return raw_name.ends_with(tail);
}

void run_test1_vector(const Test1Files &files, const std::string &raw_name, Report &report) {
    const std::optional<Bytes> compressed = files.bytes(".flex");
    const std::optional<Bytes> header_part = files.bytes("-hdr.bin");
    const std::optional<std::string> header_text = files.text("-hdr.txt");
    const std::optional<Bytes> optional_tables = files.bytes("-optional_tables.bin");
    const std::optional<Bytes> limit_file = files.bytes("-error_limits.bin");
    const std::optional<Bytes> accumulator_file = files.bytes("-hybrid_initial_accumulators.bin");
    const std::optional<Bytes> raw = verify123::read_file(files.directory / raw_name);
    if (!compressed || !header_part || !header_text || !optional_tables || !limit_file ||
        !accumulator_file || !raw) {
        report.skip("files", "a file of the vector is missing");
        return;
    }

    Header header;
    header.supplied = verify123::every_table();
    auto read = verify123::read_header(*compressed, header);
    if (read.has_value()) {
        if (!report.check("optional tables file", apply_optional_tables(*optional_tables, header),
                          "the file does not hold exactly the omitted tables")) {
            return;
        }
        read = verify123::read_header(*compressed, header);
    }
    if (!read.has_value()) {
        report.check("header read", false, verify123::error_name(read.error()));
        return;
    }
    if (check_header_round_trip(*compressed, header.params, report)) {
        report.check("header part file", verify123::written_header(header.params) == *header_part,
                     "the written header differs from the header part file");
    }
    const std::string text_difference =
        verify123::compare_header_text(*header_text, header, {}, report);
    report.check("header text", text_difference.empty(), text_difference);
    check_table_texts(files, header, report);
    if (!report.check("raw file name", raw_name_matches(raw_name, header.params.image),
                      "type or dimensions differ from " + raw_name)) {
        return;
    }

    Expected expected;
    expected.compressed = *compressed;
    expected.raw = *raw;
    expected.format = {.layout = ccsds123::SampleLayout::Bsq,
                       .byte_order = common::ByteOrder::Big,
                       .bytes_per_sample = 4};
    Limits limits;
    if (!report.check("error limits file", side_limits(*limit_file, header.params, limits),
                      "the file does not hold the number of values of the image")) {
        return;
    }
    expected.limits = std::move(limits);
    const ccsds123::EncodingParams &encoding = header.params.encoding;
    if (encoding.coder == ccsds123::EntropyCoderType::Hybrid) {
        const unsigned width =
            unsigned{header.params.image.dynamic_range} + encoding.hybrid.initial_count_exponent;
        common::BitReader bits(*accumulator_file);
        expected.accumulators = take_numbers(bits, width, header.params.image.nz);
        to_byte_boundary(bits);
        if (!report.check("accumulator file",
                          !bits.overrun() && bits.bit_position() == bits.size_bits(),
                          "the file does not hold NZ values of D + gamma0 bits")) {
            return;
        }
    }
    check_image(expected, header, report);
}

void run_test1(const fs::path &directory, const std::string &only, Report &report) {
    std::map<std::string, std::string> raw_names;
    for (const fs::path &raw : verify123::files_with(directory, ".raw")) {
        const std::string file = raw.filename().string();
        raw_names[file.substr(0, std::string("sample-000000").size())] = file;
    }
    for (const fs::path &path : verify123::files_with(directory, ".flex")) {
        const std::string name = path.stem().string();
        if (!only.empty() && name != only) {
            continue;
        }
        report.begin(name);
        run_test1_vector({.directory = directory, .name = name}, raw_names[name], report);
        report.end();
    }
}

// ---------------------------------------------------------------------------------------------
// Test2

/// @return the names of the header text vectors whose tables the header omits.
std::set<std::string> omitted_vectors(const ccsds123::Parameters &params) {
    const ccsds123::SideInformation omitted = omitted_tables(params);
    std::set<std::string> names;
    if (omitted.weight_init) {
        names.insert("large_lambda_vector");
    }
    if (omitted.weight_exponent_offsets) {
        names.insert("zeta_vector");
    }
    if (omitted.damping) {
        names.insert("phi_vector");
    }
    if (omitted.offsets) {
        names.insert("psi_vector");
    }
    if (omitted.accumulator_init) {
        names.insert("k_prime_prime_vector");
    }
    return names;
}

void run_test2(const fs::path &directory, const std::string &only, Report &report) {
    const std::string suffix = "-hdr";
    for (const fs::path &path : verify123::files_with(directory, ".bin")) {
        const std::string stem = path.stem().string();
        const std::string name = stem.substr(0, stem.size() - suffix.size());
        if (!only.empty() && name != only) {
            continue;
        }
        report.begin(name);
        const std::optional<Bytes> bytes = verify123::read_file(path);
        const std::optional<std::string> text =
            verify123::read_text(directory / (name + "-hdr.txt"));
        Header header;
        header.supplied = verify123::every_table(); // zeros stand for the omitted tables
        if (!bytes || !text) {
            report.skip("files", "a file of the vector is missing");
        } else if (const auto read = verify123::read_header(*bytes, header); !read.has_value()) {
            report.check("header read", false, verify123::error_name(read.error()));
        } else {
            const Bytes again = verify123::written_header(header.params);
            report.check("header round trip", again == *bytes,
                         verify123::difference(again, *bytes));
            const std::set<std::string> omitted = omitted_vectors(header.params);
            for (const std::string &vector_name : omitted) {
                report.skip("omitted table values", vector_name + ": no file gives the table");
            }
            const std::string why = verify123::compare_header_text(*text, header, omitted, report);
            report.check("header text", why.empty(), why);
        }
        report.skip("compressed image and MD5 sums", "the images are not part of the set");
        report.end();
    }
}

// ---------------------------------------------------------------------------------------------
// Test3

/// @return the label of each file, from lines "file, label".
std::map<std::string, std::string> labels(const fs::path &directory) {
    std::map<std::string, std::string> by_file;
    const std::string text =
        verify123::read_text(directory / "error_codes.txt").value_or(std::string{});
    for (const std::string &line : verify123::split(text, '\n')) {
        const std::size_t comma = line.find(',');
        if (comma != std::string::npos) {
            by_file[verify123::trimmed(std::string_view(line).substr(0, comma))] =
                verify123::trimmed(std::string_view(line).substr(comma + 1U));
        }
    }
    return by_file;
}

/// Whether the compressor writes a file again from what the file decodes to: the image, the
/// parameters, the error limit values and the initial accumulator values. When it does, the file
/// is what a compressor writes for that image and those parameters.
bool compresses_back(const Bytes &compressed, ccsds123::Parameters params,
                     const verify123::Decoded &decoded, const ccsds123::RawFormat &format) {
    params.encoding.hybrid.initial_accumulators = {decoded.hybrid_accumulators.data(),
                                                   decoded.hybrid_accumulators.size()};
    const auto again = verify123::compress_image(params, decoded.raw, format, decoded.limits);
    return again.has_value() && *again == compressed;
}

/// The files of Test3 that the library decompresses although the set says that they are not
/// compliant, by their number. Each is, byte for byte, what the compressor writes for the image
/// that it decodes to, and no rule of the text separates it from valid data.
/// A file outside this list that is accepted is a
/// failure.
constexpr std::array<unsigned, 83> kAcceptedTest3 = {
    61,   62,   142,  248,  407,  449,  526,  527,  649,  680,  713,  743,  747,  749,
    753,  768,  815,  836,  837,  878,  882,  938,  991,  1194, 1258, 1554, 1587, 1905,
    2010, 2398, 2404, 2543, 2807, 2961, 3034, 4068, 4201, 4457, 4604, 4692, 5437, 5568,
    5696, 5819, 5836, 6482, 6495, 6496, 6706, 6755, 6758, 6774, 6813, 6852, 7190, 7274,
    7287, 7297, 7354, 7610, 7677, 7728, 7912, 7963, 8005, 8066, 8101, 8105, 8462, 8525,
    8592, 8674, 8678, 8759, 8846, 8989, 8999, 9038, 9126, 9295, 9336, 9385, 9515};

/// @return whether the file of that name, sample-NNNNNN, is in kAcceptedTest3.
bool recorded_acceptance(const std::string &name) {
    const std::string_view digits = std::string_view(name).substr(name.find('-') + 1U);
    unsigned number = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), number);
    return error == std::errc{} && std::ranges::binary_search(kAcceptedTest3, number);
}

void run_test3_vector(const std::string &name, const Bytes &bytes, const std::string &label,
                      Report &report) {
    Header header;
    auto read = verify123::read_header(bytes, header);
    bool zero_tables = false;
    if (!read.has_value() && read.error() == Error::MissingSideInformation &&
        !std::string_view(label).ends_with("E_MISSING_EXTERNAL_TABLES")) {
        // The set gives no side files. With zeros for the omitted tables the rest of the file is
        // judged too.
        zero_tables = true;
        header = Header{};
        header.supplied = verify123::every_table();
        read = verify123::read_header(bytes, header);
    }
    constexpr ccsds123::RawFormat kFormat = {.layout = ccsds123::SampleLayout::Bsq,
                                             .byte_order = common::ByteOrder::Big,
                                             .bytes_per_sample = 4};
    std::optional<Error> refusal;
    std::string reproduced;
    if (!read.has_value()) {
        refusal = read.error();
    } else {
        const auto decoded = verify123::decompress_image(bytes, header, kFormat);
        if (!decoded.has_value()) {
            refusal = decoded.error();
        } else {
            reproduced = compresses_back(bytes, header.params, *decoded, kFormat)
                             ? ", and compressing what it decodes to gives the same bytes"
                             : ", and compressing what it decodes to gives other bytes";
        }
    }
    if (refusal == Error::InsufficientMemory) {
        report.skip("refused", label + ": the header is accepted and declares an image of more "
                                       "than 2^26 samples, which the run does not allocate");
        return;
    }
    const std::string how = refusal.has_value() ? verify123::error_name(*refusal) : "accepted";
    if (!refusal.has_value() && recorded_acceptance(name)) {
        report.disagree("refused", "accepted, P3: a file labelled " + label);
    } else {
        report.check("refused", refusal.has_value(), "accepted a file labelled " + label);
    }
    report.note(label + " -> " + how + reproduced +
                (zero_tables ? " (zeros for omitted tables)" : ""));
}

void run_test3(const fs::path &directory, const std::string &only, Report &report) {
    const std::map<std::string, std::string> label_of = labels(directory);
    for (const fs::path &path : verify123::files_with(directory, ".not_flex")) {
        const std::string name = path.stem().string();
        if (!only.empty() && name != only) {
            continue;
        }
        report.begin(name);
        const std::optional<Bytes> bytes = verify123::read_file(path);
        const auto label = label_of.find(path.filename().string());
        if (!bytes) {
            report.skip("files", "the file cannot be read");
        } else {
            run_test3_vector(name, *bytes, label == label_of.end() ? "no label" : (*label).second,
                             report);
        }
        report.end();
    }
}

// ---------------------------------------------------------------------------------------------
// The 2018 cross-verification deliveries

struct CrossVector {
    std::string_view delivery;
    std::string_view compressed;
    std::string_view raw;
    std::string_view raw_header; ///< ENVI header of the raw image
    /// The parameter file of the delivery that lists values, or empty.
    std::string_view parameters;
    /// Whether the delivery states that every hybrid initial accumulator value is zero.
    bool zero_accumulators;
    /// Empty, or why the standard does not allow the header, which the library then refuses.
    std::string_view breaks = {}; // NOLINT(readability-redundant-member-init): else a warning
};

// NOLINTBEGIN(modernize-use-designated-initializers): a table, one vector per entry
constexpr std::array<CrossVector, 16> kCrossVectors = {{
    {"20180213", "secondtry-20180213.flex", "zerosimg_uint16", "zerosimg_uint16.hdr", "", false},
    {"20180302", "test1.flex", "zerosimg_uint16", "zerosimg_uint16.hdr", "params_test1.txt", false},
    {"20180302", "test2.flex", "randimg_uint19", "randimg_uint19.hdr", "params_test2.txt", false,
     "P1: lossless with a nonzero sample representative offset, against 4.9.1.2"},
    {"20180302", "test3.flex", "randimg_int19", "randimg_int19.hdr", "params_test3.txt", false},
    {"20180302", "test4.flex", "testimg_A_uint32", "testimg_A_uint32.hdr", "params_test4.txt",
     false},
    {"20180302", "test5.flex", "testimg_A_uint32", "testimg_A_uint32.hdr", "params_test5.txt",
     false},
    {"20180302", "test6.flex", "testimg_A_uint32", "testimg_A_uint32.hdr", "params_test6.txt",
     false},
    {"20180302", "test7.flex", "testimg_A_uint32", "testimg_A_uint32.hdr", "params_test7.txt",
     false},
    {"20180302", "test8.flex", "testimg_A_uint32", "testimg_A_uint32.hdr", "params_test8.txt",
     false},
    {"20180302", "test9.flex", "testimg_A_uint32", "testimg_A_uint32.hdr", "params_test9.txt",
     false, "P1: lossless with nonzero sample representative offsets, against 4.9.1.2"},
    {"20180302", "test10.flex", "testimg_A_uint32", "testimg_A_uint32.hdr", "params_test10.txt",
     false},
    {"20180302", "test11.flex", "testimg_all_code_tables_uint8",
     "testimg_all_code_tables_uint8.hdr", "", false},
    {"20180420", "testptn_32u_A.flex", "testptn_w100h36b17_32u.bsq",
     "testptn_w100h36b17_32u.bsq.hdr", "", false},
    {"20180420", "testptn_32u_B.flex", "testptn_w100h36b17_32u.bsq",
     "testptn_w100h36b17_32u.bsq.hdr", "", true},
    {"20180420", "testptn_32u_C.flex", "testptn_w100h36b17_32u.bsq",
     "testptn_w100h36b17_32u.bsq.hdr", "", false},
    {"20181031", "testimg_3bit.flex", "testimg_3bit", "testimg_3bit.hdr", "", false},
}};
// NOLINTEND(modernize-use-designated-initializers)

/// @return the unsigned numbers of a piece of text.
std::vector<std::uint64_t> numbers_in(std::string_view text) {
    std::vector<std::uint64_t> numbers;
    const char *at = text.data();
    const char *const end = text.data() + text.size();
    while (at != end) {
        std::uint64_t number = 0;
        const auto [next, error] = std::from_chars(at, end, number);
        if (error == std::errc{}) {
            numbers.push_back(number);
            at = next;
        } else {
            ++at;
        }
    }
    return numbers;
}

/// Takes the values that a parameter file lists: the hybrid initial accumulator values, and the
/// mapped quantizer indices, nested by z, then y, then x.
void take_listed_values(const std::string &text, Expected &expected) {
    const std::string accumulators = "Sigma~[z] = {";
    if (const std::size_t at = text.find(accumulators); at != std::string::npos) {
        const std::size_t start = at + accumulators.size();
        expected.accumulators =
            numbers_in(std::string_view(text).substr(start, text.find('}', start) - start));
    }
    const std::string indices = "delta = {";
    if (const std::size_t at = text.find(indices); at != std::string::npos) {
        const std::size_t start = at + indices.size();
        expected.mapped_indices =
            numbers_in(std::string_view(text).substr(start, text.find("MD5", start) - start));
    }
}

/// Reads the ENVI header of a raw image.
///
/// @param[in] text the header.
/// @param[out] format the raw format.
/// @param[out] image the dimensions, in nx, ny and nz.
/// @return whether the header describes a format that the library reads.
bool envi_format(const std::string &text, ccsds123::RawFormat &format,
                 ccsds123::ImageParams &image) {
    std::map<std::string, std::string> values = verify123::named_values(text);
    const auto number = [&values](const char *name) {
        const std::vector<std::uint64_t> found = numbers_in(values[name]);
        return found.empty() ? std::uint64_t{0} : found.front();
    };
    image.nx = static_cast<std::uint32_t>(number("samples"));
    image.ny = static_cast<std::uint32_t>(number("lines"));
    image.nz = static_cast<std::uint32_t>(number("bands"));
    const std::map<std::uint64_t, std::uint8_t> bytes_of_type = {
        {1U, 1U}, {2U, 2U}, {3U, 4U}, {12U, 2U}, {13U, 4U}};
    const auto type = bytes_of_type.find(number("data type"));
    const std::string &interleave = values["interleave"];
    if (type == bytes_of_type.end() || number("header offset") != 0U) {
        return false;
    }
    format.bytes_per_sample = (*type).second;
    format.byte_order =
        number("byte order") == 0U ? common::ByteOrder::Little : common::ByteOrder::Big;
    if (interleave.starts_with("BSQ") || interleave.starts_with("bsq")) {
        format.layout = ccsds123::SampleLayout::Bsq;
    } else if (interleave.starts_with("BIP") || interleave.starts_with("bip")) {
        format.layout = ccsds123::SampleLayout::Bip;
    } else if (interleave.starts_with("BIL") || interleave.starts_with("bil")) {
        format.layout = ccsds123::SampleLayout::Bil;
    } else {
        return false;
    }
    return true;
}

void run_cross_vector(const fs::path &directory, const CrossVector &vector, Report &report) {
    const auto compressed = verify123::read_file(directory / vector.compressed);
    const auto raw = verify123::read_file(directory / vector.raw);
    const auto raw_header = verify123::read_text(directory / vector.raw_header);
    std::optional<std::string> parameters;
    if (!vector.parameters.empty()) {
        parameters = verify123::read_text(directory / vector.parameters);
    }
    if (!compressed || !raw || !raw_header || (!vector.parameters.empty() && !parameters)) {
        report.skip("files", "a file of the vector is missing");
        return;
    }
    Header header;
    // No delivery has side files; a header that omits a table cannot be used.
    const auto read = verify123::read_header(*compressed, header);
    if (!vector.breaks.empty()) {
        if (!read.has_value() && read.error() == Error::InvalidCodedData) {
            report.disagree("header read", "refused, " + std::string(vector.breaks));
        } else {
            report.check("header read", false,
                         "not refused as invalid: " + std::string(vector.breaks));
        }
        return;
    }
    if (!read.has_value()) {
        report.check("header read", false, verify123::error_name(read.error()));
        return;
    }
    check_header_round_trip(*compressed, header.params, report);

    Expected expected;
    expected.compressed = *compressed;
    expected.raw = *raw;
    ccsds123::ImageParams image;
    const bool format_known = envi_format(*raw_header, expected.format, image);
    const ccsds123::ImageParams &ours = header.params.image;
    if (!report.check("raw image description",
                      format_known && image.nx == ours.nx && image.ny == ours.ny &&
                          image.nz == ours.nz,
                      "dimensions or format differ from the header")) {
        return;
    }
    // The raw images of 20180302 hold big-endian samples, although their ENVI headers say
    // "byte order = 0", which in ENVI is little endian. The mapped indices that the delivery
    // lists settle it: delta_z(0) of the first band follows from the first sample alone.
    if (vector.delivery == "20180302") {
        expected.format.byte_order = common::ByteOrder::Big;
        report.note("raw samples read as big endian, against the ENVI header of the delivery");
    }
    if (parameters.has_value()) {
        take_listed_values(*parameters, expected);
    }
    if (vector.zero_accumulators) {
        expected.accumulators = std::vector<std::uint64_t>(ours.nz, 0U);
    }
    check_image(expected, header, report);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the delivery, then the one vector
void run_cross(const fs::path &directory, const std::string &delivery, const std::string &only,
               Report &report) {
    for (const CrossVector &vector : kCrossVectors) {
        if (vector.delivery != delivery) {
            continue;
        }
        const std::string name = fs::path(vector.compressed).stem().string();
        if (!only.empty() && name != only) {
            continue;
        }
        std::string full_name = delivery;
        full_name += "/";
        full_name += name;
        report.begin(full_name);
        run_cross_vector(directory, vector, report);
        report.end();
    }
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string> arguments(argv + 1, argv + argc);
    if (arguments.size() < 2U || arguments.size() > 3U) {
        static_cast<void>(
            std::fprintf(stderr, "usage: ccsds123x0b2_verify_samples ROOT SET [VECTOR]\n"));
        return 2;
    }
    const fs::path root = arguments[0];
    const std::string &set = arguments[1];
    const std::string only = arguments.size() == 3U ? arguments[2] : std::string{};
    const bool lab_set = set == "Test1" || set == "Test2" || set == "Test3";
    const bool cross_set = std::ranges::any_of(
        kCrossVectors, [&set](const CrossVector &vector) { return vector.delivery == set; });
    if (!lab_set && !cross_set) {
        static_cast<void>(std::fprintf(stderr, "unknown set %s\n", set.c_str()));
        return 2;
    }
    // The lab sets unpack into a directory of their own name inside a directory of that name.
    const fs::path directory =
        lab_set ? root / (set + "-20190201") / (set + "-20190201") : root / set;
    std::error_code error;
    if (!fs::is_directory(directory, error)) {
        std::printf("SKIPPED %s: the vectors are not present (%s)\n", set.c_str(),
                    directory.string().c_str());
        return kSkipped;
    }
    // A crash must not lose the lines printed so far.
    static_cast<void>(std::setvbuf(stdout, nullptr, _IOLBF, 0));
    Report report;
    if (set == "Test1") {
        run_test1(directory, only, report);
    } else if (set == "Test2") {
        run_test2(directory, only, report);
    } else if (set == "Test3") {
        run_test3(directory, only, report);
    } else {
        run_cross(directory, set, only, report);
    }
    report.print(set);
    return report.exit_status();
}
