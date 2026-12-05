// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Generator of the cases of the test verify_samples_selftest: a few synthetic vectors laid out
// as the four sets of external vectors, so that main/verify_samples.cpp
// can be tested without them. The expected outputs come from the independent
// reference model of fuzz/reference/ and not from the library under test; the file header is
// written here from table 7-1.
//
//   ccsds121x0b3_gen_verify_samples <sample dir>
//
// writes <sample dir>/in/verify_samples_selftest/ok/{B2,Test4,Test5,Test6}/ (vectors that the
// tool must pass) and .../bad/{B2,Test4,Test5,Test6}/ (each with deliberate defects that the tool
// must report as failures, see main/verify_samples_selftest.cmake for the counts). Only that
// folder is erased and rebuilt. The output is deterministic. Tool code: the STL is used freely.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/reference/encoder.hpp"
#include "verify_md5.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
using Samples = std::vector<std::int64_t>;
using ref121::Params;
using ref121::Preprocessor;

/// A file that could not be written ends the run.
bool g_failed = false;

/// @param[in] path a file to create (its folder is created).
/// @param[in] bytes its content.
void write_bytes(const fs::path &path, const Bytes &bytes) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        g_failed = true;
        static_cast<void>(std::fprintf(stderr, "cannot write %s\n", path.string().c_str()));
    }
}

/// @param[in] path a file to create.
/// @param[in] text its content.
void write_text(const fs::path &path, const std::string &text) {
    write_bytes(path, Bytes(text.begin(), text.end()));
}

/// @param[in] bits a string of '0' and '1'.
/// @return the octets, the last one filled with zeros.
Bytes pack(const std::string &bits) {
    Bytes bytes((bits.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (bits[i] == '1') {
            bytes[i / 8U] = static_cast<std::uint8_t>(bytes[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return bytes;
}

/// @param[in] value an unsigned integer.
/// @param[in] width its number of bits, up to 48.
/// @return the bits, most significant first.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the value, then its width
std::string field(std::uint64_t value, unsigned width) {
    std::string bits;
    for (unsigned i = width; i > 0U; --i) {
        bits += ((value >> (i - 1U)) & 1U) != 0U ? '1' : '0';
    }
    return bits;
}

/// @param[in] seed a seed.
/// @param[in] count the number of samples.
/// @param[in] p the parameters, which say the range.
/// @return a random walk with steps of a few units and some stretches of one value, so that the
///         coder meets small values and runs of zeros.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the seed, then the count
Samples walk(std::uint32_t seed, std::size_t count, const Params &p) {
    const std::int64_t low = ref121::sample_min(p);
    const std::int64_t high = ref121::sample_max(p);
    std::uint32_t state = seed;
    const auto next = [&state]() {
        state = state * 1664525U + 1013904223U;
        return state >> 8U;
    };
    Samples samples;
    std::int64_t x = low + (high - low) / 3;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t pick = next();
        if (pick % 8U >= 3U) {
            const std::int64_t step = static_cast<std::int64_t>(next() % 9U) - 4;
            x = std::clamp(x + step * (1 + (high / 4096)), low, high);
        }
        samples.push_back(x);
    }
    return samples;
}

/// @param[in] p the parameters.
/// @param[in] samples any number of samples, at least one.
/// @return the bits of the coded data sets (the padding of the last block is the model's).
std::string body_bits(const Params &p, const Samples &samples) {
    const ref121::Encoded encoded = ref121::encode(p, ref121::pad_samples(p, samples));
    if (!encoded.error.empty()) {
        static_cast<void>(std::fprintf(stderr, "reference model: %s\n", encoded.error.c_str()));
        g_failed = true;
    }
    return encoded.bits;
}

// ---------------------------------------------------------------------------------------------
// the B-2 era set
// ---------------------------------------------------------------------------------------------

/// @param[in] samples values.
/// @param[in] width octets per sample.
/// @return the octets, little endian.
Bytes little_endian(const Samples &samples, std::size_t width) {
    Bytes bytes;
    for (const std::int64_t value : samples) {
        for (std::size_t j = 0; j < width; ++j) {
            bytes.push_back(
                static_cast<std::uint8_t>(static_cast<std::uint64_t>(value) >> (8U * j)));
        }
    }
    return bytes;
}

/// @param[in] p the parameters.
/// @param[in] samples the input.
/// @param[in] aligned whether each reference sample interval is coded alone and filled to an octet.
/// @return the stream of a vector of the B-2 era set.
Bytes bare(const Params &p, const Samples &samples, bool aligned) {
    if (!aligned) {
        return pack(body_bits(p, samples));
    }
    Bytes out;
    const std::size_t chunk = std::size_t{p.r} * p.j;
    for (std::size_t at = 0; at < samples.size(); at += chunk) {
        const Samples part(samples.begin() + static_cast<std::ptrdiff_t>(at),
                           samples.begin() +
                               static_cast<std::ptrdiff_t>(std::min(at + chunk, samples.size())));
        const Bytes piece = pack(body_bits(p, part));
        out.insert(out.end(), piece.begin(), piece.end());
    }
    return out;
}

/// One vector of the B-2 era set.
///
/// @param[in] folder the folder of the set that holds it.
/// @param[in] data_name the name of the .dat file.
/// @param[in] stream_name the name of the compressed file.
/// @param[in] p the parameters.
/// @param[in] samples the input.
/// @param[in] width octets per sample in the .dat file.
/// @param[in] aligned see bare().
/// @param[in] write_data whether the .dat file is written (it is shared by several streams).
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
void b2_vector(const fs::path &folder, const std::string &data_name, const std::string &stream_name,
               const Params &p, const Samples &samples, std::size_t width, bool aligned,
               bool write_data) {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    if (write_data) {
        write_bytes(folder / data_name, little_endian(samples, width));
    }
    write_bytes(folder / stream_name, bare(p, samples, aligned));
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): n, J and r, as everywhere
Params make_params(unsigned n, unsigned j, unsigned r, bool is_signed, Preprocessor pre,
                   bool restricted) {
    Params p;
    p.n = n;
    p.j = j;
    p.r = r;
    p.is_signed = is_signed;
    p.pre = pre;
    p.restricted = restricted;
    return p;
}

void make_b2(const fs::path &root) {
    const fs::path all = root / "B2" / "AllOptions";
    const Params n5 = make_params(5, 16, 4096, false, Preprocessor::UnitDelay, false);
    b2_vector(all, "test_p256n05.dat", "test_p256n05.rz", n5, walk(1, 256, n5), 1, false, true);
    const Params n12 = make_params(12, 16, 4, false, Preprocessor::UnitDelay, false);
    b2_vector(all, "test_p256n12.dat", "test_p256n12.rz", n12, walk(2, 256, n12), 2, false, true);
    const Samples n3_samples =
        walk(3, 256, make_params(3, 16, 1, false, Preprocessor::UnitDelay, false));
    for (const bool restricted : {false, true}) {
        const Params p = make_params(3, 16, 4096, false, Preprocessor::UnitDelay, restricted);
        b2_vector(all, "test_p256n03.dat",
                  restricted ? "test_p256n03-restricted.rz" : "test_p256n03-basic.rz", p,
                  n3_samples, 1, false, !restricted);
    }
    const fs::path low = root / "B2" / "LowEntropyOptions";
    const Params lowset = make_params(2, 16, 4096, false, Preprocessor::UnitDelay, true);
    Samples zeros_and_ones(432, 0);
    for (std::size_t i = 100; i < 110; ++i) {
        zeros_and_ones[i] = static_cast<std::int64_t>(i % 2U);
    }
    b2_vector(low, "Lowset1_8bit.dat", "Lowset1_8bit.n02-restricted.rz", lowset, zeros_and_ones, 1,
              false, true);
    const fs::path extended = root / "B2" / "ExtendedParameters";
    const Params wide = make_params(32, 16, 4, false, Preprocessor::UnitDelay, false);
    const Samples wide_samples = walk(4, 600, wide);
    b2_vector(extended, "sar32bit.dat", "sar32bit.j16.r4.rz", wide, wide_samples, 4, false, true);
    const Params aligned = make_params(32, 64, 2, false, Preprocessor::UnitDelay, false);
    b2_vector(extended, "sar32bit.dat", "sar32bit.j64.r2.rz", aligned, wide_samples, 4, true,
              false);
}

// ---------------------------------------------------------------------------------------------
// the 121.0-B-3 sets
// ---------------------------------------------------------------------------------------------

/// What a vector with a file header needs to say about itself.
struct FileCase {
    Params params;
    unsigned word_size = 1;
    Samples samples;
};

/// @param[in] c the vector.
/// @return the header of 7.2.2, table 7-1, as 96 bits.
std::string header_bits(const FileCase &c) {
    const bool present = c.params.pre != Preprocessor::Absent;
    const unsigned predictor = c.params.pre == Preprocessor::UnitDelay ? 1U : 0U;
    const bool positive = !c.params.is_signed;
    const unsigned block_code =
        c.params.j == 8U ? 0U : (c.params.j == 16U ? 1U : (c.params.j == 32U ? 2U : 3U));
    return field(0, 1) + field(c.word_size - 1U, 3) + field(present ? 1U : 0U, 1) +
           field(predictor, 3) + field(0, 2) + field(positive ? 1U : 0U, 1) + field(0, 8) +
           field(c.params.n - 1U, 5) + field(0, 1) + field(block_code, 2) +
           field(c.params.restricted ? 1U : 0U, 1) + field(c.params.r - 1U, 12) + field(0, 8) +
           field(c.samples.size() - 1U, 48);
}

/// @param[in] c the vector.
/// @return the file of section 7: the header, the coded data sets and zeros up to a multiple of B
///         octets (7.2.3.2).
Bytes file_of(const FileCase &c) {
    Bytes bytes = pack(header_bits(c) + body_bits(c.params, c.samples));
    while (bytes.size() % c.word_size != 0U) {
        bytes.push_back(0U);
    }
    return bytes;
}

/// @param[in] c the vector.
/// @return the text of the hdr.txt file, as the sets have it.
std::string header_text(const FileCase &c) {
    const auto line = [](const std::string &key, std::uint64_t value) {
        std::string text = key;
        text.resize(39, ' ');
        return text + "= " + std::to_string(value) + "\n";
    };
    const unsigned predictor = c.params.pre == Preprocessor::UnitDelay ? 1U : 0U;
    return "\nHeader is as follows\n\n" + line("large_b", c.word_size) +
           line("preprocessor_status", c.params.pre != Preprocessor::Absent ? 1U : 0U) +
           line("predictor_type", predictor) + line("mapper_type", 0) +
           line("data_sense", c.params.is_signed ? 0U : 1U) + line("n", c.params.n) +
           line("large_j", c.params.j) +
           line("restricted_code_options", c.params.restricted ? 1U : 0U) + line("r", c.params.r) +
           line("large_n", c.samples.size()) + "\nHeader created successfully\n\n";
}

/// @param[in] number the number of the vector.
/// @return "sample-NNNNNN".
std::string stem_of(unsigned number) {
    const std::string digits = std::to_string(number);
    return "sample-" + std::string(6U - digits.size(), '0') + digits;
}

/// @param[in] samples values.
/// @return the octets of 32-bit big-endian words.
Bytes words_32_big(const Samples &samples) {
    Bytes bytes;
    for (const std::int64_t value : samples) {
        for (unsigned j = 4; j > 0U; --j) {
            bytes.push_back(
                static_cast<std::uint8_t>(static_cast<std::uint64_t>(value) >> (8U * (j - 1U))));
        }
    }
    return bytes;
}

/// The vectors of Test4 that the run passes.
std::vector<FileCase> test4_cases() {
    std::vector<FileCase> cases;
    // NOLINTBEGIN(bugprone-easily-swappable-parameters)
    const auto add = [&cases](unsigned n, unsigned j, unsigned r, bool is_signed, Preprocessor pre,
                              bool restricted, unsigned word_size, std::size_t count,
                              std::uint32_t seed) {
        FileCase c;
        c.params = make_params(n, j, r, is_signed, pre, restricted);
        c.word_size = word_size;
        c.samples = walk(seed, count, c.params);
        cases.push_back(c);
    };
    // NOLINTEND(bugprone-easily-swappable-parameters)
    add(3, 8, 1, false, Preprocessor::UnitDelay, false, 1, 16, 11);
    add(25, 8, 33, true, Preprocessor::UnitDelay, false, 1, 100, 12);
    add(1, 8, 2, false, Preprocessor::Absent, true, 3, 77, 13);
    add(16, 16, 5, true, Preprocessor::Bypass, false, 8, 200, 14);
    add(10, 32, 3, false, Preprocessor::UnitDelay, false, 5, 500, 15);
    add(2, 64, 4096, false, Preprocessor::UnitDelay, true, 2, 700, 16);
    return cases;
}

/// @param[in] folder the Test4 folder.
/// @param[in] c a vector.
/// @param[in] number its number.
void write_test4_vector(const fs::path &folder, const FileCase &c, unsigned number) {
    const std::string stem = stem_of(number);
    const std::string type = c.params.is_signed ? "s32be-" : "u32be-";
    write_bytes(folder / (stem + "-" + type + std::to_string(c.samples.size()) + ".raw"),
                words_32_big(c.samples));
    const Bytes file = file_of(c);
    write_bytes(folder / (stem + ".121"), file);
    write_bytes(folder / (stem + "-hdr.bin"), Bytes(file.begin(), file.begin() + 12));
    write_text(folder / (stem + "-hdr.txt"), header_text(c));
}

void make_test4(const fs::path &ok, const fs::path &bad) {
    const std::vector<FileCase> cases = test4_cases();
    for (unsigned i = 0; i < cases.size(); ++i) {
        write_test4_vector(ok / "Test4", cases[i], i);
    }
    // Defects: the last octet of the coded data changed; and an hdr.txt that says another n.
    write_test4_vector(bad / "Test4", cases[1], 0);
    Bytes damaged = file_of(cases[1]);
    damaged[damaged.size() - 1U] ^= 0x10U;
    write_bytes(bad / "Test4" / (stem_of(0) + ".121"), damaged);
    write_test4_vector(bad / "Test4", cases[4], 1);
    FileCase other = cases[4];
    other.params.n = 11;
    write_text(bad / "Test4" / (stem_of(1) + "-hdr.txt"), header_text(other));
}

/// One vector of Test5, with the image that it uses.
///
/// @param[in] folder the Test5 folder.
/// @param[in] c the vector.
/// @param[in] number its number.
/// @param[in] image the name of the image.
/// @param[in] wrong_md5 whether the info says a wrong checksum.
/// @param[in] write_image whether the image is part of the set.
void write_test5_vector(const fs::path &folder, const FileCase &c, unsigned number,
                        const std::string &image, bool wrong_md5, bool write_image) {
    const std::string stem = stem_of(number);
    const Bytes file = file_of(c);
    if (write_image) {
        Bytes bytes;
        for (const std::int64_t value : c.samples) {
            bytes.push_back(static_cast<std::uint8_t>(static_cast<std::uint64_t>(value) >> 8U));
            bytes.push_back(static_cast<std::uint8_t>(static_cast<std::uint64_t>(value)));
        }
        write_bytes(folder / "images" / image, bytes);
    }
    std::string digest = verify121::md5_hex(file);
    if (wrong_md5) {
        digest[0] = digest[0] == '0' ? '1' : '0';
    }
    write_text(folder / (stem + "-info.txt"), "SOURCE (" + stem + ".121) = " + image + "\nMD5 (" +
                                                  stem + ".121) = " + digest + "\nSIZE (" + stem +
                                                  ".121) = " + std::to_string(file.size()) + "\n");
    write_text(folder / (stem + "-hdr.txt"), header_text(c));
    write_bytes(folder / (stem + "-hdr.bin"), Bytes(file.begin(), file.begin() + 12));
    // Not part of the real set: the compressed file, so that the test can check the checksum
    // of the info with another program.
    write_bytes(folder / (stem + ".121"), file);
}

void make_test5(const fs::path &ok, const fs::path &bad) {
    FileCase unsigned_case;
    unsigned_case.params = make_params(12, 8, 6, false, Preprocessor::UnitDelay, false);
    unsigned_case.word_size = 2;
    unsigned_case.samples = walk(21, 96, unsigned_case.params);
    FileCase signed_case;
    signed_case.params = make_params(16, 16, 2, true, Preprocessor::Bypass, false);
    signed_case.word_size = 1;
    signed_case.samples = walk(22, 32, signed_case.params);
    FileCase absent_image = unsigned_case;
    absent_image.samples = walk(23, 16, absent_image.params);
    write_test5_vector(ok / "Test5", unsigned_case, 0, "tiny_a-u16be-2x6x8.raw", false, true);
    write_test5_vector(ok / "Test5", unsigned_case, 1, "tiny_a-u16be-2x6x8.raw", false, false);
    write_test5_vector(ok / "Test5", signed_case, 2, "tiny_b-s16be-1x4x8.raw", false, true);
    write_test5_vector(ok / "Test5", absent_image, 3, "missing_c-u16be-1x1x16.raw", false, false);
    // Defects: a checksum that is wrong.
    write_test5_vector(bad / "Test5", unsigned_case, 0, "tiny_a-u16be-2x6x8.raw", true, true);
}

// ---------------------------------------------------------------------------------------------
// the streams that are not valid
// ---------------------------------------------------------------------------------------------

void make_test6(const fs::path &ok, const fs::path &bad) {
    FileCase c;
    c.params = make_params(8, 8, 2, false, Preprocessor::UnitDelay, false);
    c.word_size = 2;
    c.samples = walk(31, 40, c.params);
    const Bytes valid = file_of(c);
    std::string codes;
    const auto put = [&codes](const fs::path &folder, const std::string &name, const Bytes &bytes,
                              const std::string &code) {
        write_bytes(folder / name, bytes);
        codes += name + ", " + code + "\n";
    };
    Bytes reserved = valid;
    reserved[1] |= 0x01U; // a bit of the first reserved field of the second octet
    put(ok / "Test6", "sample-000000.not_121", reserved, "E_NON_ZERO_RESERVED_OR_PADDING");
    put(ok / "Test6", "sample-000001.not_121", Bytes(valid.begin(), valid.end() - 3),
        "E_UNEXPECTED_END_OF_FILE");
    Bytes reserved_code = valid;
    reserved_code[0] =
        static_cast<std::uint8_t>((reserved_code[0] & 0xF0U) | 0x04U);      // predictor code
    reserved_code[0] = static_cast<std::uint8_t>(reserved_code[0] | 0x08U); // present
    put(ok / "Test6", "sample-000002.not_121", reserved_code, "E_INVALID_HEADER");
    put(ok / "Test6", "sample-000003.not_121_but_may_decode_ok", valid,
        "E_NON_ZERO_RESERVED_OR_PADDING");
    put(ok / "Test6", "sample-000004.not_121", Bytes(valid.begin(), valid.begin() + 7),
        "E_UNEXPECTED_END_OF_FILE");
    Bytes after = valid;
    after.push_back(0U); // an octet after the end of the file
    put(ok / "Test6", "sample-000005.not_121", after, "E_MISSING_EXTERNAL_TABLES");
    // Not what the code says: the stream is refused, but with another kind of error.
    put(ok / "Test6", "sample-000006.not_121", Bytes(valid.begin(), valid.end() - 3),
        "E_NON_ZERO_RESERVED_OR_PADDING");
    write_text(ok / "Test6" / "error_codes.txt", codes);
    // A defect: a valid file that is called not valid.
    codes.clear();
    put(bad / "Test6", "sample-000000.not_121", valid, "E_NON_ZERO_RESERVED_OR_PADDING");
    write_text(bad / "Test6" / "error_codes.txt", codes);
}

void make_b2_bad(const fs::path &bad) {
    // The B2 vectors that the run passes, copied, with one octet of a stream changed.
    const Params p = make_params(5, 16, 4096, false, Preprocessor::UnitDelay, false);
    const Samples samples = walk(1, 256, p);
    const fs::path folder = bad / "B2" / "AllOptions";
    write_bytes(folder / "test_p256n05.dat", little_endian(samples, 1));
    Bytes stream = bare(p, samples, false);
    stream[stream.size() / 2U] ^= 0x04U;
    write_bytes(folder / "test_p256n05.rz", stream);
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        static_cast<void>(
            std::fprintf(stderr, "usage: ccsds121x0b3_gen_verify_samples <sample dir>\n"));
        return 1;
    }
    const fs::path root = fs::path(argv[1]) / "in" / "verify_samples_selftest";
    std::error_code error;
    fs::remove_all(root, error);
    make_b2(root / "ok");
    make_b2_bad(root / "bad");
    make_test4(root / "ok", root / "bad");
    make_test5(root / "ok", root / "bad");
    make_test6(root / "ok", root / "bad");
    return g_failed ? 1 : 0;
}
