// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the parameters: the hand-made cases of fuzz_params, built with its input
// format (fuzz/format_params.hpp). Every expected output is written out here as text, derived by
// hand from equations 74 and 91 to 97, the definitions of the block and the segment, and the
// limits of 1.7.2.3, 3.2.1 and 5.2.2.3; none of it is computed by the code under test. The
// worked values are explained next to each case.
//
// Usage: ccsds122x1b1_gen_params_samples <sample dir> <inventory file>
// for the repository: ccsds122x1b1/sample ccsds122x1b1/doc/vectors-params.md
//
// The output is deterministic. Regression folders (cases found by fuzzers) are never touched.
//
// cppcheck stops following all branches here and says so in a note, which --error-exitcode counts
// as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_params.hpp"
#include "gen_expected.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The cases are tables: rows of plain numbers and text, each one next to its hand-worked
// explanation. Naming the fields of every row would bury them.
// NOLINTBEGIN(modernize-use-designated-initializers)
namespace {

using inputfmt::params::Record;

constexpr std::uint32_t kIdentity = 0;
constexpr std::uint32_t kIwt = 1;
constexpr std::uint32_t kPot = 2;
constexpr std::uint32_t kAat = 3;

/// A valid image of 64 x 64 x 8 samples with the IWT: 8 columns of blocks, 8 rows of blocks,
/// segments of 16 blocks, one segment per collection.
Record base() {
    Record r;
    r.width = 64;
    r.height = 64;
    r.bands = 8;
    r.transformed_bands = 8;
    r.depth = 12;
    r.is_signed = false;
    r.upshift = 0;
    r.downshift = 0;
    r.transform = kIwt;
    r.blocks_per_segment = 16;
    r.segments_per_collection = 1;
    r.word_size = 1;
    r.region_height = 8;
    return r;
}

std::vector<std::uint8_t> input(const Record &r) { return inputfmt::params::serialize(r); }

/// The output for valid parameters without regions.
std::string valid_text(const char *blocks, const char *segments, const char *last_blocks,
                       const char *collections, const char *last_segments, const char *rows) {
    return std::string("valid\nblocks_per_band ") + blocks + "\nsegments_per_band " + segments +
           "\nlast_segment_blocks " + last_blocks + "\ncollections " + collections +
           "\nlast_collection_segments " + last_segments + "\ncollection_rows " + rows + "\n";
}

/// The output for valid parameters with regions.
std::string region_text(const std::string &prefix, const char *k, const char *regions,
                        const char *last) {
    return prefix + "regions_per_collection " + k + "\nregion_count " + regions +
           "\nlast_collection_regions " + last + "\n";
}

/// Valid parameters and their derived values, worked by hand.
void add_worked_small(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_params";
    // 64 x 64: 8 x 8 blocks = 64 blocks; S' = 16 gives 4 segments of 16 blocks; R = 1 gives 4
    // collections of one segment; a collection covers 8 R S' / 8 = 16 rows.
    cases.add_worked(harness, "valid", "64 x 64 x 8, IWT, S' = 16, R = 1", input(base()),
                     valid_text("64", "4", "16", "4", "1", "16"));
    // 17 x 17: 3 x 3 = 9 blocks in one segment (the last one has 9); R = 3 is the least that
    // gives (16 R) mod 3 = 0; a collection covers 8 x 3 x 16 / 3 = 128 rows.
    Record small = base();
    small.width = 17;
    small.height = 17;
    small.bands = 1;
    small.transformed_bands = 1;
    small.depth = 1;
    small.transform = kIdentity;
    small.segments_per_collection = 3;
    cases.add_worked(harness, "valid", "the smallest image: 17 x 17 x 1, 1 bit, identity",
                     input(small), valid_text("9", "1", "9", "1", "1", "128"));
    // AVIRIS (G120.3 table A-1 and H-1): 680 x 512, NZ = 224. 85 columns and 64 rows of blocks:
    // 5440 blocks; S' = 128: 42 segments of 128 and one of 64 (5440 = 42 x 128 + 64), 43 in all;
    // R = 85 holds them all in one collection of R' = 43 segments; a collection covers
    // 8 x 85 x 128 / 85 = 1024 rows; F = 32: K = 1024 / 32 = 32, ceil(512 / 32) = 16 regions,
    // K' = ((16 - 1) mod 32) + 1 = 16.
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
        harness, "valid", "AVIRIS 680 x 512 x 224, POT, S' = 128, R = 85, F = 32", input(aviris),
        region_text(valid_text("5440", "43", "64", "1", "43", "1024"), "32", "16", "16"));
}

void add_worked_regions(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_params";
    // 64 x 200: 8 columns, 25 rows of blocks, 200 blocks; S' = 16: 12 segments of 16 and one of 8,
    // 13 segments; R = 2: 6 collections of 2 segments and a last one of 1, 7 in all; a collection
    // covers 8 x 2 x 16 / 8 = 32 rows (the last one, rows 192 to 199, only 8).
    Record regions = base();
    regions.height = 200;
    regions.bands = 3;
    regions.transformed_bands = 3;
    regions.transform = kPot;
    regions.segments_per_collection = 2;
    const std::string geometry = valid_text("200", "13", "8", "7", "1", "32");
    struct Height {
        std::uint32_t f;
        const char *k;
        const char *regions;
        const char *last;
    };
    // K = 32 / F; ceil(200 / F) regions; the last collection starts at row 192, so it holds the
    // regions that start in rows 192 to 199: ceil(8 / F), and 1 for F >= 8.
    for (const Height &h :
         {Height{1, "32", "200", "8"}, Height{2, "16", "100", "4"}, Height{4, "8", "50", "2"},
          Height{8, "4", "25", "1"}, Height{16, "2", "13", "1"}, Height{32, "1", "7", "1"}}) {
        regions.region_height = h.f;
        cases.add_worked(harness, "regions",
                         "64 x 200 x 3, POT, S' = 16, R = 2, F = " + gen::num(h.f), input(regions),
                         region_text(geometry, h.k, h.regions, h.last));
    }
    regions.transform = kAat;
    regions.transformed_bands = 2;
    regions.region_height = 4;
    cases.add_worked(harness, "regions", "the same with the AAT, NTZ = 2, F = 4", input(regions),
                     region_text(geometry, "8", "50", "2"));
}

void add_worked_largest(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_params";
    // The largest parameters: 65536 columns of samples are 8192 columns of blocks; 17 rows are 3
    // rows of blocks: 24576 blocks in one segment (S' = 2^20 is larger); R = 2^16 gives the one
    // collection of R' = 1; 2^20 x 2^16 mod 8192 = 0; a collection covers 8 x 2^36 / 8192 = 2^26
    // rows.
    Record largest = base();
    largest.width = 65536;
    largest.height = 17;
    largest.bands = 65536;
    largest.transformed_bands = 65536;
    largest.depth = 16;
    largest.upshift = 15;
    largest.downshift = 10;
    largest.blocks_per_segment = 1048576;
    largest.segments_per_collection = 65536;
    largest.word_size = 8;
    cases.add_worked(harness, "valid", "the largest width, bands, S', R and W, U = 15, D = 10",
                     input(largest), valid_text("24576", "1", "24576", "1", "1", "67108864"));
    // The largest height: 2^32 - 1 rows are 536870912 rows of blocks (536870911.875); 3 columns:
    // 1610612736 blocks, 100663296 segments of 16 (exact), 33554432 collections of 3 (exact), so
    // the last collection has 3 segments; it covers 8 x 3 x 16 / 3 = 128 rows.
    Record tall = base();
    tall.width = 17;
    tall.bands = 1;
    tall.transformed_bands = 1;
    tall.depth = 1;
    tall.transform = kIdentity;
    tall.segments_per_collection = 3;
    tall.height = 4294967295U;
    cases.add_worked(harness, "valid", "the largest height, 17 x 4294967295 x 1, identity",
                     input(tall),
                     valid_text("1610612736", "100663296", "16", "33554432", "3", "128"));
}

/// Parameters that the standard refuses, one limit at a time.
void add_refusals_ranges(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_params";
    const std::string invalid = "invalid\n";
    const auto refuse = [&](const std::string &description, const Record &r) {
        cases.add_worked(harness, "refusals", description, input(r), invalid);
    };
    Record r = base();
    for (const std::uint32_t width : {0U, 16U, 65537U, 4294967295U}) {
        r = base();
        r.width = width;
        refuse("NX = " + gen::num(width), r);
    }
    for (const std::uint32_t height : {0U, 16U}) {
        r = base();
        r.height = height;
        refuse("NY = " + gen::num(height), r);
    }
    for (const std::uint32_t bands : {0U, 65537U}) {
        r = base();
        r.bands = bands;
        r.transformed_bands = bands;
        refuse("NZ = " + gen::num(bands), r);
    }
    for (const std::uint32_t depth : {0U, 17U, 255U}) {
        r = base();
        r.depth = depth;
        refuse("n = " + gen::num(depth), r);
    }
    r = base();
    r.upshift = 16;
    refuse("U = 16", r);
    r = base();
    r.downshift = 16;
    refuse("D = 16", r);
    r = base();
    r.upshift = 6;
    r.downshift = 0;
    refuse("U - D = 6", r);
    r = base();
    r.upshift = 15;
    r.downshift = 9;
    refuse("U = 15, D = 9 (U - D = 6)", r);
    for (const std::uint32_t transform : {4U, 255U}) {
        r = base();
        r.transform = transform;
        refuse("transform code " + gen::num(transform), r);
    }
    for (const std::uint32_t transform : {kIdentity, kIwt, kPot}) {
        r = base();
        r.transform = transform;
        r.transformed_bands = 7;
        refuse("NTZ = 7 < NZ = 8 with a transform that keeps every band, code " +
                   gen::num(transform),
               r);
    }
    r = base();
    r.transform = kAat;
    r.transformed_bands = 0;
    refuse("AAT with NTZ = 0", r);
    r = base();
    r.transform = kAat;
    r.transformed_bands = 9;
    refuse("AAT with NTZ = 9 > NZ = 8", r);
}

void add_refusals_segments(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_params";
    const std::string invalid = "invalid\n";
    const auto refuse = [&](const std::string &description, const Record &r) {
        cases.add_worked(harness, "refusals", description, input(r), invalid);
    };
    Record r = base();
    for (const std::uint32_t sprime : {0U, 15U, 1048577U}) {
        r = base();
        r.blocks_per_segment = sprime;
        refuse("S' = " + gen::num(sprime), r);
    }
    for (const std::uint32_t segments : {0U, 65537U}) {
        r = base();
        r.segments_per_collection = segments;
        refuse("R = " + gen::num(segments), r);
    }
    for (const std::uint32_t word : {0U, 9U}) {
        r = base();
        r.word_size = word;
        refuse("W = " + gen::num(word), r);
    }
    for (const std::uint32_t f : {0U, 3U, 6U, 64U}) {
        r = base();
        r.transform = kPot;
        r.region_height = f;
        refuse("POT with F = " + gen::num(f), r);
    }
    r = base();
    r.transform = kAat;
    r.region_height = 12;
    refuse("AAT with F = 12", r);
}

void add_refusals_collections(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_params";
    const std::string invalid = "invalid\n";
    const auto refuse = [&](const std::string &description, const Record &r) {
        cases.add_worked(harness, "refusals", description, input(r), invalid);
    };
    Record r = base();
    // Equation 92: 85 columns, S' = 128, R = 84: 10752 mod 85 = 42.
    r = base();
    r.width = 680;
    r.blocks_per_segment = 128;
    r.segments_per_collection = 84;
    refuse("equation 92: (128 x 84) mod 85 = 42", r);
    // The remainders next to zero: 16 x 16 = 256 = 3 x 85 + 1 and 16 x 69 = 1104 = 12 x 85 + 84.
    for (const std::uint32_t segments : {16U, 69U}) {
        r = base();
        r.width = 680;
        r.blocks_per_segment = 16;
        r.segments_per_collection = segments;
        refuse("equation 92: (16 x " + gen::num(segments) +
                   ") mod 85 = " + (segments == 16U ? "1" : "84"),
               r);
    }
    // Equation 93: 16 columns, S' = 16, R = 3: a collection covers 8 x 48 / 16 = 24 rows, which F =
    // 16 and F = 32 do not divide (24 mod 16 = 8, 24 mod 32 = 24).
    for (const std::uint32_t f : {16U, 32U}) {
        r = base();
        r.width = 128;
        r.segments_per_collection = 3;
        r.transform = kPot;
        r.region_height = f;
        refuse("equation 93: F = " + gen::num(f) + " with a collection of 24 rows", r);
    }
    // Equation 93: 8 columns, S' = 16, R = 1: a collection covers 16 rows, so F = 32 does not fit.
    r = base();
    r.transform = kPot;
    r.region_height = 32;
    refuse("equation 93: F = 32 with a collection of 16 rows", r);
    // 16 columns, S' = 16, R = 1: a collection covers 8 rows, F = 16 does not
    // fit.
    r = base();
    r.width = 128;
    r.transform = kPot;
    r.region_height = 16;
    refuse("equation 93: F = 16 with a collection of 8 rows", r);
    r.transform = kAat;
    r.transformed_bands = 8;
    refuse("equation 93: the same with the AAT", r);
}

/// The same parameters that equation 93 refuses, where it does not apply, and other valid cases
/// without a worked output (the harness checks them against the simulation).
void add_valid_without_output(gen122x1::Cases &cases) {
    const std::string harness = "fuzz_params";
    Record r = base();
    r.width = 128; // 16 columns; S' R = 16: a collection covers 8 rows
    r.region_height = 16;
    r.transform = kIdentity;
    cases.add(harness, "valid", "F = 16 is ignored by the identity, a collection of 8 rows",
              input(r));
    r.transform = kIwt;
    cases.add(harness, "valid", "F = 16 is ignored by the IWT, a collection of 8 rows", input(r));
    r.transform = kPot;
    for (const std::uint32_t f : {1U, 2U, 4U, 8U}) {
        r.region_height = f;
        cases.add(harness, "valid", "POT with a collection of 8 rows, F = " + gen::num(f),
                  input(r));
    }
    r = base();
    r.width = 128;
    r.segments_per_collection = 3;
    r.transform = kPot;
    cases.add(harness, "valid", "POT with F = 8 and a collection of 24 rows", input(r));
    r = base();
    for (const std::uint32_t depth : {1U, 8U, 16U}) {
        for (const bool is_signed : {false, true}) {
            r.depth = depth;
            r.is_signed = is_signed;
            cases.add(harness, "valid",
                      "n = " + gen::num(depth) + (is_signed ? ", signed" : ", unsigned"), input(r));
        }
    }
    r = base();
    for (const std::uint32_t u : {5U, 10U, 15U}) {
        r.upshift = u;
        r.downshift = u > 5 ? u - 5 : 0;
        cases.add(harness, "valid",
                  "U = " + gen::num(u) + ", D at the least that U - D <= 5 allows", input(r));
    }
    r = base();
    r.transform = kAat;
    for (const std::uint32_t ntz : {1U, 4U, 8U}) {
        r.transformed_bands = ntz;
        cases.add(harness, "valid", "AAT with NTZ = " + gen::num(ntz) + " of 8", input(r));
    }
    // Structured mode: values reduced to valid ones, from a few seeds.
    for (std::uint32_t seed = 0; seed < 24; ++seed) {
        Record s;
        s.structured = true;
        s.width = seed * 2654435761U;
        s.height = seed * 40503U + 7U;
        s.bands = seed * 977U;
        s.transformed_bands = seed * 131U;
        s.depth = seed;
        s.is_signed = (seed % 2U) == 1U;
        s.upshift = seed * 7U;
        s.downshift = seed * 3U;
        s.transform = seed;
        s.blocks_per_segment = seed * 9973U;
        s.segments_per_collection = seed * 31U;
        s.word_size = seed;
        s.region_height = seed;
        cases.add(harness, "structured", "fields reduced to valid values, seed " + gen::num(seed),
                  input(s));
    }
}

// NOLINTEND(modernize-use-designated-initializers)

} // namespace

int main(int argc, char **argv) {
    gen122x1::Cases cases;
    add_worked_small(cases);
    add_worked_regions(cases);
    add_worked_largest(cases);
    add_refusals_ranges(cases);
    add_refusals_segments(cases);
    add_refusals_collections(cases);
    add_valid_without_output(cases);
    const gen122x1::Module module{.title = "Hand-made vectors of the image parameters",
                                  .program = "ccsds122x1b1_gen_params_samples",
                                  .harnesses = {"fuzz_params"}};
    return gen122x1::run_generator_with_expected(module, cases, argc, argv);
}
