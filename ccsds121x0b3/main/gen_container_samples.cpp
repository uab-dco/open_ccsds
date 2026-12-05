// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the packaging of the coded data: the hand-made cases of fuzz_cip and
// fuzz_container (the Source Data Field of the CIP, the file header of table 7-1, files, packets)
// and cases without an expected output, built with their input formats. Every expected output is
// written out here as text, derived by hand from 5.3, 6.3.3 and 7.2 and from the coded data sets
// of the Green Book examples worked in gen_encoder_samples.cpp; none of it is computed by the code
// under test. The files that the decoder is given in the cases without an expected output come
// from the literal models (fuzz/literal_headers.hpp, fuzz/literal_encoder.hpp), not from the core.
//
// Usage: ccsds121x0b3_gen_container_samples <sample dir> <inventory file>
// for the repository: ccsds121x0b3/sample ccsds121x0b3/doc/vectors-container.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_cip.hpp"
#include "../fuzz/format_container.hpp"
#include "../fuzz/literal_encoder.hpp"
#include "../fuzz/literal_headers.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

using ccsds121::CipFields;
using ccsds121::Params;
using ccsds121::PreprocessorMode;
using ccsds121::Sense;
using Mode = PreprocessorMode;
using Samples = std::vector<std::int64_t>;
using Bytes = std::vector<std::uint8_t>;

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): n, J and r, as everywhere
Params params_of(std::uint32_t n, std::uint32_t j, std::uint32_t r, Sense sense, Mode mode,
                 bool restricted = false) {
    Params p;
    p.resolution = n;
    p.block_size = j;
    p.reference_interval = r;
    p.sense = sense;
    p.preprocessor = mode;
    p.restricted = restricted;
    return p;
}

/// @param[in] text hexadecimal digits, an even number.
/// @return the bytes.
Bytes from_hex(std::string_view text) {
    std::string digits;
    std::ranges::copy_if(text, std::back_inserter(digits), [](char c) { return c != ' '; });
    Bytes out;
    for (std::size_t i = 0; i + 1U < digits.size(); i += 2U) {
        out.push_back(static_cast<std::uint8_t>(std::stoi(digits.substr(i, 2U), nullptr, 16)));
    }
    return out;
}

/// @param[in] bits a string of '0' and '1'.
/// @return the bytes that hold them, the last one padded with zeros.
Bytes from_bits(const std::string &bits) {
    Bytes out((bits.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (bits[i] == '1') {
            out[i / 8U] = static_cast<std::uint8_t>(out[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return out;
}

/// @param[in] count how many.
/// @param[in] value the sample.
/// @return count samples of one value.
Samples repeated(std::size_t count, std::int64_t value) {
    Samples x(count, value);
    return x;
}

/// @param[in] a samples.
/// @param[in] b samples.
/// @return a then b.
Samples joined(Samples a, const Samples &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// ---- fuzz_cip ---------------------------------------------------------------------------------

/// The fields of the first worked example: n = 8, J = 16, r = 1, basic set, unsigned samples,
/// unit-delay predictor, one packet of one CDS: no Extended Parameters subfield.
CipFields first_fields() {
    CipFields f;
    f.params = params_of(8, 16, 1, Sense::Unsigned, Mode::UnitDelay);
    f.packet_count = 1;
    f.cds_per_packet = 1;
    return f;
}

/// The fields of the second worked example: every field at its largest, with the Extended
/// Parameters subfield (J = 64, r = 4096, Restricted set).
CipFields second_fields() {
    CipFields f;
    f.params = params_of(16, 64, 4096, Sense::Signed, Mode::Bypass, true);
    f.packet_count = 4096;
    f.cds_per_packet = 4096;
    return f;
}

/// A raw input of fuzz_cip mode 0, which can say a refused value.
Bytes raw_fields(const Params &p, std::uint32_t packets, std::uint8_t technique,
                 std::uint32_t cds) {
    Bytes out;
    inputfmt::spec::append(out, inputfmt::spec::kByte, 0);
    inputfmt::spec::append(out, inputfmt::spec::kByte, 0); // the raw form
    inputfmt::params::append_raw(out, p);
    inputfmt::spec::append(out, inputfmt::spec::kHalf, packets);
    inputfmt::spec::append(out, inputfmt::spec::kByte, technique);
    inputfmt::spec::append(out, inputfmt::spec::kHalf, cds);
    inputfmt::spec::append(out, inputfmt::spec::kByte, 0);
    return out;
}

// The octets are worked out from 6.3.3.2 to 6.3.3.5.5, field by field. The first example:
//   Grouping Data Length  0000 000000000000   (4 reserved bits, 1 packet - 1)       00 00
//   CTI                   00000001            lossless                              01
//   Reference Interval    00000000            (1 - 1) mod 256                       00
//   Preprocessor          00 1 001 00 01 1 00111   header, present, unit delay, mapper,
//                                              J = 16, positive, n - 1 = 7           24 67
//   Entropy Coder         01 01 000000000000  header, n <= 8, l - 1 = 0              50 00
const std::string kFirst = "0000010024675000";
// The second example:
//   Grouping Data Length  0000 111111111111   (4096 packets - 1)                    0f ff
//   CTI                   00000001                                                    01
//   Reference Interval    11111111            (4096 - 1) mod 256 = 255              ff
//   Preprocessor          00 1 000 00 10 0 01111  present, bypass, mapper, J = 32 or 64,
//                                              two's complement, n - 1 = 15          20 8f
//   Entropy Coder         01 10 111111111111  n <= 16, l - 1 = 4095                  6f ff
//   Extended Parameters   11 00 0011 0 1 00 1111  header, reserved, J = 64, reserved,
//                                              Restricted, reserved, (4096 - 1) / 256 = 15
//                                                                                    c3 4f
const std::string kSecond = "0fff01ff208f6fffc34f";

void add_cip_field_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_cip";
    cases.add_worked(harness, "fields", "n = 8, J = 16, r = 1, one packet, l = 1 (8 octets)",
                     inputfmt::cip::serialize_fields(first_fields(), {}), "cip " + kFirst + "\n");
    cases.add_worked(harness, "fields",
                     "every field at its largest, with Extended Parameters (10 octets)",
                     inputfmt::cip::serialize_fields(second_fields(), {}), "cip " + kSecond + "\n");
    cases.add_worked(harness, "fields", "the first example with an ICS of two octets (header 10)",
                     inputfmt::cip::serialize_fields(first_fields(), {0x80, 0x12}),
                     "cip " + kFirst + "8012\n");
    cases.add_worked(harness, "fields", "the second example with an ICS of one octet",
                     inputfmt::cip::serialize_fields(second_fields(), {0xBF}),
                     "cip " + kSecond + "bf\n");
    cases.add_worked(harness, "fields", "an ICS whose header bits are 01 is refused",
                     inputfmt::cip::serialize_fields(first_fields(), {0x40}), "invalid\n");
    // The presence rule of the Extended Parameters subfield (6.3.3.5.1.1): J > 16, r > 256,
    // Restricted.
    const auto presence = [&](const std::string &what, const Params &p, std::size_t octets) {
        CipFields f = first_fields();
        f.params = p;
        cases.add(harness, "presence", what + ": " + std::to_string(octets) + " octets",
                  inputfmt::cip::serialize_fields(f, {}));
    };
    presence("J = 8, r = 256", params_of(8, 8, 256, Sense::Unsigned, Mode::UnitDelay), 8);
    presence("J = 16, r = 257", params_of(8, 16, 257, Sense::Unsigned, Mode::UnitDelay), 10);
    presence("J = 32, r = 1", params_of(8, 32, 1, Sense::Unsigned, Mode::UnitDelay), 10);
    presence("J = 16, Restricted, n = 4",
             params_of(4, 16, 1, Sense::Unsigned, Mode::UnitDelay, true), 10);
    presence("J = 64, r = 4096, n = 32, absent",
             params_of(32, 64, 4096, Sense::Unsigned, Mode::Absent), 10);
    presence("n = 1, J = 8, bypass, signed", params_of(1, 8, 1, Sense::Signed, Mode::Bypass), 8);
    presence("n = 9, J = 16, r = 1", params_of(9, 16, 1, Sense::Unsigned, Mode::UnitDelay), 8);
}

void add_cip_refusal_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_cip";
    // Refused fields.
    const Params unit = params_of(8, 16, 1, Sense::Unsigned, Mode::UnitDelay);
    cases.add_worked(harness, "refused", "0 packets", raw_fields(unit, 0, 1, 1), "invalid\n");
    cases.add_worked(harness, "refused", "4097 packets", raw_fields(unit, 4097, 1, 1), "invalid\n");
    cases.add_worked(harness, "refused", "technique 2", raw_fields(unit, 1, 2, 1), "invalid\n");
    cases.add_worked(harness, "refused", "l = 0", raw_fields(unit, 1, 1, 0), "invalid\n");
    cases.add_worked(harness, "refused", "l = 4097", raw_fields(unit, 1, 1, 4097), "invalid\n");
    cases.add_worked(harness, "refused", "n = 0",
                     raw_fields(params_of(0, 16, 1, Sense::Unsigned, Mode::UnitDelay), 1, 1, 1),
                     "invalid\n");
    cases.add_worked(harness, "refused", "an absent preprocessor with the two's complement sense",
                     raw_fields(params_of(8, 16, 1, Sense::Signed, Mode::Absent), 1, 1, 1),
                     "invalid\n");
    cases.add(harness, "no-compression", "technique 0, the group is not compressed",
              raw_fields(unit, 1, 0, 1));
}

void add_cip_octet_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_cip";
    // Octets to decode (mode 1).
    const auto bytes = [&](const std::string &folder, const std::string &what,
                           const std::string &hex, const std::string &text) {
        cases.add_worked(harness, folder, what, inputfmt::cip::serialize_bytes(from_hex(hex)),
                         text);
    };
    const std::string first_line =
        "packets=1 technique=1 n=8 J=16 r=1 set=basic sense=unsigned preprocessor=unit-delay l=1";
    bytes("octets", "the first example", kFirst, first_line + " ics=0\n");
    bytes(
        "octets", "the second example", kSecond,
        "packets=4096 technique=1 n=16 J=64 r=4096 set=restricted sense=signed preprocessor=bypass "
        "l=4096 ics=0\n");
    bytes("octets", "the first example and an ICS", kFirst + "8012", first_line + " ics=2\n");
    bytes("octets", "the second example and an ICS", kSecond + "80",
          "packets=4096 technique=1 n=16 J=64 r=4096 set=restricted sense=signed "
          "preprocessor=bypass l=4096 ics=1\n");
    // The predictor and mapper codes are ignored when the preprocessor is absent (6.3.3.5.2.2 b,
    // c).
    bytes("octets", "an absent preprocessor with a unit delay code: ignored", "0000010004675000",
          "packets=1 technique=1 n=8 J=16 r=1 set=basic sense=unsigned preprocessor=absent l=1 "
          "ics=0\n");
    bytes("refused", "7 octets", "00000100246750", "truncated\n");
    bytes("refused", "9 octets: the Extended Parameters subfield is cut", "0000010024675000c3",
          "truncated\n");
    bytes("refused", "a reserved bit of the Grouping Data Length", "1000010024675000", "invalid\n");
    bytes("refused", "CTI 2", "0000020024675000", "invalid\n");
    bytes("refused", "an application-specific predictor", "00000100 3c675000", "unsupported\n");
    bytes("refused", "an application-specific mapper", "0000010027675000", "unsupported\n");
    bytes("refused", "a reserved predictor code", "0000010028675000", "invalid\n");
    bytes("refused", "an application-specific block size", "00000100 24e75000", "unsupported\n");
    bytes("refused", "J = 32 or 64 without the Extended Parameters subfield", "00000100 24a75000",
          "invalid\n");
    bytes("refused", "the data resolution range does not match n", "0000010024676000", "invalid\n");
    bytes("refused", "the Extended Parameters subfield where none is allowed", kFirst + "c100",
          "invalid\n");
    bytes("refused", "an absent preprocessor with the two's complement sense", "0000010004475000",
          "invalid\n");
    bytes("refused", "the two block sizes disagree",
          "0000010024675000"
          "c300",
          "invalid\n");
    bytes("refused", "a reserved bit of the Extended Parameters subfield",
          kSecond.substr(0, 16) + "d34f", "invalid\n");
    bytes("refused", "the Preprocessor subfield has the header 01", "0000010064675000", "invalid\n");
    bytes("refused", "the Entropy Coder subfield has the header 10", "0000010024679000", "invalid\n");
    bytes("refused", "a reserved block size code in the Extended Parameters subfield",
          kSecond.substr(0, 16) + "c44f", "invalid\n");
    bytes("refused", "the reserved bit between the block size and the flag is one",
          kSecond.substr(0, 16) + "c3cf", "invalid\n");
    bytes("refused", "a reserved bit before the reference interval extension is one",
          kSecond.substr(0, 16) + "c36f", "invalid\n");
    bytes("refused", "a Preprocessor header after the Entropy Coder subfield", kFirst + "0000",
          "invalid\n");
    bytes("refused", "an application-specific block size in the Extended Parameters subfield",
          kSecond.substr(0, 16) + "cf4f", "unsupported\n");
}

void add_cip_cases(gen121::Cases &cases) {
    add_cip_field_cases(cases);
    add_cip_refusal_cases(cases);
    add_cip_octet_cases(cases);
}

// ---- fuzz_container ---------------------------------------------------------------------------

/// The input of fuzz_container for one of the three modes.
Bytes container(std::uint8_t mode, std::uint32_t word, std::uint32_t cds, const Params &p,
                const Samples &x) {
    return inputfmt::container::serialize(mode, word, cds, p, x);
}

/// A small deterministic walk of n-bit samples.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): how many samples and the seed
Samples walk(const Params &p, std::size_t count, std::uint64_t seed) {
    const std::int64_t low = inputfmt::encoder::minimum(p);
    const std::int64_t size = inputfmt::encoder::range(p);
    Samples x;
    std::int64_t at = size / 2;
    for (std::size_t i = 0; i < count; ++i) {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        const auto step = static_cast<std::int64_t>((seed >> 33U) % 9U) - 4;
        const bool jump = ((seed >> 20U) % 40U) == 0U;
        at = jump ? static_cast<std::int64_t>((seed >> 40U) % static_cast<std::uint64_t>(size))
                  : ((at + step) % size + size) % size;
        x.push_back(low + at);
    }
    return x;
}

/// A file made by the literal models, as the decoder is given it.
Bytes literal_file(const Params &p, std::uint32_t word, const Samples &x) {
    ccsds121::FileHeader header;
    header.params = p;
    header.word_size = word;
    header.sample_count = x.size();
    std::string bits = literal121::file_header(header);
    for (const literal121::Cds &cds : literal121::encode(p, literal121::pad(p, x))) {
        bits += cds.bits;
    }
    Bytes out = from_bits(bits);
    while (out.size() % word != 0U) {
        out.push_back(0U);
    }
    return out;
}

// The header of the first worked file (see add_file_cases), as the octets that it is.
const std::string kHeader = "092007000000000000000007";

void add_file_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_container";
    const Params unit8 = params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay);
    // The file header of table 7-1, row by row, for n = 8, J = 8, r = 1, the basic set, unsigned
    // samples, the unit-delay predictor, B = 1 and N = 8 (the bits per field in brackets):
    //   reserved [1] 0, B - 1 [3] 000, preprocessor status [1] 1, predictor [3] 001, mapper [2] 00,
    //   data sense [1] 1                                           0000 1001  0010 0000 (with the
    //   next) reserved [8] 00000000                                      (bits 11 to 18) n - 1 [5]
    //   00111, reserved [1] 0, block size [2] 00, restricted [1] 0, r - 1 [12] 0...0 reserved [8]
    //   00000000, N - 1 [48] 0...0 111
    // The octets: 09 20 07 00 00 00 00 00 00 00 00 07.
    // One block: the reference sample 5, the block is all zeros, the run is of one block and ends
    // with the input: ID 0000 (zero-block, n <= 8), the reference sample 00000101, the codeword
    // of a run of one block, 1: 13 bits, 0000000001011 and three zero fill bits: octets 00 58.
    cases.add_worked(harness, "file", "8 samples of 5: 12 + 2 octets, B = 1",
                     container(inputfmt::container::kFile, 1, 1, unit8, repeated(8, 5)),
                     "file " + kHeader + "0058\n");
    // B = 8 changes the first octet (B - 1 = 111: 0 111 1 001 = 79) and the file ends with fill up
    // to a multiple of 8 octets of the whole file: 109 bits are 14 octets, the file has 16.
    cases.add_worked(harness, "file", "the same with B = 8: 109 bits, the file is 16 octets",
                     container(inputfmt::container::kFile, 8, 1, unit8, repeated(8, 5)),
                     "file 792007000000000000000007"
                     "00580000\n");
    cases.add_worked(harness, "file", "3 samples of 5, padded with 5: N - 1 = 2",
                     container(inputfmt::container::kFile, 1, 1, unit8, repeated(3, 5)),
                     "file 092007000000000000000002"
                     "0058\n");
    // B = 5: B - 1 = 100, first octet 0 100 1 001 = 49; 14 octets are padded to 15.
    cases.add_worked(harness, "file", "B = 5: 14 octets are padded to 15",
                     container(inputfmt::container::kFile, 5, 1, unit8, repeated(8, 5)),
                     "file 492007000000000000000007"
                     "0058"
                     "00\n");
    cases.add_worked(harness, "refused", "N = 0: the header holds N - 1",
                     container(inputfmt::container::kFile, 1, 1, unit8, {}), "invalid\n");
    cases.add_worked(harness, "refused", "B = 0",
                     container(inputfmt::container::kFile, 0, 1, unit8, repeated(8, 5)),
                     "invalid\n");
    cases.add_worked(harness, "refused", "B = 9",
                     container(inputfmt::container::kFile, 9, 1, unit8, repeated(8, 5)),
                     "invalid\n");
}

void add_decode_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_container";
    // Files to decode (mode 1), worked out from table 7-1 and 7.2.3.
    const auto file = [&](const std::string &folder, const std::string &what,
                          const std::string &hex, const std::string &text) {
        cases.add_worked(harness, folder, what, inputfmt::container::serialize_file(from_hex(hex)),
                         text);
    };
    const std::string line_unit =
        "header n=8 J=8 r=1 set=basic sense=unsigned preprocessor=unit-delay B=1 N=8\n";
    file("decode", "the first file", kHeader + "0058", line_unit + "ok 14 bytes\n");
    file("decode", "the first file and other octets after it",
         kHeader + "0058"
                   "ff",
         line_unit + "ok 14 bytes\n");
    file("decode", "the file with B = 8",
         "792007000000000000000007"
         "00580000",
         "header n=8 J=8 r=1 set=basic sense=unsigned preprocessor=unit-delay B=8 N=8\n"
         "ok 16 bytes\n");
    file("decode", "the file with B = 1 cut after the header", kHeader, line_unit + "truncated\n");
    // The header of the second worked example: n = 12, J = 32, r = 300, Restricted, signed,
    // bypass, B = 3, N = 1000:
    //   0 010 1 000 = 28, 00 0 00000 = 00, 000 01011 = 0b, 0 10 1 0001 = 51 (r - 1 = 299 = 0x12b),
    //   2b, 00, then N - 1 = 999 = 0x3e7 in 48 bits.
    file("decode", "n = 12, J = 32, r = 300, Restricted, signed, bypass, B = 3, N = 1000, no data",
         "28000b512b000000000003e7",
         "header n=12 J=32 r=300 set=restricted sense=signed preprocessor=bypass B=3 "
         "N=1000\ntruncated\n");
    file("decode", "the last bit of the fill is one (the first fill bit of the body)",
         "792007000000000000000007"
         "005c0000",
         "header n=8 J=8 r=1 set=basic sense=unsigned preprocessor=unit-delay B=8 N=8\ninvalid\n");
    file("refused", "11 octets", "0920070000000000000000", "truncated\n");
    file("refused", "the first reserved bit is one",
         "892007000000000000000007"
         "0058",
         "invalid\n");
    file("refused", "the second reserved field is not zero",
         "092807000000000000000007"
         "0058",
         "invalid\n");
    file("refused", "the reserved bit before the block size is one",
         "092007800000000000000007"
         "0058",
         "invalid\n");
    file("refused", "the last reserved field is not zero",
         "092007000001000000000007"
         "0058",
         "invalid\n");
    file("refused", "an application-specific predictor",
         "0f2007000000000000000007"
         "0058",
         "unsupported\n");
    file("refused", "an absent preprocessor with a mapper code", "006007000000000000000007" "0058",
         "invalid\n");
    file("refused", "a reserved mapper code",
         "096007000000000000000007"
         "0058",
         "invalid\n");
    file("refused", "an absent preprocessor with the unit-delay code",
         "012007000000000000000007"
         "0058",
         "invalid\n");
    file("refused", "an absent preprocessor with the two's complement sense",
         "000007000000000000000007"
         "0058",
         "invalid\n");
}

void add_packet_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_container";
    const Params unit8 = params_of(8, 8, 1, Sense::Unsigned, Mode::UnitDelay);
    // Packets (mode 2), worked out from 5.3 and the coded data sets of the file example.
    //   r = 2, 8 samples of 5 then 8 samples of 9, one CDS per packet. The first packet has the
    //   first block, all zeros after the reference sample 5; the next block is not all zeros (the
    //   delta of 9 after 5 is 8), so it does not join the run, which is the only CDS of the packet
    //   and is coded with its count (1, codeword 1) and not with ROS: 0000 00000101 1, octets
    //   00 58. The second packet starts with a reference sample, 9: 0000 00001001 1, octets 00 98.
    const Params unit2 = params_of(8, 8, 2, Sense::Unsigned, Mode::UnitDelay);
    const Samples fives_nines = joined(repeated(8, 5), repeated(8, 9));
    cases.add_worked(harness, "packets",
                     "l = 1: one packet for each block, each with a reference sample",
                     container(inputfmt::container::kPackets, 1, 1, unit2, fives_nines),
                     "packet 8 0058\npacket 8 0098\n");
    // l = 2: the same two blocks in one packet. The second CDS is the block 9 x 8 after 5: the
    // deltas are 8, 0 x 7. FS (k = 0): ID 001, FS(8) = 000000001, seven 1: 19 bits; the others cost
    // more (k = 1: 3 + 5 + 7 + 8 = 23; second extension: 4 + 37 + 3 = 44; no compression 67).
    // 0000000001011 0010000000011111111 = 32 bits = 00 59 00 ff.
    cases.add_worked(harness, "packets", "l = 2: both blocks in one packet",
                     container(inputfmt::container::kPackets, 1, 2, unit2, fives_nines),
                     "packet 16 005900ff\n");
    // Six blocks of 5 and a block of 6: the run of six blocks is cut by the end of the packet, and
    // is written with its count, six zeros and a one (0000001), not as ROS. 0000 00000101 0000001:
    // 19 bits, octets 00 50 20. The second packet: reference 6, one block, 0000 00000110 1.
    const Params unit_long = params_of(8, 8, 4096, Sense::Unsigned, Mode::UnitDelay);
    cases.add_worked(harness, "packets", "l = 1: a run of six blocks cut by the end of the packet",
                     container(inputfmt::container::kPackets, 1, 1, unit_long,
                               joined(repeated(48, 5), repeated(8, 6))),
                     "packet 48 005020\npacket 8 0068\n");
    // The same cut without reference samples (preprocessor bypass), where the data does not say
    // where the segments end (P-33). Six blocks of zeros and a block of ones. The first packet: ID
    // 0000, FS(6) 0000001, 11 bits, octets 00 20. The second: eight values 1, FS (k = 0; k = 1 is
    // as long, 3.7.4): ID 001, eight times 01, 19 bits, octets 2a aa a0.
    const Params bypass = params_of(8, 8, 4096, Sense::Unsigned, Mode::Bypass);
    cases.add_worked(harness, "packets", "l = 1: a run cut by a packet without reference samples",
                     container(inputfmt::container::kPackets, 1, 1, bypass,
                               joined(repeated(48, 0), repeated(8, 1))),
                     "packet 48 0020\npacket 8 2aaaa0\n");
    Params twelve = unit8;
    twelve.block_size = 12;
    cases.add_worked(harness, "refused", "J = 12, file",
                     inputfmt::container::serialize_raw(inputfmt::container::kFile, 1, 1, twelve),
                     "invalid\n");
    cases.add_worked(harness, "refused", "J = 12, packets",
                     inputfmt::container::serialize_raw(inputfmt::container::kPackets, 1, 1, twelve),
                     "invalid\n");
    cases.add_worked(harness, "refused", "l = 0",
                     container(inputfmt::container::kPackets, 1, 0, unit8, repeated(8, 5)),
                     "invalid\n");
    cases.add_worked(harness, "refused", "l = 4097",
                     container(inputfmt::container::kPackets, 1, 4097, unit8, repeated(8, 5)),
                     "invalid\n");
}

void add_synthetic_container_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_container";
    // No expected output: the properties of the harness.
    std::uint64_t seed = 77U;
    struct Row {
        std::uint32_t n, j, r;
        Sense sense;
        Mode mode;
        bool restricted;
        std::size_t count;
        std::uint32_t word;
        std::uint32_t cds;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows in the order of the struct
    const std::vector<Row> rows{
        {8, 16, 4, Sense::Unsigned, Mode::UnitDelay, false, 300, 1, 3},
        {1, 8, 3, Sense::Unsigned, Mode::UnitDelay, false, 200, 2, 1},
        {2, 8, 1, Sense::Unsigned, Mode::Absent, true, 100, 3, 5},
        {4, 32, 2, Sense::Signed, Mode::Bypass, true, 500, 4, 2},
        {12, 64, 300, Sense::Signed, Mode::UnitDelay, false, 700, 5, 4},
        {16, 8, 70, Sense::Unsigned, Mode::UnitDelay, true, 400, 6, 8},
        {24, 16, 1, Sense::Signed, Mode::UnitDelay, false, 150, 7, 1},
        {32, 8, 2, Sense::Signed, Mode::UnitDelay, false, 120, 8, 2},
        {32, 64, 4096, Sense::Unsigned, Mode::Bypass, false, 200, 1, 4096},
        {7, 16, 64, Sense::Unsigned, Mode::UnitDelay, false, 1, 2, 1},
        {5, 8, 5, Sense::Unsigned, Mode::UnitDelay, false, 2000, 3, 7},
    };
    // NOLINTEND(modernize-use-designated-initializers)
    for (const Row &row : rows) {
        const Params p = params_of(row.n, row.j, row.r, row.sense, row.mode, row.restricted);
        const Samples x = walk(p, row.count, seed++);
        const std::string what = "n = " + gen::num(row.n) + ", J = " + gen::num(row.j) +
                                 ", r = " + gen::num(row.r) + ", " + gen::num(row.count) +
                                 " samples, B = " + gen::num(row.word) +
                                 ", l = " + gen::num(row.cds);
        cases.add(harness, "synthetic", what + ", file",
                  container(inputfmt::container::kFile, row.word, row.cds, p, x));
        cases.add(harness, "synthetic", what + ", packets",
                  container(inputfmt::container::kPackets, row.word, row.cds, p, x));
        cases.add(harness, "synthetic", what + ", the file of the literal models, to decode",
                  inputfmt::container::serialize_file(literal_file(p, row.word, x)));
    }
}

/// Files whose runs of all-zeros blocks are not those that 3.5.3 allows (mode 1, decode first).
void add_zero_run_refusals(gen121::Cases &cases) {
    const std::string harness = "fuzz_container";
    const auto file = [&](const std::string &folder, const std::string &what,
                          const std::string &hex, const std::string &text) {
        cases.add_worked(harness, folder, what, inputfmt::container::serialize_file(from_hex(hex)),
                         text);
    };
    const std::string line_unit =
        "header n=8 J=8 r=1 set=basic sense=unsigned preprocessor=unit-delay B=1 N=8\n";
    // Zero-block runs that 3.5 does not allow. The first CDS: ID 0000, the reference sample 5,
    // then the FS codeword of the run. A run of two blocks (codeword 01) in a file of one block:
    // 0000 00000101 01, octets 00 54.
    file("refused", "a zero-block run longer than the input", kHeader + "0054",
         line_unit + "invalid\n");
    // r = 2, N = 16: two runs of one block each in one segment (the second CDS is 0000 1), where
    // one codeword for both is due: 0000 00000101 1 0000 1, octets 00 58 40.
    file("refused", "a run of all-zeros blocks split in two codewords",
         "09200700010000000000000f"
         "005840",
         "header n=8 J=8 r=2 set=basic sense=unsigned preprocessor=unit-delay B=1 N=16\n"
         "invalid\n");
    // r = 5, N = 40: the run is the whole segment of five blocks and is written with its count
    // (000001), not with ROS: 0000 00000101 000001, octets 00 50 40.
    file("refused", "the count of the whole rest of a segment instead of ROS",
         "092007000400000000000027"
         "005040",
         "header n=8 J=8 r=5 set=basic sense=unsigned preprocessor=unit-delay B=1 N=40\n"
         "invalid\n");
}

void add_zero_run_cases(gen121::Cases &cases) {
    const std::string harness = "fuzz_container";
    // Runs of zero blocks across packets and segments.
    const Params zeros = params_of(8, 8, 200, Sense::Unsigned, Mode::UnitDelay);
    for (const std::uint32_t l : {1U, 2U, 3U}) {
        Samples x = repeated(std::size_t{8} * 70U, 3);
        x = joined(x, repeated(8U, 4));
        x = joined(x, repeated(std::size_t{8} * 5U, 4));
        x = joined(x, repeated(std::size_t{8} * 130U, 9));
        cases.add(harness, "zero-runs", "70 + 1 + 5 + 130 blocks, l = " + gen::num(l),
                  container(inputfmt::container::kPackets, 1, l, zeros, x));
        cases.add(harness, "zero-runs", "the same as a file, B = 2",
                  container(inputfmt::container::kFile, 2, l, zeros, x));
    }
}

void add_container_cases(gen121::Cases &cases) {
    add_file_cases(cases);
    add_decode_cases(cases);
    add_zero_run_refusals(cases);
    add_packet_cases(cases);
    add_synthetic_container_cases(cases);
    add_zero_run_cases(cases);
}

} // namespace

int main(int argc, char **argv) {
    gen121::Cases cases;
    add_cip_cases(cases);
    add_container_cases(cases);
    const gen121::Module module{.title =
                                    "Hand-made vectors of the packaging: CIP, file and packets",
                                .program = "ccsds121x0b3_gen_container_samples",
                                .harnesses = {"fuzz_cip", "fuzz_container"}};
    return gen121::run_generator_with_expected(module, cases, argc, argv);
}
