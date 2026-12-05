// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the segment header: the hand-made cases of fuzz_header, built with its input
// format. The expected outputs are the headers of the six examples of 120.1-G-3 (table 3-2 gives
// the field values, annex A table A-1 the bytes in hexadecimal), written out here as printed;
// other cases are worked out by hand from the layout of tables 4-4 to 4-7. The vectors come from
// the text of the Green Book (a document of CCSDS), not from any implementation. Header bytes
// that the Green Book prints for the Part 1A of the last segment of an example do not exist, so
// that case is worked by hand in the comment next to it.
//
// Table 3-2 gives PixelBitDepth 16 for Example 6, while table 3-1 and the Part 4 bytes of
// table A-1 (88001f4000000000) give 8. The bytes are used.
//
// Usage: ccsds122x0b2_gen_header_samples <sample dir> <inventory file>
// for the repository: ccsds122x0b2/sample ccsds122x0b2/doc/vectors-header.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_header.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace header = inputfmt::header;
using Bytes = std::vector<std::uint8_t>;

const std::string kHarness = "fuzz_header";
constexpr std::uint32_t kTwoPow27 = 134217728U;

/// @param[in] text hexadecimal digits, in pairs.
/// @return the bytes.
Bytes from_hex(const std::string &text) {
    Bytes bytes;
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        bytes.push_back(static_cast<std::uint8_t>(std::stoi(text.substr(i, 2), nullptr, 16)));
    }
    return bytes;
}

Bytes bytes_input(const Bytes &bytes) {
    header::Input in;
    in.kind = header::Kind::Bytes;
    in.bytes = bytes;
    return header::serialize(in);
}

/// One example of 120.1-G-3: the fields of table 3-2 and the bytes of table A-1.
struct Example {
    const char *name;
    header::Fields fields;
    const char *hex;
    const char *fields_text; ///< the line that fuzz_header prints for the bytes
};

// NOLINTBEGIN(bugprone-easily-swappable-parameters): the fields of a header in their order
header::Fields example_fields(bool end, unsigned dc, unsigned ac, std::uint32_t limit, bool dc_stop,
                              unsigned plane, unsigned stage, bool fill, std::uint32_t blocks,
                              bool integer, unsigned depth, std::uint32_t width) {
    header::Fields f;
    f.start = true;
    f.end = end;
    f.part2 = f.part3 = f.part4 = true;
    f.bit_depth_dc = dc;
    f.bit_depth_ac = ac;
    f.limit = limit;
    f.dc_stop = dc_stop;
    f.plane = plane;
    f.stage = stage;
    f.use_fill = fill;
    f.blocks = blocks;
    f.opt_dc = f.opt_ac = true;
    f.integer = integer;
    f.pixel_depth = depth;
    f.width = width;
    f.word_bytes = 1;
    return f;
}
// NOLINTEND(bugprone-easily-swappable-parameters)

} // namespace

// NOLINTNEXTLINE(readability-function-size): a list of hand-made cases
int main(int argc, char **argv) {
    gen122::Cases cases;
    // Table 3-2 (values) and table A-1 (bytes). SegByteLimit 2^27 is the field 0.
    // NOLINTBEGIN(modernize-use-designated-initializers): rows of a table, as printed in the book
    const std::vector<Example> examples = {
        {"Example 1: lossless full frame, 32 x 32, one segment (so Part 1B is present)",
         example_fields(true, 12, 10, kTwoPow27, false, 0, 3, false, 16, true, 8, 32),
         "c018a7"
         "00"
         "0000000060"
         "00010c"
         "8800020000000000",
         "ok 20 start=1 end=1 count=0 dc=12 ac=10 pad=0 p2(limit=134217728 dcstop=0 bps=0 ss=3 "
         "fill=0) "
         "p3(s=16 optdc=1 optac=1) p4(dwt=int signed=0 depth=8 width=32 transpose=0 cwl=1 custom=0 "
         "w=0000000000)"},
        {"Example 2: lossless strip compression of a 1024 x 512 image, S = 128",
         example_fields(false, 4, 4, kTwoPow27, false, 0, 3, false, 128, true, 12, 1024),
         "800847"
         "0000000060"
         "00080c"
         "8c00400000000000",
         "ok 19 start=1 end=0 count=0 dc=4 ac=4 p2(limit=134217728 dcstop=0 bps=0 ss=3 fill=0) "
         "p3(s=128 optdc=1 optac=1) p4(dwt=int signed=0 depth=12 width=1024 transpose=0 cwl=1 "
         "custom=0 w=0000000000)"},
        {"Example 4: fixed-rate lossy strip compression, SegByteLimit 18381, S = 350",
         example_fields(false, 12, 10, 18381, false, 0, 3, false, 350, true, 8, 557),
         "8018a7"
         "0008f9a060"
         "0015ec"
         "880022d000000000",
         "ok 19 start=1 end=0 count=0 dc=12 ac=10 p2(limit=18381 dcstop=0 bps=0 ss=3 fill=0) "
         "p3(s=350 optdc=1 optac=1) p4(dwt=int signed=0 depth=8 width=557 transpose=0 cwl=1 "
         "custom=0 w=0000000000)"},
        {"Example 5: float DWT, 10 bits, SegByteLimit 5718, BitPlaneStop 4, S = 1024",
         example_fields(false, 14, 10, 5718, false, 4, 3, false, 1024, false, 10, 2048),
         "801ca7"
         "0002cac260"
         "00400c"
         "0a00800000000000",
         "ok 19 start=1 end=0 count=0 dc=14 ac=10 p2(limit=5718 dcstop=0 bps=4 ss=3 fill=0) "
         "p3(s=1024 optdc=1 optac=1) p4(dwt=float signed=0 depth=10 width=2048 transpose=0 cwl=1 "
         "custom=0 w=0000000000)"},
        {"Example 6, first segments: fixed rate with fill, SegByteLimit 3000, S = 63",
         example_fields(false, 12, 9, 3000, false, 0, 3, true, 63, true, 8, 500),
         "801897"
         "0001770070"
         "0003fc"
         "88001f4000000000",
         "ok 19 start=1 end=0 count=0 dc=12 ac=9 p2(limit=3000 dcstop=0 bps=0 ss=3 fill=1) "
         "p3(s=63 optdc=1 optac=1) p4(dwt=int signed=0 depth=8 width=500 transpose=0 cwl=1 "
         "custom=0 w=0000000000)"},
    };
    // NOLINTEND(modernize-use-designated-initializers)
    for (const Example &e : examples) {
        header::Input in;
        in.fields = e.fields;
        cases.add_worked(kHarness, "green_book",
                         std::string(e.name) + ": fields to bytes of table A-1",
                         header::serialize(in), std::string(e.hex) + "\n");
        cases.add_worked(kHarness, "green_book",
                         std::string(e.name) + ": bytes of table A-1 to fields",
                         bytes_input(from_hex(e.hex)), std::string(e.fields_text) + "\n");
    }
    // Example 3 varies the quality limits in Part 2 (table A-1, five variants); the rest is fixed:
    // 8018a7, 00040c and 8800200000000000. DCStop 1 is the bit 27, 0000001060; the stage variants
    // have BitPlaneStop 1 (bit 32 set) and StageStop 00, 01, 10 and 11.
    struct Variant {
        const char *name;
        bool dc_stop;
        unsigned stage;
        unsigned plane;
        const char *part2;
    };
    // NOLINTBEGIN(modernize-use-designated-initializers): rows of a table, as printed in the book
    for (const Variant &v : {Variant{"DCStop = 1", true, 3, 0, "0000001060"},
                             Variant{"StageStop 00", false, 0, 1, "0000000080"},
                             Variant{"StageStop 01", false, 1, 1, "00000000a0"},
                             Variant{"StageStop 10", false, 2, 1, "00000000c0"},
                             Variant{"StageStop 11", false, 3, 1, "00000000e0"}}) {
        // NOLINTEND(modernize-use-designated-initializers)
        header::Input in;
        in.fields = example_fields(false, 12, 10, kTwoPow27, v.dc_stop, v.plane, v.stage, false, 64,
                                   true, 8, 512);
        cases.add_worked(kHarness, "green_book",
                         std::string("Example 3, ") + v.name + ": fields to bytes of table A-1",
                         header::serialize(in),
                         std::string("8018a7") + v.part2 + "00040c" + "8800200000000000" + "\n");
    }
    // The last segment of Example 6 (Part 1B holds PadRows 4, the byte 0x80; Part 2 holds the
    // limit 1500 for the last segment, 0000bb8070). The Part 1A is not printed in the book: with
    // StartImgFlag 0, EndImgFlag 1, SegmentCount 62, BitDepthDC 5, BitDepthAC 3 and Part 2 only,
    // its 24 bits are 01 00111110 00101 00011 0 100, that is 4f 8a 34.
    {
        header::Fields f;
        f.end = true;
        f.part2 = true;
        f.count = 62;
        f.bit_depth_dc = 5;
        f.bit_depth_ac = 3;
        f.pad_rows = 4;
        f.limit = 1500;
        f.stage = 3;
        f.use_fill = true;
        header::Input in;
        in.fields = f;
        cases.add_worked(kHarness, "green_book",
                         "Example 6, last segment (made by hand): Part 1B 80 and Part 2 0000bb8070",
                         header::serialize(in),
                         "4f8a34"
                         "80"
                         "0000bb8070\n");
        cases.add_worked(kHarness, "green_book",
                         "Example 6, last segment (made by hand): bytes to fields",
                         bytes_input(from_hex("4f8a34800000bb8070")),
                         "ok 9 start=0 end=1 count=62 dc=5 ac=3 pad=4 p2(limit=1500 dcstop=0 bps=0 "
                         "ss=3 fill=1)\n");
    }

    // Worked by hand: the fields of the Part 4 and the width, depth and word length encodings.
    const std::string example1 = "c018a700"
                                 "0000000060"
                                 "00010c"
                                 "8800020000000000";
    const auto altered = [&example1](std::size_t byte, std::uint8_t xor_mask) {
        Bytes bytes = from_hex(example1);
        bytes[byte] = static_cast<std::uint8_t>(bytes[byte] ^ xor_mask);
        return bytes;
    };
    cases.add_worked(kHarness, "refusals", "Example 1 with the reserved bit 20 of Part 1A set",
                     bytes_input(altered(2, 0x08)), "invalid\n");
    cases.add_worked(kHarness, "refusals", "Example 1 with a reserved bit of Part 1B set",
                     bytes_input(altered(3, 0x01)), "invalid\n");
    cases.add_worked(kHarness, "refusals", "Example 1 with a reserved bit of Part 2 set",
                     bytes_input(altered(8, 0x01)), "invalid\n");
    cases.add_worked(kHarness, "refusals", "Example 1 with a reserved bit of Part 3 set",
                     bytes_input(altered(11, 0x01)), "invalid\n");
    cases.add_worked(kHarness, "refusals", "Example 1 with the reserved bit 1 of Part 4 set",
                     bytes_input(altered(12, 0x40)), "invalid\n");
    cases.add_worked(kHarness, "refusals", "Example 1 with a reserved bit 53 to 63 of Part 4 set",
                     bytes_input(altered(19, 0x01)), "invalid\n");
    cases.add_worked(kHarness, "refusals",
                     "Example 1 with a custom weight set while CustomWtFlag is 0",
                     bytes_input(altered(16, 0x40)), "invalid\n");
    cases.add_worked(kHarness, "refusals",
                     "Example 1 with SegByteLimit 8, below the 10 bytes that Parts 1 and 2 of the "
                     "last segment need",
                     bytes_input(altered(6, 0x01)), "invalid\n");
    // The code word length field is the bits 29 to 31 of Part 4, the low 3 bits of its fourth byte
    // (byte 15 of Example 1): 010 is 16-bit words. SegByteLimit must be a multiple of the word size
    // in bytes (4.2.3.2.1) and leave room for a byte after the header, 20 bytes here: 2^27 is the
    // field 0; the field 11 is 11 bytes (bit 23 of Part 2 for 8, bits 25 and 26 for 2 and 1) and
    // 22 is 16 + 4 + 2 (bit 22 for 16, bit 24 for 4, bit 25 for 2).
    const auto words16 = [&](std::uint8_t limit_byte6, std::uint8_t limit_byte7) {
        Bytes bytes = from_hex(example1);
        bytes[15] = 0x02;
        bytes[6] = static_cast<std::uint8_t>(bytes[6] ^ limit_byte6);
        bytes[7] = static_cast<std::uint8_t>(bytes[7] ^ limit_byte7);
        return bytes;
    };
    cases.add_worked(kHarness, "refusals",
                     "16-bit code words and SegByteLimit 11, which is not a multiple of 2",
                     bytes_input(words16(0x01, 0x60)), "invalid\n");
    cases.add_worked(kHarness, "refusals",
                     "SegByteLimit 12, even but not above the 20 bytes of the header",
                     bytes_input(words16(0x01, 0x80)), "invalid\n");
    cases.add_worked(
        kHarness, "word_length", "16-bit code words and SegByteLimit 22",
        bytes_input(words16(0x02, 0xc0)),
        "ok 20 start=1 end=1 count=0 dc=12 ac=10 pad=0 p2(limit=22 dcstop=0 bps=0 ss=3 fill=0) "
        "p3(s=16 optdc=1 optac=1) p4(dwt=int signed=0 depth=8 width=32 transpose=0 cwl=2 "
        "custom=0 w=0000000000)\n");
    // TransposeImg is the bit 28 of Part 4: the mask 0x08 of byte 15.
    cases.add_worked(
        kHarness, "word_length", "TransposeImg set", bytes_input(altered(15, 0x08)),
        "ok 20 start=1 end=1 count=0 dc=12 ac=10 pad=0 p2(limit=134217728 dcstop=0 bps=0 ss=3 "
        "fill=0) "
        "p3(s=16 optdc=1 optac=1) p4(dwt=int signed=0 depth=8 width=32 transpose=1 cwl=1 "
        "custom=0 w=0000000000)\n");
    cases.add_worked(kHarness, "refusals", "no bytes", bytes_input({}), "truncated\n");
    cases.add_worked(kHarness, "refusals", "Part 1A only, which announces three more parts",
                     bytes_input(from_hex("c018a7")), "truncated\n");
    cases.add_worked(kHarness, "refusals", "Example 1 without its last byte",
                     bytes_input(from_hex("c018a700"
                                          "0000000060"
                                          "00010c"
                                          "88000200000000")),
                     "truncated\n");
    // Part 4 starts after 3 + 1 + 5 + 3 = 12 bytes in Example 1; its first byte is 0x88: integer
    // DWT, depth field 8. The value 0x80 is the field 0 with the flag 0, that is 16 bits; 0xa1 is
    // the flag 1 with the field 1, 17 bits; 0xaa is 26 bits, above the 25 of the integer DWT;
    // 0x2a is the float DWT with 26 bits, which is allowed; 0x2c is 28 bits unsigned float, above
    // 27; 0x3c is 28 bits signed float; 0x3d is 29 bits; 0xa0 is the flag 1 with the field 0, 32.
    const auto with_depth = [&](std::uint8_t first_byte) {
        Bytes bytes = from_hex(example1);
        bytes[12] = first_byte;
        return bytes;
    };
    const std::string tail = " width=32 transpose=0 cwl=1 custom=0 w=0000000000)";
    const std::string head = "ok 20 start=1 end=1 count=0 dc=12 ac=10 pad=0 p2(limit=134217728 "
                             "dcstop=0 bps=0 ss=3 fill=0) "
                             "p3(s=16 optdc=1 optac=1) p4(";
    cases.add_worked(
        kHarness, "depth", "PixelBitDepth field 0 with ExtendedPixelBitDepthFlag 0: 16 bits",
        bytes_input(with_depth(0x80)), head + "dwt=int signed=0 depth=16" + tail + "\n");
    cases.add_worked(kHarness, "depth", "flag 1 and field 1: 17 bits",
                     bytes_input(with_depth(0xa1)),
                     head + "dwt=int signed=0 depth=17" + tail + "\n");
    cases.add_worked(
        kHarness, "depth", "flag 1 and field 9: 25 bits, the largest of the integer DWT",
        bytes_input(with_depth(0xa9)), head + "dwt=int signed=0 depth=25" + tail + "\n");
    cases.add_worked(kHarness, "depth", "flag 1 and field 10: 26 bits, above the integer DWT limit",
                     bytes_input(with_depth(0xaa)), "invalid\n");
    cases.add_worked(kHarness, "depth", "float DWT, flag 1 and field 10: 26 bits",
                     bytes_input(with_depth(0x2a)),
                     head + "dwt=float signed=0 depth=26" + tail + "\n");
    cases.add_worked(kHarness, "depth",
                     "float DWT, flag 1 and field 12, unsigned: 28 bits, above 27",
                     bytes_input(with_depth(0x2c)), "invalid\n");
    cases.add_worked(kHarness, "depth", "float DWT, flag 1 and field 12, signed: 28 bits",
                     bytes_input(with_depth(0x3c)),
                     head + "dwt=float signed=1 depth=28" + tail + "\n");
    cases.add_worked(kHarness, "depth", "float DWT, flag 1 and field 13, signed: 29 bits",
                     bytes_input(with_depth(0x3d)), "invalid\n");
    cases.add_worked(kHarness, "depth", "flag 1 and field 0: 32 bits, above every limit",
                     bytes_input(with_depth(0xa0)), "invalid\n");
    cases.add_worked(kHarness, "depth", "flag 0 and field 9: 9 bits, signed",
                     bytes_input(with_depth(0x99)),
                     head + "dwt=int signed=1 depth=9" + tail + "\n");
    // BitDepthDC modulo 32 (4.2.2.2.4): the field 0 stands for 32.
    {
        // Part 1A of a segment with BitDepthDC 32 (field 00000), BitDepthAC 31 (field 11111), no
        // optional part: 00 00000000 00000 11111 0 000, that is the bits
        // 0000 0000 0000 0001 1111 0000 (BitDepthAC starts at bit 15).
        const Bytes bytes = from_hex("0001f0");
        cases.add_worked(kHarness, "depth",
                         "BitDepthDC 32 (sent as 0) and BitDepthAC 31, Part 1A only",
                         bytes_input(bytes), "ok 3 start=0 end=0 count=0 dc=32 ac=31\n");
        header::Fields f;
        f.bit_depth_dc = 32;
        f.bit_depth_ac = 31;
        header::Input in;
        in.fields = f;
        cases.add_worked(kHarness, "depth", "BitDepthDC 32 and BitDepthAC 31 written",
                         header::serialize(in), "0001f0\n");
    }
    header::Input every;
    every.every = true;
    cases.add_worked(kHarness, "exhaustive", "every field over its range, for every set of parts",
                     header::serialize(every), "all headers consistent\n");
    const gen122::Module module{.title = "Hand-made vectors of the segment header",
                                .program = "ccsds122x0b2_gen_header_samples",
                                .harnesses = {kHarness}};
    return gen122::run_generator_with_expected(module, cases, argc, argv);
}
