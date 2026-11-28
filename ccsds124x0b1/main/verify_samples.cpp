// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The verification run over the external vectors under sample/private (not in the
// repository). Tool code: the STL is used freely.
//
//   ccsds124x0b1_verify_samples DIRECTORY SET [--list]
//
// DIRECTORY is ccsds124x0b1/sample/private. SET is one of
//   encoder              each input case compressed and compared with its expected output
//   decode               each expected output decompressed and compared with the input vectors
//   invalid              the compressed samples that are not valid: each must be refused
//   roundtrip_original   each raw file of testdata compressed with a few schedules of parameters,
//   roundtrip_sequences  decompressed and compared. The vector length is the one that the file
//   roundtrip_synthetic  name gives
// With --list, the encoder set also prints one line for every case.
//
// The exit status is 0 when something was compared and nothing failed, 1 when not, 2 for a wrong
// command line and 77 when the vectors are absent (ctest then reports the test as skipped).
//
// What the standard does not say, and is taken from the vectors' description or chosen here: the
// layout of a case (verify_cases.hpp), the octets of vectors and of output vectors, and the
// schedules of the round trips.
//
// cppcheck stops following all branches of the included headers and says so in a note.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "schedule.hpp"
#include "tool_support.hpp"
#include "verify_cases.hpp"
#include "verify_report.hpp"

#include <ccsds124x0b1/ccsds124.hpp>
#include <ccsds124x0b1/framing.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <optional>
#include <regex>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;
using verify124::Bytes;
using verify124::Compressed;
using verify124::EncoderCase;
using verify124::Report;

constexpr int kSkipped = 77;

/// @return the files under a directory, at any depth, whose names end in `suffix`, sorted.
[[nodiscard]] std::vector<fs::path> files_under(const fs::path &directory,
                                                std::string_view suffix) {
    std::vector<fs::path> found;
    for (const auto &entry : fs::recursive_directory_iterator(directory)) {
        if (entry.is_regular_file() && entry.path().filename().string().ends_with(suffix)) {
            found.push_back(entry.path());
        }
    }
    std::ranges::sort(found);
    return found;
}

/// One case of the encoder set with its expected output.
struct VectorPair {
    std::string name;
    Bytes input;
    Bytes expected;
};

/// @return whether both files of a case were read.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the set, then one of its files
[[nodiscard]] bool read_pair(const fs::path &set, const fs::path &input, VectorPair &pair) {
    pair.name = input.stem().string();
    const fs::path output = set / "encoder_output" / (pair.name + ".124");
    return tool124::read_file(input.string(), pair.input) &&
           tool124::read_file(output.string(), pair.expected);
}

/// @return empty when both are equal, else where our output first differs from the expected one.
[[nodiscard]] std::string difference(const Compressed &ours, const Bytes &expected) {
    if (ours.bytes == expected) {
        return {};
    }
    const auto at = std::ranges::mismatch(ours.bytes, expected);
    const auto octet = static_cast<std::size_t>(at.in1 - ours.bytes.begin());
    std::string text = "ours " + std::to_string(ours.bytes.size()) + " octets, expected " +
                       std::to_string(expected.size()) + "; first difference at octet " +
                       std::to_string(octet);
    if (octet < ours.bytes.size()) {
        const auto next = std::ranges::upper_bound(ours.starts, octet);
        const auto packet = static_cast<std::size_t>(next - ours.starts.begin()) - 1U;
        text += ", octet " + std::to_string(octet - ours.starts[packet]) + " of our o_" +
                std::to_string(packet);
        if (octet < expected.size()) {
            text += " (ours " + std::to_string(ours.bytes[octet]) + ", expected " +
                    std::to_string(expected[octet]) + ")";
        }
    }
    return text;
}

/// Compresses every case and compares the output.
void check_encoder_case(const VectorPair &pair, bool list, Report &report) {
    const EncoderCase parts = verify124::parse_case(pair.input);
    const Compressed ours = verify124::compress_case(parts);
    const std::string facts = "F=" + std::to_string(parts.length) + ", whole input vectors " +
                              std::to_string(parts.cycles.size()) + ", output vectors " +
                              std::to_string(ours.starts.size()) + ", stop: " + ours.stop;
    std::string why = difference(ours, pair.expected);
    if (!why.empty()) {
        why += "; " + facts;
        report.note("differs, stop: " + ours.stop);
    } else if (ours.bytes.empty()) {
        report.note("equal, both empty, stop: " + ours.stop);
    } else {
        report.note("equal, not empty, stop: " + ours.stop);
    }
    report.check("compressed output", why);
    if (list) {
        std::printf("CASE %s %s, octets %zu\n", pair.name.c_str(), facts.c_str(),
                    ours.bytes.size());
    }
}

/// Decompresses an expected output, whole and with nothing lost, and compares every vector with
/// the input vector of the same time.
///
/// @param[in] pair the case.
/// @param[in] parts its input taken apart.
/// @param[in] accepted the input vectors before the first thing that the compressor refuses.
/// @param[in] length F for the decompressor, or 0 to learn it from the stream.
/// @return empty when exactly the accepted input vectors came back.
[[nodiscard]] std::string
decode_expected(const VectorPair &pair, const EncoderCase &parts,
                // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a count, then F
                std::size_t accepted, std::uint32_t length) {
    const std::uint32_t largest = length != 0U ? length : ccsds124::kMaxVectorLength;
    std::vector<std::uint32_t> memory(ccsds124::decompressor_memory_words(largest));
    ccsds124::Decompressor decompressor;
    if (!decompressor.init(memory, length).has_value()) {
        return "the decompressor does not start";
    }
    Bytes vector(decompressor.output_bytes());
    ccsds124::FramedReader reader(pair.expected);
    std::size_t t = 0;
    for (; !reader.at_end(); ++t) {
        const std::size_t at = reader.position();
        const auto result = reader.next(decompressor, vector);
        if (!result.has_value()) {
            return "output vector " + std::to_string(t) + " at octet " + std::to_string(at) + ": " +
                   tool124::describe(result.error());
        }
        if (t >= parts.cycles.size()) {
            return "more output vectors than whole input vectors";
        }
        if (decompressor.vector_length() != parts.length ||
            !std::ranges::equal(parts.cycles[t].vector,
                                std::span(vector).first(parts.cycles[t].vector.size()))) {
            return "output vector " + std::to_string(t) + " does not give the input vector";
        }
    }
    if (t != accepted) {
        return "holds " + std::to_string(t) + " output vectors; the compressor accepts " +
               std::to_string(accepted) + " input vectors";
    }
    return {};
}

/// Decompresses one expected output, with F given and with F learned.
void check_decode_case(const VectorPair &pair, Report &report) {
    if (pair.expected.empty()) {
        report.skip("decompression", "the expected output is empty: nothing to decompress");
        return;
    }
    const EncoderCase parts = verify124::parse_case(pair.input);
    if (parts.mask.empty()) {
        report.check("decompression", "an expected output that is not empty for a case without F");
        return;
    }
    const std::size_t accepted = verify124::compress_case(parts).starts.size();
    report.check("decompression, F given", decode_expected(pair, parts, accepted, parts.length));
    report.check("decompression, F learned", decode_expected(pair, parts, accepted, 0U));
}

/// Runs the encoder or the decode set.
[[nodiscard]] int run_cases(const fs::path &data, const std::string &set, bool list) {
    const fs::path directory = data / "encoder_verification";
    if (!fs::is_directory(directory)) {
        std::printf("skipped: %s is absent\n", directory.string().c_str());
        return kSkipped;
    }
    Report report;
    for (const fs::path &input : files_under(directory / "encoder_input", ".raw+config")) {
        VectorPair pair;
        if (!read_pair(directory, input, pair)) {
            return 1;
        }
        report.begin(pair.name);
        if (set == "encoder") {
            check_encoder_case(pair, list, report);
        } else {
            check_decode_case(pair, report);
        }
        report.end();
    }
    report.print(set);
    return report.exit_status();
}

/// Reads a compressed sample that is not valid until it is refused.
void check_invalid_sample(const Bytes &stream, const std::string &name, Report &report) {
    std::vector<std::uint32_t> memory(
        ccsds124::decompressor_memory_words(ccsds124::kMaxVectorLength));
    ccsds124::Decompressor decompressor;
    if (!decompressor.init(memory).has_value()) {
        report.check("refused", "the decompressor does not start");
        return;
    }
    Bytes vector(decompressor.output_bytes());
    ccsds124::FramedReader reader(stream);
    std::size_t t = 0;
    for (; !reader.at_end(); ++t) {
        const auto result = reader.next(decompressor, vector);
        if (!result.has_value()) {
            std::printf("%s: %zu octets; %zu output vectors decoded (F=%u); then at output "
                        "vector %zu, octet %zu: %s\n",
                        name.c_str(), stream.size(), t,
                        static_cast<unsigned>(decompressor.vector_length()), t, reader.position(),
                        tool124::describe(result.error()).c_str());
            const bool refused = result.error() == ccsds124::Error::InvalidCodedData ||
                                 result.error() == ccsds124::Error::TruncatedData;
            report.check("refused",
                         refused ? "" : "stopped, but not refused as invalid or truncated");
            return;
        }
    }
    report.check("refused", "read to the end, " + std::to_string(t) + " output vectors");
}

/// Runs the set of the samples that are not valid.
[[nodiscard]] int run_invalid(const fs::path &data) {
    const fs::path directory = data / "testdata" / "invalid_compressed_samples";
    if (!fs::is_directory(directory)) {
        std::printf("skipped: %s is absent\n", directory.string().c_str());
        return kSkipped;
    }
    Report report;
    for (const fs::path &path : files_under(directory, ".124")) {
        Bytes stream;
        if (!tool124::read_file(path.string(), stream)) {
            return 1;
        }
        report.begin(path.filename().string());
        check_invalid_sample(stream, path.filename().string(), report);
        report.end();
    }
    report.print("invalid");
    return report.exit_status();
}

/// @return F as the name of a raw file gives it: "FL<octets>bytes", "<bits>bitpp" or
///         "<bits>bps"; or nothing.
[[nodiscard]] std::optional<std::uint32_t> length_of_name(const std::string &name) {
    static const std::regex pattern("(FL([0-9]+)bytes)|(_([0-9]+)(bitpp|bps))\\.raw$");
    std::smatch found;
    if (!std::regex_search(name, found, pattern)) {
        return std::nullopt;
    }
    const bool in_octets = found[2].matched;
    const std::string digits = in_octets ? found[2].str() : found[4].str();
    std::uint32_t number = 0U;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
    if (parsed.ec != std::errc{}) {
        return std::nullopt;
    }
    return in_octets ? number * 8U : number;
}

/// A schedule of a round trip with the name that the output gives it.
struct NamedSchedule {
    std::string_view name;
    tool124::Schedule schedule;
};

/// Chosen here: nothing recommends any of them.
constexpr std::array kSchedules{
    NamedSchedule{.name = "R=0, no periods", .schedule = {}},
    NamedSchedule{.name = "R=1, periods p 20, f 50, r 100",
                  .schedule = {.robustness = 1U,
                               .new_mask_period = 20U,
                               .send_mask_period = 50U,
                               .uncompressed_period = 100U}},
    NamedSchedule{.name = "R=3, p, f and r at every t",
                  .schedule = {.robustness = 3U,
                               .new_mask_period = 1U,
                               .send_mask_period = 1U,
                               .uncompressed_period = 1U}},
    NamedSchedule{.name = "R=7, periods p 7, f 31, r 97",
                  .schedule = {.robustness = 7U,
                               .new_mask_period = 7U,
                               .send_mask_period = 31U,
                               .uncompressed_period = 97U}},
};

/// A raw file of input vectors with its vector length.
struct RawFile {
    Bytes bytes;
    std::uint32_t length = 0U;
};

/// Compresses a raw file into one framed stream.
///
/// @param[in] raw whole vectors.
/// @param[in] schedule the parameters.
/// @param[out] stream the framed stream.
/// @return empty, or what was refused.
[[nodiscard]] std::string compress_raw(const RawFile &raw, const tool124::Schedule &schedule,
                                       Bytes &stream) {
    const std::size_t size = ccsds124::vector_bytes(raw.length);
    std::vector<std::uint32_t> memory(ccsds124::compressor_memory_words(raw.length));
    const Bytes mask(size, 0U);
    ccsds124::Compressor compressor;
    if (!compressor.init(raw.length, mask, memory).has_value()) {
        return "the compressor does not start";
    }
    Bytes packet(ccsds124::max_packet_bytes(raw.length));
    for (std::size_t t = 0; t < raw.bytes.size() / size; ++t) {
        const auto made = compressor.compress(tool124::schedule_params(schedule, t),
                                              std::span(raw.bytes).subspan(t * size, size), packet);
        if (!made.has_value()) {
            return "input vector " + std::to_string(t) + ": " + tool124::describe(made.error());
        }
        stream.insert(stream.end(), packet.begin(),
                      packet.begin() + static_cast<std::ptrdiff_t>((*made).bytes));
    }
    return {};
}

/// Decompresses a framed stream and compares it with the raw file.
///
/// @return empty when the stream gives exactly the vectors of the file.
[[nodiscard]] std::string decompress_raw(const RawFile &raw, const Bytes &stream) {
    const std::size_t size = ccsds124::vector_bytes(raw.length);
    std::vector<std::uint32_t> memory(
        ccsds124::decompressor_memory_words(ccsds124::kMaxVectorLength));
    ccsds124::Decompressor decompressor;
    if (!decompressor.init(memory).has_value()) {
        return "the decompressor does not start";
    }
    Bytes vector(decompressor.output_bytes());
    ccsds124::FramedReader reader(stream);
    std::size_t t = 0;
    for (; !reader.at_end(); ++t) {
        const auto result = reader.next(decompressor, vector);
        if (!result.has_value()) {
            return "output vector " + std::to_string(t) + ": " + tool124::describe(result.error());
        }
        if (decompressor.vector_length() != raw.length || t >= raw.bytes.size() / size ||
            !std::ranges::equal(std::span(raw.bytes).subspan(t * size, size),
                                std::span(vector).first(size))) {
            return "output vector " + std::to_string(t) + " does not give the input vector";
        }
    }
    if (t != raw.bytes.size() / size) {
        return "fewer vectors than the file holds";
    }
    return {};
}

/// The round trips of one raw file, each counted as one vector of the report.
[[nodiscard]] bool check_raw_file(const fs::path &path, Report &report) {
    const std::string name = path.filename().string();
    RawFile raw;
    if (!tool124::read_file(path.string(), raw.bytes)) {
        return false;
    }
    const std::optional<std::uint32_t> length = length_of_name(name);
    if (!length.has_value() || *length < ccsds124::kMinVectorLength ||
        *length > ccsds124::kMaxVectorLength || raw.bytes.empty() ||
        raw.bytes.size() % ccsds124::vector_bytes(*length) != 0U) {
        report.begin(name);
        report.check("round trip", "no vector length in the name, or not whole vectors of it");
        report.end();
        return true;
    }
    raw.length = *length;
    for (const NamedSchedule &named : kSchedules) {
        report.begin(name + " [" + std::string(named.name) + "]");
        Bytes stream;
        std::string why = compress_raw(raw, named.schedule, stream);
        if (why.empty()) {
            why = decompress_raw(raw, stream);
        }
        report.check("round trip", why);
        if (why.empty()) {
            std::printf("ok %s [%s]: F=%u, %zu vectors, %zu octets to %zu\n", name.c_str(),
                        std::string(named.name).c_str(), static_cast<unsigned>(raw.length),
                        raw.bytes.size() / ccsds124::vector_bytes(raw.length), raw.bytes.size(),
                        stream.size());
        }
        report.end();
    }
    return true;
}

/// Runs the round trips over one folder of raw files.
[[nodiscard]] int run_roundtrip(const fs::path &data, const std::string &set,
                                std::string_view folder) {
    const fs::path directory = data / "testdata" / folder;
    if (!fs::is_directory(directory)) {
        std::printf("skipped: %s is absent\n", directory.string().c_str());
        return kSkipped;
    }
    Report report;
    for (const fs::path &path : files_under(directory, ".raw")) {
        // cppcheck-suppress useStlAlgorithm // not a search: the call prints and counts
        if (!check_raw_file(path, report)) {
            return 1;
        }
    }
    report.print(set);
    return report.exit_status();
}

} // namespace

int main(int argc, char **argv) {
    const std::vector<std::string_view> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    const bool list = arguments.size() == 3U && arguments[2] == "--list";
    if (arguments.size() != 2U && !list) {
        static_cast<void>(tool124::fail("usage: ccsds124x0b1_verify_samples DIRECTORY SET "
                                        "[--list]"));
        return 2;
    }
    const fs::path data(arguments[0]);
    const std::string set(arguments[1]);
    if (set == "encoder" || set == "decode") {
        return run_cases(data, set, list);
    }
    if (set == "invalid") {
        return run_invalid(data);
    }
    if (set == "roundtrip_original") {
        return run_roundtrip(data, set, "original_ccsds_hktm_sets");
    }
    if (set == "roundtrip_sequences") {
        return run_roundtrip(data, set, "hktm_test_samples");
    }
    if (set == "roundtrip_synthetic") {
        return run_roundtrip(data, set, "hktm_synthetic_samples");
    }
    static_cast<void>(tool124::fail("unknown set " + set));
    return 2;
}
