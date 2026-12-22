// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the library layer and the tools: the hand-made cases of fuzz_adapters and
// fuzz_tools_roundtrip. Both use the input format of fuzz/format_adapters.hpp: a prefix (layout,
// sample size, byte order, flags) and an input of fuzz/format_cube.hpp (byte 23 as the options of
// the 2D coder). A case has no expected output of its own unless it says so: the oracle is the
// cube coder (and a model of the raw layouts) that the harness compares the library with. The
// case marked as worked by hand has an expected output computed from the standard (see the
// comment), not taken from the code.
//
// Usage: ccsds122x1b1_gen_library_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-library.md
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_adapters.hpp"
#include "gen_expected.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// The cases are tables: rows of plain numbers and text, each one next to what it exercises.
// NOLINTBEGIN(readability-function-size)
namespace {

namespace cube = inputfmt::cube;
namespace ad = inputfmt::adapters;
using cube::CubeInput;

constexpr std::uint32_t kIwt = 1;
constexpr std::uint32_t kPot = 2;
constexpr std::uint32_t kAat = 3;

constexpr unsigned kOptDc = 1U;
constexpr unsigned kOptAc = 2U;
constexpr unsigned kFirstOnly = 4U;
constexpr unsigned kFloat = 16U;

/// Flags of fuzz_adapters.
constexpr unsigned kRawShort = 1U;
constexpr unsigned kRawLong = 2U;
constexpr unsigned kBadSample = 4U;
constexpr unsigned kVolumeShort = 8U;
constexpr unsigned kOutShort = 16U;
constexpr unsigned kCutImage = 32U;
constexpr unsigned kRawOutShort = 64U;
constexpr unsigned kCutToOne = 128U;

/// Flags of fuzz_tools_roundtrip.
constexpr unsigned kUnknownOption = 1U;
constexpr unsigned kNarrow = 2U;
constexpr unsigned kNoBands = 4U;
constexpr unsigned kTwice = 8U;
constexpr unsigned kToolCut = 16U;
constexpr unsigned kExplicitSize = 32U;

/// A small cube of three bands.
CubeInput base() {
    CubeInput in;
    in.width = 17;
    in.lines = 17;
    in.bands = 3;
    in.outputs = 3;
    in.depth = 8;
    in.blocks = 16;
    in.word = 1;
    in.user = 0x5A;
    in.setup = 2;
    in.flags = cube::kIndependent;
    in.seed = 1;
    return in;
}

/// @param[in] in an input of the cube.
/// @param[in] options byte 23.
/// @param[in] layout 0 BSQ, 1 BIP, 2 BIL.
/// @param[in] size_code 0, 1, 2: 1, 2, 4 bytes; 3: not a size.
/// @param[in] big_endian the byte order.
/// @param[in] flags the flags of the harness.
/// @return the bytes of the case.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the fields of the prefix, in its order
std::vector<std::uint8_t> bytes_of(const CubeInput &in, unsigned options, unsigned layout,
                                   unsigned size_code, bool big_endian, unsigned flags) {
    std::vector<std::uint8_t> rest = cube::serialize(in);
    rest[23] = static_cast<std::uint8_t>(options);
    return ad::serialize(
        ad::Prefix{
            .layout = layout, .size_code = size_code, .big_endian = big_endian, .flags = flags},
        rest);
}

/// The common description of a case.
std::string describe(const std::string &what, unsigned layout, unsigned size_code,
                     bool big_endian) {
    static const char *const kLayouts[] = {"BSQ", "BIP", "BIL", "not a layout"};
    static const char *const kSizes[] = {"1 byte", "2 bytes", "4 bytes", "3 bytes"};
    return what + ", " + kLayouts[layout] + ", " + kSizes[size_code] +
           (big_endian ? ", big endian" : ", little endian");
}

void add_worked(gen122x1::Cases &cases) {
    // A constant cube of 17 x 17 x 1 samples of 65 in 8 bits, identity, U = D = 0, W = 1, S' = 16,
    // R = 3 (equation 92), User-Defined Data 0x5A and the Setup Metadata in every collection. The
    // collection header is 9 octets, worked from tables 5-1 and 5-2 (5a 00 01 e0 00 01 00 08 20,
    // see vectors-cube-coder.md). The band is one segment of 9 blocks of the frame that
    // ccsds122x1b1/main/tools_test.cmake works out by hand, 23 octets (the same image, 25 bits
    // for the 2D coder), so the compressed image has 32 octets in one collection.
    CubeInput in = base();
    in.bands = 1;
    in.outputs = 1;
    in.literal = true;
    in.flags = 0;
    in.samples.assign(std::size_t{17} * 17U, 65);
    cases.add_worked("fuzz_adapters", "worked", "identity, constant cube, one band, 17 x 17",
                     bytes_of(in, 0U, 0U, 0U, false, 0U),
                     "layout 0 bytes 1 little transform 0 collections 1 image 32 bytes compared\n");
}

void add_layouts(gen122x1::Cases &cases) {
    for (unsigned layout = 0; layout < 3U; ++layout) {
        for (unsigned size_code = 0; size_code < 3U; ++size_code) {
            const bool big = ((layout + size_code) % 2U) == 1U;
            CubeInput in = base();
            in.depth = 8;
            in.seed = 10U + layout * 3U + size_code;
            cases.add("fuzz_adapters", "layouts",
                      describe("identity, 3 bands of noise", layout, size_code, big),
                      bytes_of(in, 0U, layout, size_code, big, 0U));
        }
    }
    for (const unsigned size_code : {1U, 2U}) {
        CubeInput in = base();
        in.depth = 16;
        in.flags = cube::kIndependent | cube::kSigned | cube::kExtremeSamples;
        cases.add("fuzz_adapters", "layouts",
                  describe("identity, 16-bit signed extremes", 1U, size_code, true),
                  bytes_of(in, 0U, 1U, size_code, true, 0U));
    }
}

void add_transforms(gen122x1::Cases &cases) {
    CubeInput in = base();
    in.transform = kIwt;
    in.depth = 12;
    in.bands = 5;
    in.outputs = 5;
    cases.add("fuzz_adapters", "transforms", describe("IWT of 5 bands, 12 bits", 1U, 1U, true),
              bytes_of(in, 0U, 1U, 1U, true, 0U));
    in = base();
    in.transform = kPot;
    in.depth = 12;
    in.bands = 4;
    in.outputs = 4;
    in.region_height = 4;
    in.flags = cube::kSigned | cube::kStable;
    in.lines = 100;
    cases.add("fuzz_adapters", "transforms",
              describe("POT of 4 bands, signed, stable flips, 100 lines", 2U, 1U, false),
              bytes_of(in, 0U, 2U, 1U, false, 0U));
    in = base();
    in.transform = kAat;
    in.outputs = 2;
    in.region_height = 4;
    in.psi = 3;
    cases.add("fuzz_adapters", "transforms",
              describe("AAT of 3 bands to 2, T-down in 4-byte samples", 0U, 2U, false),
              bytes_of(in, 0U, 0U, 2U, false, 0U));
    cases.add(
        "fuzz_adapters", "transforms",
        describe("the same with 2-byte samples: the decoder refuses the format", 1U, 1U, true),
        bytes_of(in, 0U, 1U, 1U, true, 0U));
    in.share = 8;
    cases.add("fuzz_adapters", "transforms",
              describe("the same, one Q and V for the whole cube", 2U, 2U, true),
              bytes_of(in, 0U, 2U, 2U, true, 0U));
}

void add_coding(gen122x1::Cases &cases) {
    CubeInput in = base();
    in.lines = 100;
    in.depth = 12;
    in.transform = kIwt;
    for (const unsigned options : {kOptDc | kOptAc, kFirstOnly, kFloat}) {
        cases.add("fuzz_adapters", "coding",
                  describe("IWT, 100 lines, options " + gen::num(options), 0U, 1U, false),
                  bytes_of(in, options, 0U, 1U, false, 0U));
    }
    in = base();
    in.lines = 176;
    in.depth = 10;
    in.word = 3;
    in.setup = 1;
    cases.add("fuzz_adapters", "coding",
              describe("identity, 176 lines (three collections), W = 3", 2U, 1U, false),
              bytes_of(in, 0U, 2U, 1U, false, 0U));
    in = base();
    in.depth = 16;
    in.flags = cube::kIndependent | cube::kSigned | cube::kExtremeSamples;
    in.upshift = 5;
    in.downshift = 3;
    cases.add("fuzz_adapters", "coding",
              describe("identity, 16-bit extremes, U = 5, D = 3 (a lossy chain)", 1U, 1U, false),
              bytes_of(in, 0U, 1U, 1U, false, 0U));
}

void add_refusals(gen122x1::Cases &cases) {
    CubeInput in = base();
    in.transform = kIwt;
    in.depth = 12;
    in.lines = 40;
    for (const unsigned flag : {kRawShort, kRawLong, kBadSample, kVolumeShort, kOutShort, kCutImage,
                                kRawOutShort, kCutToOne, 255U}) {
        cases.add("fuzz_adapters", "refusals",
                  describe("IWT, flags " + gen::num(flag), 1U, 1U, true),
                  bytes_of(in, 0U, 1U, 1U, true, flag));
    }
    cases.add("fuzz_adapters", "refusals", describe("a layout that does not exist", 3U, 0U, false),
              bytes_of(in, 0U, 3U, 0U, false, 0U));
    cases.add("fuzz_adapters", "refusals",
              describe("a sample of 3 bytes is not a size", 0U, 3U, false),
              bytes_of(in, 0U, 0U, 3U, false, 0U));
    in.depth = 16;
    cases.add("fuzz_adapters", "refusals",
              describe("16 bits do not fit a sample of 1 byte", 0U, 0U, false),
              bytes_of(in, 0U, 0U, 0U, false, 0U));
    in = base();
    in.upshift = 6;
    cases.add("fuzz_adapters", "refusals", describe("U - D = 6 is not allowed", 0U, 0U, false),
              bytes_of(in, 0U, 0U, 0U, false, 0U));
    in = base();
    in.transform = kPot;
    in.region_height = 4;
    in.flags = cube::kSigned;
    cases.add("fuzz_adapters", "refusals",
              describe("a sample outside the n bits, a signed 8-bit cube", 2U, 0U, false),
              bytes_of(in, 0U, 2U, 0U, false, kBadSample));
    cases.add("fuzz_adapters", "refusals",
              describe("samples above and below the n bits, a signed 8-bit cube", 2U, 1U, false),
              bytes_of(in, 0U, 2U, 1U, false, kBadSample));
}

void add_tools(gen122x1::Cases &cases) {
    const std::vector<std::pair<std::string, CubeInput>> cubes = [] {
        std::vector<std::pair<std::string, CubeInput>> list;
        CubeInput identity = base();
        identity.lines = 40;
        list.emplace_back("identity", identity);
        CubeInput iwt = base();
        iwt.transform = kIwt;
        iwt.depth = 12;
        iwt.bands = 5;
        iwt.outputs = 5;
        iwt.lines = 100;
        iwt.word = 3;
        list.emplace_back("IWT", iwt);
        CubeInput pot = base();
        pot.transform = kPot;
        pot.bands = 4;
        pot.outputs = 4;
        pot.region_height = 8;
        pot.omega = 12;
        pot.flags = cube::kSigned | cube::kStable;
        pot.lines = 100;
        list.emplace_back("POT", pot);
        CubeInput aat = base();
        aat.transform = kAat;
        aat.outputs = 2;
        aat.region_height = 4;
        aat.psi = 2;
        aat.share = 1;
        aat.lines = 100;
        list.emplace_back("AAT", aat);
        return list;
    }();
    unsigned layout = 0;
    for (const auto &[name, in] : cubes) {
        for (const unsigned flags : {0U, kExplicitSize, kToolCut}) {
            cases.add("fuzz_tools_roundtrip", "roundtrip",
                      describe(name + ", flags " + gen::num(flags), layout % 3U, layout % 2U,
                               layout % 2U == 1U),
                      bytes_of(in, 0U, layout % 3U, layout % 2U, layout % 2U == 1U, flags));
            ++layout;
        }
    }
    const CubeInput iwt = cubes[1].second;
    cases.add("fuzz_tools_roundtrip", "roundtrip",
              describe("IWT with the float DWT", 0U, 1U, false),
              bytes_of(iwt, kFloat, 0U, 1U, false, 0U));
    for (const unsigned flag : {kUnknownOption, kNarrow, kNoBands, kTwice, 15U}) {
        cases.add("fuzz_tools_roundtrip", "refusals",
                  describe("IWT, a wrong command line, flags " + gen::num(flag), 1U, 1U, true),
                  bytes_of(iwt, 0U, 1U, 1U, true, flag));
    }
    cases.add("fuzz_tools_roundtrip", "refusals",
              describe("a layout that does not exist on the command line", 3U, 0U, false),
              bytes_of(iwt, 0U, 3U, 0U, false, 0U));
    cases.add("fuzz_tools_roundtrip", "refusals",
              describe("a sample size of 3 bytes on the command line", 0U, 3U, false),
              bytes_of(iwt, 0U, 0U, 3U, false, 0U));
    CubeInput small = iwt;
    small.depth = 16;
    cases.add("fuzz_tools_roundtrip", "refusals",
              describe("16 bits with --sample-bytes 1", 0U, 0U, false),
              bytes_of(small, 0U, 0U, 0U, false, kExplicitSize));
    small.upshift = 6;
    cases.add("fuzz_tools_roundtrip", "refusals",
              describe("U - D = 6 on the command line", 0U, 1U, false),
              bytes_of(small, 0U, 0U, 1U, false, 0U));
}

} // namespace
// NOLINTEND(readability-function-size)

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_worked(cases);
    add_layouts(cases);
    add_transforms(cases);
    add_coding(cases);
    add_refusals(cases);
    add_tools(cases);
    const gen122x1::Module module{.title = "Hand-made cases of the library layer and the tools",
                                  .program = "ccsds122x1b1_gen_library_samples",
                                  .harnesses = {"fuzz_adapters", "fuzz_tools_roundtrip"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
