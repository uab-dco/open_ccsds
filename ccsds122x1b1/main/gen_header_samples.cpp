// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the collections: the hand-made cases of fuzz_collection_plan,
// fuzz_collection_header, fuzz_side_pot and fuzz_side_aat, built with their input formats
// (fuzz/format_params.hpp, fuzz/format_header.hpp, fuzz/format_pot_region.hpp). Every expected
// output is written out here as text, derived by hand from tables 5-1 to 5-7 (the bytes of the
// headers, bit by bit, with the means, the pairs E = 2 C + (1 - B) / 2 and the elements converted
// to two's complement by hand) and from equations 74 and 91 to 97 (the collections); none of it is
// computed by the code under test. The worked values are explained next to each case.
//
// Usage: ccsds122x1b1_gen_header_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-header.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_header.hpp"
#include "../fuzz/format_params.hpp"
#include "../fuzz/format_pot_region.hpp"
#include "gen_expected.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The cases are tables: rows of plain numbers and text, each one next to its hand-worked
// explanation. Naming the fields of every row would bury them.
// NOLINTBEGIN(modernize-use-designated-initializers, readability-function-size)
namespace {

namespace hdr = inputfmt::header;
namespace pot = inputfmt::pot;
using inputfmt::params::Record;

constexpr std::uint32_t kIdentity = 0;
constexpr std::uint32_t kIwt = 1;
constexpr std::uint32_t kPot = 2;

// ---------------------------------------------------------------------------------------------
// fuzz_collection_header

/// A header of the Mandatory Metadata alone.
hdr::HeaderInput mandatory_only() {
    hdr::HeaderInput in;
    in.user = 0xA5;
    in.segments = 1;
    in.first = true;
    in.last = true;
    return in;
}

/// A header with every field of the Setup Metadata away from zero.
hdr::HeaderInput full_header() {
    hdr::HeaderInput in;
    in.user = 0;
    in.segments = 65536;
    in.last = true;
    in.setup_present = true;
    in.bands = 65536;
    in.upshift = 3;
    in.downshift = 1;
    in.is_signed = true;
    in.depth = 12;
    in.word = 2;
    in.transform = 3;
    return in;
}

/// A header whose modulo fields are all at their wrap point: n = 16 and W = 8 are written as 0.
hdr::HeaderInput wrapped_header() {
    hdr::HeaderInput in;
    in.user = 0xFF;
    in.segments = 2;
    in.first = true;
    in.setup_present = true;
    in.bands = 1;
    in.depth = 16;
    in.word = 8;
    return in;
}

void add_header(gen122x1::Cases &cases, const std::string &folder, const std::string &description,
                const hdr::HeaderInput &in, const std::string &text) {
    cases.add_worked("fuzz_collection_header", folder, description, hdr::serialize_header(in),
                     text);
}

const char *const kFull = "mandatory user=0 segments=65536 first=0 last=1 setup=1\n"
                          "setup bands=65536 up=3 down=1 signed=1 depth=12 word=2 transform=3\n";

void add_header_worked(gen122x1::Cases &cases) {
    // Table 5-1: User-Defined Data 0xA5, Segments per Band 1 (0x0001), First Collection 1, Last
    // Collection 1, Setup Metadata Flag 0, 5 reserved zeros: bits 110 00000 = 0xC0. 32 bits, a
    // multiple of 8 W for W = 1.
    add_header(cases, "worked", "Mandatory Metadata only, first and last collection, W = 1",
               mandatory_only(),
               "bytes a50001c0\nbits 32\nmandatory user=165 segments=1 first=1 last=1 setup=0\n"
               "read ok\n");
    // R = 65536 is written 0000; flags 0, 1, 1 then 5 zeros: 011 00000 = 0x60. Setup (table 5-2):
    // NTZ 65536 = 0000, U = 3 and D = 1 = 0x31, Sample Type 1 and 3 reserved zeros = 1000, n = 12 =
    // 0xC, W = 2 = 010, 3 reserved zeros, Spectral Transform 3 = 11: 010 000 11 = 0x43. 72 bits,
    // padded to 80 (a multiple of 16) with 8 zeros.
    add_header(cases, "worked", "Mandatory and Setup Metadata, the 2^16 fields, AAT, W = 2",
               full_header(),
               std::string("bytes 000000600000318c4300\nbits 80\n") + kFull + "read ok\n");
    // n = 16 is written 0 and W = 8 is written 0; the Spectral Transform 0; U = D = 0. The user
    // data 0xFF; R = 2; flags 1, 0, 1 and zeros: 101 00000 = 0xA0. 72 bits, padded to 128 (16
    // bytes): 7 padding bytes.
    add_header(cases, "worked", "n = 16 and W = 8 (written as zeros), 56 padding bits",
               wrapped_header(),
               "bytes ff0002a0000100000000000000000000\nbits 128\n"
               "mandatory user=255 segments=2 first=1 last=0 setup=1\n"
               "setup bands=1 up=0 down=0 signed=0 depth=16 word=8 transform=0\nread ok\n");
    // The padding of 5.4.5 for W = 1 to 8 over the 32 bits of a Mandatory Metadata: the next
    // multiple of 8 W bits: 32, 32, 48, 32, 40, 48, 56, 64.
    const unsigned total[8] = {32, 32, 48, 32, 40, 48, 56, 64};
    for (unsigned word = 1; word <= 8; ++word) {
        hdr::HeaderInput in;
        in.user = 1;
        in.word = word;
        cases.add_worked("fuzz_collection_header", "padding",
                         "Mandatory Metadata only, W = " + gen::num(word) + ": " +
                             gen::num(total[word - 1U]) + " bits",
                         hdr::serialize_header(in),
                         "bytes 01000100" + std::string((total[word - 1U] - 32U) / 4U, '0') +
                             "\nbits " + gen::num(total[word - 1U]) +
                             "\nmandatory user=1 segments=1 first=0 last=0 setup=0\nread ok\n");
    }
    // Bits that stand for the side information: 10 zero bits after 32 make 42, 6 of padding (W =
    // 1).
    hdr::HeaderInput filler;
    filler.user = 1;
    filler.filler = 10;
    add_header(cases, "padding", "10 bits of side information, W = 1: 6 padding bits", filler,
               "bytes 010001000000\nbits 48\n"
               "mandatory user=1 segments=1 first=0 last=0 setup=0\nread ok\n");
}

void add_header_changes(gen122x1::Cases &cases) {
    // One bit inverted: bit 27 is the first of the 5 reserved bits of the Mandatory Metadata (in
    // 0xC0 the 0x10 bit), so the part is refused.
    hdr::HeaderInput in = mandatory_only();
    in.flip = 27;
    add_header(cases, "reserved", "a reserved bit of the Mandatory Metadata is set", in,
               "bytes a50001c0\nbits 32\nflip 27\n"
               "mandatory user=165 segments=1 first=1 last=1 setup=0\nread invalid\n");
    // Bit 26 is the Setup Metadata Flag: the reader expects 40 more bits that are not there.
    in.flip = 26;
    add_header(cases, "reserved",
               "the Setup Metadata Flag is set in a header that has no Setup Metadata", in,
               "bytes a50001c0\nbits 32\nflip 26\n"
               "mandatory user=165 segments=1 first=1 last=1 setup=1\n"
               "setup bands=65536 up=0 down=0 signed=0 depth=16 word=8 transform=0\n"
               "read truncated\n");
    // A reserved bit of the Setup Metadata: bit 57 (the 0x40 bit of its fourth byte 0x8C).
    in = full_header();
    in.flip = 57;
    add_header(cases, "reserved", "a reserved bit of the Setup Metadata is set", in,
               std::string("bytes 000000600000318c4300\nbits 80\nflip 57\n") + kFull +
                   "read invalid\n");
    // The second reserved group of the Setup Metadata: bit 67 (the 0x10 bit of its eighth byte).
    in.flip = 67;
    add_header(
        cases, "reserved", "a bit of the second group of reserved bits of the Setup Metadata", in,
        std::string("bytes 000000600000318c4300\nbits 80\nflip 67\n") + kFull + "read invalid\n");
    // The first padding bit.
    in.flip = 72;
    add_header(cases, "reserved", "a padding bit is set", in,
               std::string("bytes 000000600000318c4300\nbits 80\nflip 72\n") + kFull +
                   "read invalid\n");
    // The last padding bit.
    in.flip = 79;
    add_header(cases, "reserved", "the last padding bit is set", in,
               std::string("bytes 000000600000318c4300\nbits 80\nflip 79\n") + kFull +
                   "read invalid\n");
    // U = 3 with its 0x80 bit set is 11, and D = 1: U - D = 10 is not allowed (equation 74).
    in.flip = 48;
    add_header(
        cases, "reserved", "U - D = 10, which the standard does not allow", in,
        "bytes 000000600000318c4300\nbits 80\nflip 48\n"
        "mandatory user=0 segments=65536 first=0 last=1 setup=1\n"
        "setup bands=65536 up=11 down=1 signed=1 depth=12 word=2 transform=3\nread invalid\n");
    // A flip that is allowed: D = 1 becomes 0 (bit 55 is the 0x01 bit of 0x31): U - D = 3, fine.
    in.flip = 55;
    add_header(cases, "changed", "D = 1 becomes 0: still a valid header", in,
               "bytes 000000600000318c4300\nbits 80\nflip 55\n"
               "mandatory user=0 segments=65536 first=0 last=1 setup=1\n"
               "setup bands=65536 up=3 down=0 signed=1 depth=12 word=2 transform=3\nread ok\n");
    // Cuts.
    in = mandatory_only();
    in.cut = 0;
    add_header(cases, "truncated", "no bytes at all", in,
               "bytes a50001c0\nbits 32\ncut 0\n"
               "mandatory user=0 segments=65536 first=0 last=0 setup=0\nread truncated\n");
    in.cut = 3;
    add_header(cases, "truncated", "3 of the 4 bytes of the Mandatory Metadata", in,
               "bytes a50001c0\nbits 32\ncut 3\n"
               "mandatory user=165 segments=1 first=0 last=0 setup=0\nread truncated\n");
    in = full_header();
    in.cut = 5;
    add_header(cases, "truncated", "the Setup Metadata is cut after its first byte", in,
               "bytes 000000600000318c4300\nbits 80\ncut 5\n"
               "mandatory user=0 segments=65536 first=0 last=1 setup=1\n"
               "setup bands=65536 up=0 down=0 signed=0 depth=16 word=8 transform=0\n"
               "read truncated\n");
    in.cut = 9;
    add_header(cases, "truncated", "the padding is cut", in,
               std::string("bytes 000000600000318c4300\nbits 80\ncut 9\n") + kFull +
                   "read truncated\n");
    // The writer refuses a pair U, D that the standard does not allow.
    in = full_header();
    in.upshift = 6;
    in.downshift = 0;
    add_header(cases, "refused", "U = 6, D = 0: U - D above 5", in, "setup refused\n");
    in.upshift = 15;
    in.downshift = 9;
    add_header(cases, "refused", "U = 15, D = 9: U - D = 6", in, "setup refused\n");
    in.downshift = 10;
    add_header(cases, "changed", "U = 15, D = 10: U - D = 5, the largest allowed", in,
               "bytes 000000600000fa8c4300\nbits 80\n"
               "mandatory user=0 segments=65536 first=0 last=1 setup=1\n"
               "setup bands=65536 up=15 down=10 signed=1 depth=12 word=2 transform=3\nread ok\n");
}

void add_header_generated(gen122x1::Cases &cases) {
    // Every combination of the flags, the transforms and the word sizes, with Setup Metadata, and
    // each with a different amount of bits that stand for the side information.
    unsigned count = 0;
    for (unsigned word = 1; word <= 8; ++word) {
        for (unsigned transform = 0; transform < 4; ++transform) {
            for (unsigned flags = 0; flags < 4; ++flags) {
                for (const bool setup : {false, true}) {
                    hdr::HeaderInput in;
                    in.user = static_cast<std::uint8_t>(count * 37U);
                    in.segments = 1U + (count * 4099U) % 65536U;
                    in.first = (flags & 1U) != 0U;
                    in.last = (flags & 2U) != 0U;
                    in.setup_present = setup;
                    in.bands = 1U + (count * 7919U) % 65536U;
                    in.upshift = count % 16U;
                    in.downshift =
                        (count % 16U) > 5U ? (count % 16U) - 5U + (count % 3U) : count % 3U;
                    in.is_signed = (count % 2U) == 0U;
                    in.transform = transform;
                    in.depth = 1U + count % 16U;
                    in.word = word;
                    in.filler = (count * 29U) % 400U;
                    cases.add("fuzz_collection_header", "generated",
                              "W = " + gen::num(word) + ", transform " + gen::num(transform) +
                                  ", " + (setup ? "with" : "without") + " Setup Metadata, flags " +
                                  gen::num(flags) + ", " + gen::num(in.filler) + " filler bits",
                              hdr::serialize_header(in));
                    ++count;
                }
            }
        }
    }
    // The extremes of the modulo fields.
    for (const std::uint32_t value : {1U, 2U, 65535U, 65536U}) {
        hdr::HeaderInput in;
        in.segments = value;
        in.bands = value;
        in.setup_present = true;
        in.depth = value % 16U + 1U;
        cases.add("fuzz_collection_header", "generated", "R = NTZ = " + gen::num(value),
                  hdr::serialize_header(in));
    }
    // Every inverted bit and every cut of a long header are checked by the harness itself.
    hdr::HeaderInput in = full_header();
    in.filler = 399;
    in.word = 7;
    cases.add("fuzz_collection_header", "generated", "399 filler bits, W = 7",
              hdr::serialize_header(in));
}

// ---------------------------------------------------------------------------------------------
// fuzz_collection_plan

/// A valid image of 64 x 64 x 8 samples with the IWT: 8 columns and 8 rows of blocks, segments of
/// 16 blocks, one segment per collection.
Record base() {
    Record r;
    r.width = 64;
    r.height = 64;
    r.bands = 8;
    r.transformed_bands = 8;
    r.depth = 12;
    r.transform = kIwt;
    r.blocks_per_segment = 16;
    r.segments_per_collection = 1;
    r.word_size = 1;
    r.region_height = 8;
    return r;
}

std::vector<std::uint8_t> input(const Record &r) { return inputfmt::params::serialize(r); }

/// One line of the expected output; the arguments are the numbers as text.
std::string line(const std::string &c, const std::string &r, const std::string &first,
                 const std::string &segments_end, const std::string &blocks, bool last,
                 const std::string &regions = "") {
    return "R=" + r + " first=" + (c == "0" ? "1" : "0") + " last=" + (last ? "1" : "0") +
           " collection " + c + " segments [" + first + ", " + segments_end + ") blocks " + blocks +
           regions + "\n";
}

void add_plan_worked(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_collection_plan";
    // 64 x 64: 64 blocks, S' = 16: 4 segments of 16 blocks; R = 1: 4 collections of one segment.
    cases.add_worked(
        harness, "worked", "64 x 64 x 8, IWT, S' = 16, R = 1: four collections", input(base()),
        "valid\n" + line("0", "1", "0", "1", "16", false) + line("1", "1", "1", "2", "16", false) +
            line("2", "1", "2", "3", "16", false) + line("3", "1", "3", "4", "16", true));
    // R = 3 (a collection covers 8 x 3 x 16 / 8 = 48 rows, whole block rows): the 4 segments make a
    // collection of 3 and a last one of R' = 1.
    Record r = base();
    r.segments_per_collection = 3;
    cases.add_worked(
        harness, "worked", "the same image with R = 3: R' = 1 for the last collection", input(r),
        "valid\n" + line("0", "3", "0", "3", "48", false) + line("1", "1", "3", "4", "16", true));
    // R = 4 holds all the segments: one collection that is the first and the last.
    r.segments_per_collection = 4;
    cases.add_worked(harness, "worked", "R = 4: one collection that is the first and the last",
                     input(r), "valid\n" + line("0", "4", "0", "4", "64", true));
    // 17 x 17: 3 x 3 = 9 blocks, one segment with 9 blocks (a shorter segment than S' = 16); R = 3
    // is the least that gives (16 R) mod 3 = 0.
    Record small = base();
    small.width = 17;
    small.height = 17;
    small.bands = 1;
    small.transformed_bands = 1;
    small.depth = 1;
    small.transform = kIdentity;
    small.segments_per_collection = 3;
    cases.add_worked(harness, "worked", "the smallest image: one segment of 9 blocks, R = 3",
                     input(small), "valid\n" + line("0", "1", "0", "1", "9", true));
    // 17 wide, 1 + 2 x 8 rows... 3 columns, 20016 rows = 2502 block rows = 7506 blocks; S' = 16:
    // 469 segments of 16 and one of 2: 470; R = 3 (16 x 3 / 3 integer, R = 1 and 2 are not): 157
    // collections, 156 of three segments (48 blocks) and the last with R' = 470 - 468 = 2 segments
    // of 16 + 2 = 18 blocks. Only the first 10 and the last 10 are printed.
    Record tall = base();
    tall.width = 17;
    tall.height = 20016;
    tall.bands = 1;
    tall.transformed_bands = 1;
    tall.segments_per_collection = 3;
    std::string text = "valid\n";
    for (std::uint64_t c = 0; c < 157; ++c) {
        if (c < 10 || c >= 147) {
            text += c < 156 ? line(gen::num(c), "3", gen::num(3U * c), gen::num((3U * c) + 3U),
                                   "48", false)
                            : line("156", "2", "468", "470", "18", true);
        }
    }
    cases.add_worked(harness, "worked",
                     "17 x 20016 x 1, IWT, S' = 16, R = 3: 157 collections, 20 of them printed",
                     input(tall), text);
}

/// The text of the regions of a collection.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): numbers of a line
std::string regions_text(std::uint64_t first, std::uint64_t count, std::uint64_t first_row,
                         std::uint64_t end_row) {
    return " regions [" + gen::num(first) + ", " + gen::num(first + count) + ") rows [" +
           gen::num(first_row) + ", " + gen::num(end_row) + ")";
}

void add_plan_regions(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_collection_plan";
    // 64 x 200: 8 columns, 25 block rows, 200 blocks; S' = 16: 12 segments of 16 and one of 8 (13);
    // R = 2: 6 collections of 2 segments (32 blocks, 32 rows) and a last one of 1 segment (8
    // blocks, rows 192 to 199). K = 32 / F; the regions are numbered along the image, the region of
    // the row y being y / F; a region is in the collection of its first row (equation 97).
    Record r = base();
    r.height = 200;
    r.bands = 3;
    r.transformed_bands = 3;
    r.transform = kPot;
    r.segments_per_collection = 2;
    for (const unsigned f : {1U, 4U, 8U, 32U}) {
        r.region_height = f;
        const unsigned k = 32U / f;
        std::string text = "valid\n";
        for (std::uint64_t c = 0; c < 6; ++c) {
            text += line(gen::num(c), "2", gen::num(2U * c), gen::num((2U * c) + 2U), "32", false,
                         regions_text(k * c, k, 32U * c, (32U * c) + 32U));
        }
        text += line("6", "1", "12", "13", "8", true,
                     regions_text(192U / f, (8U + f - 1U) / f, 192U, 200U));
        cases.add_worked(harness, "regions",
                         "64 x 200 x 3, POT, S' = 16, R = 2, F = " + gen::num(f), input(r), text);
    }
    // The AVIRIS image (G120.3 tables A-1 and H-1): 680 x 512 x 224, 5440 blocks, S' = 128: 43
    // segments (42 of 128 blocks and one of 64); R = 85: one collection of R' = 43 segments, which
    // covers 8 x 85 x 128 / 85 = 1024 rows; F = 32: 16 regions that cover the 512 rows.
    Record aviris = base();
    aviris.width = 680;
    aviris.height = 512;
    aviris.bands = 224;
    aviris.transformed_bands = 224;
    aviris.depth = 16;
    aviris.is_signed = true;
    aviris.transform = kPot;
    aviris.blocks_per_segment = 128;
    aviris.segments_per_collection = 85;
    aviris.region_height = 32;
    cases.add_worked(
        harness, "regions", "AVIRIS 680 x 512 x 224, POT, S' = 128, R = 85, F = 32", input(aviris),
        "valid\n" + line("0", "43", "0", "43", "5440", true, regions_text(0, 16, 0, 512)));
}

void add_plan_refused(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_collection_plan";
    Record r = base();
    r.width = 16;
    cases.add_worked(harness, "refused", "a width of 16, below the 17 that the standard needs",
                     input(r), "invalid\n");
    // K = 8 R S' / (columns F): 65536 columns of 8 rows... A collection of 65536 rows with F = 1
    // has K = 65536 regions, which the 16 bits of the field cannot hold: width 65536 (8192
    // columns), S' = 2^20, R = 64: 8 x 64 x 2^20 / 8192 = 65536 rows.
    Record many = base();
    many.width = 65536;
    many.height = 20016;
    many.bands = 3;
    many.transformed_bands = 3;
    many.transform = kPot;
    many.blocks_per_segment = 1048576;
    many.segments_per_collection = 64;
    many.region_height = 1;
    cases.add_worked(harness, "refused",
                     "K = 65536 regions per collection: more than the field can count",
                     input(many), "valid\nregions refused\n");
    many.region_height = 2;
    cases.add("fuzz_collection_plan", "refused", "the same with F = 2: K = 32768 is accepted",
              input(many));
}

void add_plan_generated(gen122x1::Cases &cases) {
    std::uint32_t state = 12345;
    const auto next = [&state]() {
        state = (state * 1664525U) + 1013904223U;
        return state;
    };
    // Structured inputs (mode 1): every field is reduced to a value that satisfies the standard.
    for (unsigned i = 0; i < 60; ++i) {
        std::vector<std::uint8_t> bytes(inputfmt::params::kRecordSize, 0);
        std::ranges::generate(bytes,
                              [&next]() { return static_cast<std::uint8_t>(next() >> 24U); });
        bytes[0] = 1;
        bytes[21] = static_cast<std::uint8_t>(i % 4U);
        cases.add("fuzz_collection_plan", "generated",
                  "structured parameters, transform " + gen::num(i % 4U) + ", sample " +
                      gen::num(i),
                  bytes);
    }
}

// ---------------------------------------------------------------------------------------------
// fuzz_side_pot

/// A literal input of the regions of the POT.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
pot::RegionInput pot_input(std::uint32_t bands, unsigned omega, bool stable,
                           unsigned per_collection,
                           const std::vector<std::vector<std::vector<std::int64_t>>> &regions) {
    pot::RegionInput in;
    in.bands = bands;
    in.length = regions[0][0].size();
    in.omega = omega;
    in.stable = stable;
    in.regions = static_cast<unsigned>(regions.size());
    in.per_collection = per_collection;
    in.depth = 8;
    in.literal = true;
    in.given = regions;
    return in;
}

void add_side_pot_worked(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_side_pot";
    // NZ = 2, stable, omega 9, F = 1, regions of the same data as in vectors-pot.md: region 0 has
    // means (25, -13), B = -1, C = 25; region 1 has means (7, -30), B = -1, C = -60, flip 1; the
    // regions 2 and 3 repeat them. Two regions per collection, so two collections of two regions.
    // Table 5-3: K = 2 = 0x0002; F = 1: code 000; omega - 9 = 000; stable 1; reserved 0: 0x02.
    // Per region (8 bit signed means): 25 = 0x19, -13 = 0xF3; E = 2 C + (1 - B) / 2 = 51 =
    // 000110011 (9 bits); then 7 = 0x07, -30 = 0xE2, E = -120 + 1 = -119 = 110001001. Then the
    // flip of the last region, 1. 24 + 16 + 9 + 16 + 9 + 1 = 75 bits, 10 bytes. The second
    // collection is identical: the flips agree with the first.
    const std::vector<std::vector<std::int64_t>> first{{10, 20, 30, 41}, {-5, -10, -15, -20}};
    const std::vector<std::vector<std::int64_t>> second{{3, 6, 9, 12}, {-12, -24, -36, -48}};
    const std::string collection = " regions 2 bits 75\nbytes 00020219f31983f16260\n";
    cases.add_worked(
        harness, "worked", "NZ = 2, stable, four regions in two collections",
        pot::serialize_region(pot_input(2, 9, true, 2, {first, second, first, second})),
        "collection 0" + collection + "collection 1" + collection);
    // The same four regions, one per collection: K = 1; the third piece of each is the flip of its
    // region: 0, 1, 0, 1 (the flips of vectors-pot.md). The means and the pairs are those of the
    // regions alone: 24 + 16 + 9 + 1 = 50 bits, 7 bytes. Region 0: 00 01 02 | 19 f3 | 000110011 |
    // flip 0; region 1: 00 01 02 | 07 e2 | 110001001 | flip 1.
    cases.add_worked(
        harness, "worked", "NZ = 2, stable, one region per collection",
        pot::serialize_region(pot_input(2, 9, true, 1, {first, second, first, second})),
        "collection 0 regions 1 bits 50\nbytes 00010219f31980\n"
        "collection 1 regions 1 bits 50\nbytes 00010207e2c4c0\n"
        "collection 2 regions 1 bits 50\nbytes 00010219f31980\n"
        "collection 3 regions 1 bits 50\nbytes 00010207e2c4c0\n");
}

void add_side_pot_reorder(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_side_pot";
    // NZ = 6 (figure 4-10 with 6 bands), one region, bypass, omega 9: the structure of
    // vectors-pot.md has the operations in execution order (level 1 operations 0, 1, 2, level 2,
    // level 3) with detail outputs R(3), R(4), R(5), R(2), R(1). The pairs of the transform (B, C)
    // in that order are (1, 0), (1, 50), (1, 32), (-1, 59), (1, 127). The side information lists
    // them by the output they produce, R(1) to R(5): (1, 127), (-1, 59), (1, 0), (1, 50), (1, 32),
    // so E = 2 C + (1 - B) / 2 = 254, 119, 0, 100, 64: 011111110, 001110111, 000000000, 001100100,
    // 001000000. The means (10, 4, 0, 21, 0, 8) are 0x0A 0x04 0x00 0x15 0x00 0x08. K = 1, F = 1,
    // bypass: 00 01 00. 24 + 48 + 45 = 117 bits, 15 bytes.
    cases.add_worked(harness, "worked", "NZ = 6: the pairs are ordered by the output they produce",
                     pot::serialize_region(pot_input(6, 9, false, 1,
                                                     {{{10, 12, 9, 11},
                                                       {4, 6, 3, 5},
                                                       {-7, 3, 0, 5},
                                                       {20, 21, 19, 24},
                                                       {1, -1, 2, -2},
                                                       {8, 8, 9, 7}}})),
                     "collection 0 regions 1 bits 117\nbytes 0001000a04001500087f1dc0064200\n");
}

void add_side_pot_generated(gen122x1::Cases &cases) {
    std::uint32_t seed = 3;
    for (const std::uint32_t bands : {1U, 2U, 3U, 5U, 8U, 13U, 40U}) {
        for (const unsigned omega : {9U, 16U}) {
            for (const bool stable : {false, true}) {
                for (const unsigned per_collection : {1U, 2U, 4U}) {
                    pot::RegionInput in;
                    in.bands = bands;
                    in.length = 1U + ((bands * 37U) % 60U);
                    in.omega = omega;
                    in.stable = stable;
                    in.regions = 1U + (seed % 4U);
                    in.per_collection = per_collection;
                    in.depth = 4U + ((seed * 5U) % 20U);
                    in.is_unsigned = (seed % 2U) == 0U;
                    in.independent = (seed % 7U) == 0U;
                    in.seed = seed * 2654435761U;
                    for (std::size_t i = 0; i < static_cast<std::size_t>(in.regions) * bands; ++i) {
                        in.gains.push_back(static_cast<int>((i * 7U + seed) % 5U) - 2);
                    }
                    ++seed;
                    cases.add("fuzz_side_pot", "generated",
                              "NZ = " + gen::num(bands) + ", omega = " + gen::num(omega) +
                                  (stable ? ", stable" : ", bypass") + ", " + gen::num(in.regions) +
                                  " regions, " + gen::num(per_collection) + " per collection",
                              pot::serialize_region(in));
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// fuzz_side_aat

/// @param[in] bands NZ.
/// @param[in] outputs NTZ.
/// @param[in] psi Psi.
/// @param[in] height F.
/// @param[in] regions K.
/// @param[in] repeat the Repeat field.
/// @param[in] vectors V of the first stored region of the first collection.
/// @param[in] matrices Q of the same.
/// @return a literal input with one collection.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the parameters of the standard
hdr::AatSideInput aat_input(std::size_t bands, std::size_t outputs, unsigned psi, unsigned height,
                            unsigned regions, bool repeat, const std::vector<std::int32_t> &vectors,
                            const std::vector<std::int32_t> &matrices) {
    hdr::AatSideInput in;
    in.bands = bands;
    in.outputs = outputs;
    in.psi = psi;
    in.region_height = height;
    in.regions = regions;
    in.repeat = repeat;
    in.literal = true;
    hdr::AatSideInput::Collection collection;
    collection.regions = regions;
    collection.vectors = vectors;
    collection.matrices = matrices;
    in.collections.push_back(collection);
    return in;
}

void add_side_aat_worked(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_side_aat";
    // Table 5-6: K = 1 (0x0001), F = 8 = code 3, Psi = 3: 011 00011 = 0x63, Input Z Size NZ = 2
    // (0x0002), Repeat 0 and 7 reserved zeros (0x00): 6 bytes. Table 5-7 for the one stored region:
    // 3 reserved zeros and the bit depth of V mod 32 (the elements 1 and -2 need 2 bits: 0x02), 3
    // reserved zeros and that of Q (the elements 3 and -4 need 3 bits: 0x03); then V in two's
    // complement, 01 10, and Q, 011 100, raster order: 0110 0111 00, padded with 6 zeros: 0x67
    // 0x00. 48 + 16 + 10 = 74 bits, 10 bytes.
    cases.add_worked(harness, "worked", "NZ = 2, NTZ = 1, one region, minimal bit depths",
                     hdr::serialize_aat_side(aat_input(2, 1, 3, 8, 1, false, {1, -2}, {3, -4})),
                     "collection 0 regions 1 bits 74\nbytes 00016300020002036700\n");
    // Repeat 1 with K = 3: one stored region (the same bytes after the first piece), whose Repeat
    // bit is 0x80 of the sixth byte; K = 3 is 0x0003.
    cases.add_worked(harness, "worked", "the same with Repeat = 1 and K = 3: one region is stored",
                     hdr::serialize_aat_side(aat_input(2, 1, 3, 8, 3, true, {1, -2}, {3, -4})),
                     "collection 0 regions 3 bits 74\nbytes 00036300028002036700\n");
    // Extreme elements: V = (-2^31, 2^31 - 1) needs 32 bits, written 0 (mod 32); Q = (0, 0) needs 1
    // bit, 0x01; K = 1, F = 1 (code 0), Psi 0: 0x00 for the third byte. 48 + 16 + 64 + 2 bits = 130
    // bits, 17 bytes.
    cases.add_worked(harness, "worked", "32-bit elements: the bit depth 32 is written 0",
                     hdr::serialize_aat_side(
                         aat_input(2, 1, 0, 1, 1, false, {-2147483647 - 1, 2147483647}, {0, 0})),
                     "collection 0 regions 1 bits 130\n"
                     "bytes 0001000002000001800000007fffffff00\n");
    // Q = (-2^31, 2^31 - 1) needs 32 bits, written 0; V = (0, 0) needs 1 bit: the prefix is 00 01
    // for V and 00 00 for Q (the bytes 0x01 and 0x00), then 00 for V and 80000000 7fffffff for Q,
    // in 130 bits.
    cases.add_worked(harness, "worked", "32-bit matrix elements: the bit depth 32 is written 0",
                     hdr::serialize_aat_side(
                         aat_input(2, 1, 0, 1, 1, false, {0, 0}, {-2147483647 - 1, 2147483647})),
                     "collection 0 regions 1 bits 130\nbytes 0001000002000100200000001fffffffc0\n");
    // Two collections, Repeat 1: the second has K' = 1 + (K - 1) / 2 = 2 regions for K = 3 in this
    // harness; it stores one region, the same elements again: the same bytes with K = 2.
    hdr::AatSideInput two = aat_input(2, 1, 3, 8, 3, true, {1, -2}, {3, -4});
    two.two_collections = true;
    hdr::AatSideInput::Collection again = two.collections[0];
    again.regions = 2;
    two.collections.push_back(again);
    cases.add_worked(harness, "worked", "two collections, K = 3 then K' = 2, Repeat = 1",
                     hdr::serialize_aat_side(two),
                     "collection 0 regions 3 bits 74\nbytes 00036300028002036700\n"
                     "collection 1 regions 2 bits 74\nbytes 00026300028002036700\n");
}

void add_side_aat_generated(gen122x1::Cases &cases) {
    std::uint8_t state = 29;
    for (const std::uint8_t nz :
         {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{4}, std::uint8_t{23}}) {
        for (const std::uint8_t flags :
             {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{3}, std::uint8_t{4},
              std::uint8_t{5}, std::uint8_t{6}, std::uint8_t{7}}) {
            for (const std::uint8_t psi : {std::uint8_t{0}, std::uint8_t{31}}) {
                std::vector<std::uint8_t> bytes{0,
                                                nz,
                                                static_cast<std::uint8_t>(nz / 2U),
                                                psi,
                                                static_cast<std::uint8_t>(nz % 6U),
                                                static_cast<std::uint8_t>(nz % 4U),
                                                flags};
                for (std::size_t i = 0; i < std::size_t{16} * (1U + nz) * (1U + nz); ++i) {
                    state = static_cast<std::uint8_t>((state * 73U) + 41U);
                    bytes.push_back(state);
                }
                cases.add("fuzz_side_aat", "generated",
                          "NZ = " + gen::num(nz + 1U) + ", Psi = " + gen::num(psi) +
                              ", flags = " + gen::num(flags),
                          bytes);
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// fuzz_pot_decor

void add_decor_generated(gen122x1::Cases &cases) {
    std::uint32_t seed = 101;
    for (std::uint8_t omega = 0; omega < 8; ++omega) {
        for (const std::uint8_t kind : {std::uint8_t{0}, std::uint8_t{1}}) {
            for (const std::uint8_t rho : {std::uint8_t{0}, std::uint8_t{60}, std::uint8_t{128},
                                           std::uint8_t{200}, std::uint8_t{255}}) {
                std::vector<std::uint8_t> bytes{
                    omega, kind, static_cast<std::uint8_t>((seed * 7U) % 11U), rho,
                    static_cast<std::uint8_t>(kind == 0U ? seed % 2U : (seed * 37U) % 256U)};
                for (unsigned i = 0; i < 4; ++i) {
                    bytes.push_back(static_cast<std::uint8_t>(seed >> (8U * i)));
                }
                cases.add("fuzz_pot_decor", "generated",
                          "omega " + gen::num(9U + omega) +
                              (kind == 0U ? ", balanced" : ", unbalanced") + ", correlation byte " +
                              gen::num(rho),
                          bytes);
                seed = (seed * 1664525U) + 1013904223U;
            }
        }
    }
}

} // namespace

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_header_worked(cases);
    add_header_changes(cases);
    add_header_generated(cases);
    add_plan_worked(cases);
    add_plan_regions(cases);
    add_plan_refused(cases);
    add_plan_generated(cases);
    add_side_pot_worked(cases);
    add_side_pot_reorder(cases);
    add_side_pot_generated(cases);
    add_side_aat_worked(cases);
    add_side_aat_generated(cases);
    add_decor_generated(cases);
    const gen122x1::Module module{.title = "Hand-made vectors of the collections and their headers",
                                  .program = "ccsds122x1b1_gen_header_samples",
                                  .harnesses = {"fuzz_collection_header", "fuzz_collection_plan",
                                                "fuzz_side_pot", "fuzz_side_aat",
                                                "fuzz_pot_decor"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
// NOLINTEND(modernize-use-designated-initializers, readability-function-size)
