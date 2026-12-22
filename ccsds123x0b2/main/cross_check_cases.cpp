// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Cases for the comparison with another implementation by SHA-256 summaries of output files. The
// cases are made here, deterministically; no sample file is part of the repository.
//
//   ccsds123x0b2_cross_check_cases write SHARED
//   ccsds123x0b2_cross_check_cases run SHARED OURS
//
// write makes the input and parameter files of every case in the directory SHARED, in the form of
// the vectors that main/verify_samples.cpp reads as set Test1, and SHARED/cases.txt, one line per
// case with its name and the names of the two output files wanted.
//
// run takes everything from the files of SHARED: for every line of cases.txt it compresses the raw
// image into OURS/NAME.flex and decompresses that file into OURS/NAME-decompressed.raw, and
// checks what can be checked without another implementation: the header part is read and written
// again byte for byte and starts the compressed image, the supplementary table texts agree with
// it, the compressed image gives back the error limit values and the hybrid initial accumulator
// values of the side files, a lossless image comes back equal, and every decompressed sample is
// the reconstructed sample of the compressor and within the error limits.
//
// Exit status: 0 all done and every check passed, 1 something failed, 2 wrong command line.
// Tool code: the STL is used freely.

// cppcheck reports that it analyzes only part of the branches of this file; it is a note about
// its own limit, not a finding.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "cross_check_coder_cases.hpp"
#include "cross_check_general_cases.hpp"
#include "cross_check_hybrid_cases.hpp"
#include "cross_check_predictor_cases.hpp"
#include "cross_check_support.hpp"
#include "verify_files.hpp"
#include "verify_support.hpp"
#include "verify_text.hpp"

#include <array>

namespace {

using verify123::Bytes;
using verify123::Header;
using verify123::Limits;
namespace fs = std::filesystem;

constexpr ccsds123::RawFormat kRawFormat = {.layout = ccsds123::SampleLayout::Bsq,
                                            .byte_order = common::ByteOrder::Big,
                                            .bytes_per_sample = 4};

/// @return whether ok; prints what failed when not.
bool check(const std::string &name, bool ok, const std::string &what) {
    if (!ok) {
        std::printf("FAIL %s: %s\n", name.c_str(), what.c_str());
    }
    return ok;
}

// ---------------------------------------------------------------------------------------------
// write

/// Writes the files of the cases as they are made.
class Writer {
  public:
    explicit Writer(fs::path directory) : directory_(std::move(directory)) {}

    /// Completes the name of a case, validates it, and writes its files.
    void take(cross_check::Case &c) {
        const std::string stem = c.name;
        std::array<char, 16> number{};
        static_cast<void>(std::snprintf(number.data(), number.size(), "p3_%03u_", ++count_));
        c.name = number.data() + stem;
        ++per_stem_[stem];
        const ccsds123::Parameters params = c.parameters();
        const auto sizes = ccsds123::compression_sizes(params);
        if (!check(c.name, sizes.has_value(),
                   sizes.has_value()
                       ? ""
                       : "the parameters are refused: " + verify123::error_name(sizes.error()))) {
            ok_ = false;
            return;
        }
        ok_ = check(c.name,
                    c.limits.absolute.size() == (*sizes).limits.absolute &&
                        c.limits.relative.size() == (*sizes).limits.relative,
                    "wrong number of error limit values") &&
              ok_;
        const bool outside = std::ranges::any_of(c.samples, [&c](cross_check::Sample sample) {
            return sample < c.lowest() || sample > c.highest();
        });
        ok_ = check(c.name, !outside, "a sample is outside the dynamic range") && ok_;
        if (!c.intended.empty()) {
            check_intended(c);
        }
        ok_ = check(c.name, cross_check::write_case(directory_, c), "a file cannot be written") &&
              ok_;
        list_ += c.name + " " + c.name + ".flex " + c.name + "-decompressed.raw\n";
        samples_ += c.samples.size();
    }

    /// @return whether every case was valid and every file was written.
    bool end() {
        ok_ = cross_check::write_text(directory_ / "cases.txt", list_) && ok_;
        for (const auto &[stem, count] : per_stem_) {
            std::printf("   %-28s %zu\n", stem.c_str(), count);
        }
        std::printf("== written: %u cases, %zu samples, %s\n", count_, samples_,
                    ok_ ? "all valid" : "with failures");
        return ok_;
    }

  private:
    /// A case that was built from chosen mapped quantizer indices must give those indices.
    void check_intended(const cross_check::Case &c) {
        const Bytes raw = cross_check::raw_file(c);
        std::vector<std::uint32_t> mapped;
        const std::string why =
            verify123::ErrorBoundCheck::run(c.parameters(), kRawFormat, raw, raw, c.limits, mapped);
        ok_ = check(c.name, why.empty() && mapped == c.intended,
                    "the samples do not give the intended mapped indices " + why) &&
              ok_;
    }

    fs::path directory_;
    std::string list_;
    std::map<std::string, std::size_t> per_stem_;
    unsigned count_ = 0;
    std::size_t samples_ = 0;
    bool ok_ = true;
};

bool write_cases(const fs::path &directory) {
    Writer writer(directory);
    const cross_check::Emit emit = [&writer](cross_check::Case &c) { writer.take(c); };
    cross_check::hybrid_cases(emit);
    cross_check::coder_cases(emit);
    cross_check::predictor_cases(emit);
    cross_check::general_cases(emit);
    return writer.end();
}

// ---------------------------------------------------------------------------------------------
// run

/// One case to run: its name, the name of its raw image file and the two directories.
struct Job {
    fs::path shared;
    fs::path ours;
    std::string name;
    std::string raw_name;
};

/// What the input files of a case say: everything that compression takes.
struct Loaded {
    Bytes raw;
    Bytes header_part;
    Bytes optional_tables;
    Header header;
    Limits limits;
    std::vector<std::uint64_t> accumulators;
};

/// @return the contents of a file of the case; empty, with a message and ok cleared, when it
///         cannot be read.
Bytes input_file(const Job &job, const std::string &file, bool &ok) {
    std::optional<Bytes> bytes = verify123::read_file(job.shared / file);
    if (!bytes.has_value()) {
        ok = check(job.name, false, "cannot read " + file);
        return {};
    }
    return *std::move(bytes);
}

/// The header of a header part or of a compressed image, with the tables of the optional tables
/// file.
///
/// @return whether it was read.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the header bytes, then the tables
bool read_with_tables(const Job &job, const Bytes &bytes, const Bytes &optional_tables,
                      Header &header) {
    header = Header{};
    header.supplied = verify123::every_table();
    auto read = verify123::read_header(bytes, header);
    if (read.has_value()) {
        if (!check(job.name, verify123::apply_optional_tables(optional_tables, header),
                   "the optional tables file does not hold exactly the omitted tables")) {
            return false;
        }
        read = verify123::read_header(bytes, header);
    }
    if (!read.has_value()) {
        return check(job.name, false, "header read: " + verify123::error_name(read.error()));
    }
    return true;
}

/// @return whether the table texts of the case agree with the header.
bool check_table_texts(const Job &job, const Header &header) {
    const auto &tables = header.params.header.supplementary_tables;
    for (std::size_t i = 0; i <= 15U; ++i) {
        const auto text =
            verify123::read_text(job.shared / (job.name + "-sit_" + std::to_string(i) + ".txt"));
        if (!text.has_value()) {
            return false;
        }
        const bool agrees = i < tables.size()
                                ? verify123::compare_table_text(*text, tables[i]).empty()
                                : (*text).empty();
        if (!agrees) {
            return false;
        }
    }
    return true;
}

/// Reads the input files of a case.
///
/// @return whether they were read and agree with each other.
bool load(const Job &job, Loaded &in) {
    bool ok = true;
    in.raw = input_file(job, job.raw_name, ok);
    in.header_part = input_file(job, job.name + "-hdr.bin", ok);
    in.optional_tables = input_file(job, job.name + "-optional_tables.bin", ok);
    const Bytes limit_file = input_file(job, job.name + "-error_limits.bin", ok);
    const Bytes accumulator_file =
        input_file(job, job.name + "-hybrid_initial_accumulators.bin", ok);
    if (!ok || !read_with_tables(job, in.header_part, in.optional_tables, in.header)) {
        return false;
    }
    const ccsds123::Parameters &params = in.header.params;
    ok = check(job.name, verify123::written_header(params) == in.header_part, "header round trip");
    ok = check(job.name, check_table_texts(job, in.header), "supplementary table texts") && ok;
    ok = check(job.name, verify123::side_limits(limit_file, params, in.limits),
               "error limits file") &&
         ok;
    common::BitReader bits(accumulator_file);
    if (params.encoding.coder == ccsds123::EntropyCoderType::Hybrid) {
        const unsigned width =
            unsigned{params.image.dynamic_range} + params.encoding.hybrid.initial_count_exponent;
        in.accumulators = verify123::take_numbers(bits, width, params.image.nz);
        verify123::to_byte_boundary(bits);
    }
    return check(job.name, !bits.overrun() && bits.bit_position() == bits.size_bits(),
                 "accumulators file") &&
           ok;
}

/// Compresses a case and checks the form of the compressed image.
///
/// @return the compressed image, or nothing.
std::optional<Bytes> compress_case(const Job &job, const Loaded &in) {
    ccsds123::Parameters params = in.header.params;
    params.encoding.hybrid.initial_accumulators = {in.accumulators.data(), in.accumulators.size()};
    auto compressed = verify123::compress_image(params, in.raw, kRawFormat, in.limits);
    if (!compressed.has_value()) {
        static_cast<void>(
            check(job.name, false, "compress: " + verify123::error_name(compressed.error())));
        return std::nullopt;
    }
    const Bytes &flex = *compressed;
    if (!check(job.name,
               flex.size() >= in.header_part.size() &&
                   std::equal(in.header_part.begin(), in.header_part.end(), flex.begin()),
               "the compressed image does not start with the header part") ||
        !check(job.name, flex.size() % params.encoding.output_word_size == 0U,
               "size not a multiple of the output word")) {
        return std::nullopt;
    }
    return *std::move(compressed);
}

/// Decompresses a compressed image, knowing it and the omitted tables only, and checks the
/// result against the inputs.
///
/// @param[out] raw the decompressed image.
/// @return whether every check passed.
bool decompress_case(const Job &job, const Loaded &in, const Bytes &flex, Bytes &raw) {
    Header header;
    if (!read_with_tables(job, flex, in.optional_tables, header)) {
        return false;
    }
    bool ok = check(job.name, verify123::written_header(header.params) == in.header_part,
                    "header round trip from the compressed image");
    auto decoded = verify123::decompress_image(flex, header, kRawFormat);
    if (!decoded.has_value()) {
        return check(job.name, false, "decompress: " + verify123::error_name(decoded.error()));
    }
    const verify123::Decoded &out = *decoded;
    const bool lossless =
        header.params.predictor.fidelity.method == ccsds123::FidelityMethod::Lossless;
    ok = check(job.name, !lossless || out.raw == in.raw, "lossless image differs") && ok;
    ok = check(job.name,
               out.limits.absolute == in.limits.absolute &&
                   out.limits.relative == in.limits.relative,
               "decoded error limit values differ from the file") &&
         ok;
    const bool hybrid = header.params.encoding.coder == ccsds123::EntropyCoderType::Hybrid;
    ok = check(job.name, !hybrid || out.hybrid_accumulators == in.accumulators,
               "recovered initial accumulator values differ from the file") &&
         ok;
    // The bound is computed from the parameters of compression.
    std::vector<std::uint32_t> mapped;
    const std::string why = verify123::ErrorBoundCheck::run(in.header.params, kRawFormat, in.raw,
                                                            out.raw, in.limits, mapped);
    ok = check(job.name, why.empty(), "error bound: " + why) && ok;
    raw = out.raw;
    return ok;
}

/// Compresses and decompresses one case, checks it and writes the two output files.
bool run_case(const Job &job) {
    Loaded in;
    if (!load(job, in)) {
        return false;
    }
    const std::optional<Bytes> flex = compress_case(job, in);
    Bytes raw;
    if (!flex.has_value() || !decompress_case(job, in, *flex, raw)) {
        return false;
    }
    return check(job.name,
                 cross_check::write_file(job.ours / (job.name + ".flex"), *flex) &&
                     cross_check::write_file(job.ours / (job.name + "-decompressed.raw"), raw),
                 "an output file cannot be written");
}

bool run_cases(const fs::path &shared, const fs::path &ours) {
    const auto list = verify123::read_text(shared / "cases.txt");
    if (!list.has_value()) {
        static_cast<void>(std::fprintf(stderr, "cannot read cases.txt\n"));
        return false;
    }
    std::map<std::string, std::string> raw_names;
    for (const fs::path &raw : verify123::files_with(shared, ".raw")) {
        const std::string file = raw.filename().string();
        raw_names[file.substr(0, file.find('-'))] = file;
    }
    std::size_t run = 0;
    std::size_t failed = 0;
    for (const std::string &line : verify123::split(*list, '\n')) {
        if (line.empty()) {
            continue;
        }
        const std::string name = line.substr(0, line.find(' '));
        ++run;
        const Job job = {.shared = shared, .ours = ours, .name = name, .raw_name = raw_names[name]};
        failed += run_case(job) ? 0U : 1U;
    }
    std::printf("== run: %zu cases, %zu failed\n", run, failed);
    return run > 0U && failed == 0U;
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string> arguments(argv + 1, argv + argc);
    // A crash must not lose the lines printed so far.
    static_cast<void>(std::setvbuf(stdout, nullptr, _IOLBF, 0));
    std::error_code error;
    if (arguments.size() == 2U && arguments[0] == "write") {
        fs::create_directories(arguments[1], error);
        return write_cases(arguments[1]) ? 0 : 1;
    }
    if (arguments.size() == 3U && arguments[0] == "run") {
        fs::create_directories(arguments[2], error);
        return run_cases(arguments[1], arguments[2]) ? 0 : 1;
    }
    static_cast<void>(std::fprintf(stderr,
                                   "usage: ccsds123x0b2_cross_check_cases write SHARED\n"
                                   "       ccsds123x0b2_cross_check_cases run SHARED OURS\n"));
    return 2;
}
