// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// The hand-made cases of the harnesses of the library layer (gen_tools_samples.cpp). Tool code:
// the STL is used freely.
#ifndef CCSDS123X0B2_MAIN_GEN_TOOLS_CASES_HPP
#define CCSDS123X0B2_MAIN_GEN_TOOLS_CASES_HPP

#include "../fuzz/format_tools_decode.hpp"
#include "../fuzz/format_tools_header_params.hpp"
#include "../fuzz/format_tools_roundtrip.hpp"
#include "../fuzz/format_tools_streams.hpp"
#include "../fuzz/tools_case.hpp"
#include "../fuzz/tools_support.hpp"
#include "gen_support.hpp"

#include <ccsds123x0b2/ccsds123.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace gen123::tools {

// ---------------------------------------------------------------------------------------------
// fuzz_tools_streams

/// @return operations that write, or read, fields of the given widths.
inline std::vector<std::uint8_t> field_ops(const std::vector<unsigned> &widths,
                                           std::uint8_t pattern) {
    std::vector<std::uint8_t> ops;
    for (const unsigned width : widths) {
        ops.push_back(static_cast<std::uint8_t>(width));
        for (unsigned i = 0; i < 4U; ++i) {
            ops.push_back(static_cast<std::uint8_t>(pattern + 37U * i));
        }
    }
    return ops;
}

inline std::vector<std::uint8_t> counting_bytes(std::size_t size) {
    std::vector<std::uint8_t> bytes(size);
    for (std::size_t i = 0; i < size; ++i) {
        bytes[i] = static_cast<std::uint8_t>(i * 151U + 0x93U);
    }
    return bytes;
}

inline void add_stream_cases(gen::Inventory &inventory) {
    namespace fmt = inputfmt::tools_streams;
    const auto add = [&inventory](const char *folder, const std::string &description,
                                  const fmt::Input &input) {
        inventory.add("fuzz_tools_streams", folder, description, fmt::serialize(input));
    };
    add("boundaries", "nothing: empty operations and stream", fmt::Input{});
    std::vector<unsigned> every;
    for (unsigned width = 0; width <= 32U; ++width) {
        every.push_back(width);
    }
    // 528 bits are 66 bytes
    for (const unsigned capacity : {599U, 66U, 65U, 64U, 8U, 7U, 1U, 0U}) {
        add("sink", "every width 0 to 32 into " + gen::num(capacity) + " bytes",
            {.capacity = static_cast<std::uint16_t>(capacity),
             .ops = field_ops(every, 0xC1),
             .stream = {}});
    }
    add("sink", "two fields of 32 bits: exactly one word",
        {.capacity = 8U, .ops = field_ops({32U, 32U}, 0xFF), .stream = {}});
    for (const std::size_t size : {0U, 1U, 7U, 8U, 9U, 15U, 16U, 17U, 24U, 100U}) {
        // read all of it and past it in steps, with some peeks only
        std::vector<std::uint8_t> ops;
        for (std::size_t i = 0; i < size / 2U + 8U; ++i) {
            ops.push_back(
                static_cast<std::uint8_t>((i % 3U == 0U ? 0x80U : 0U) | ((i * 11U + 1U) % 33U)));
        }
        add("source", "a stream of " + gen::num(size) + " bytes read past both ends",
            {.capacity = 0U, .ops = ops, .stream = counting_bytes(size)});
        add("source", "a stream of " + gen::num(size) + " bytes read 32 bits at a time",
            {.capacity = 0U,
             .ops = std::vector<std::uint8_t>(size / 4U + 2U, 32U),
             .stream = counting_bytes(size)});
        add("source", "a stream of " + gen::num(size) + " bytes read 8 bits at a time",
            {.capacity = 0U,
             .ops = std::vector<std::uint8_t>(size + 2U, 8U),
             .stream = counting_bytes(size)});
    }
}

// ---------------------------------------------------------------------------------------------
// fuzz_tools_roundtrip

namespace rt = inputfmt::tools_roundtrip;

/// A starting point: a 5 x 6 x 4 image of smooth 12-bit samples, lossless, P = 2, reduced mode,
/// wide column-oriented sums, BIL, every table in the header.
inline rt::Input basic(unsigned coder) {
    rt::Input in;
    in.header.coder = static_cast<std::uint8_t>(coder);
    in.header.unary = 10;   // Umax 18
    in.header.counter = 1;  // gamma* 5
    in.header.constant = 3; // K 3
    in.header.block = 1;    // J 16
    in.header.interval = 4095;
    in.header.header_flags = rt::kEveryTableInHeader;
    in.header.user = 0x5A;
    inputfmt::predictor::Header &p = in.predictor.header;
    p.nx = 4;             // 5
    p.ny = 5;             // 6
    p.nz = 3;             // 4
    p.dynamic_range = 10; // D 12
    p.flags = 2U << inputfmt::predictor::kSumShift;
    p.bands = 2;
    p.omega = 10; // 14
    p.register_size = 32;
    p.interval = 2;     // tinc 64
    p.vmin = 5;         // -1
    p.vmax = 4;         // 3
    p.depth = 0;        // M 1
    p.data_pattern = 1; // smooth
    p.seed = 12345;
    return in;
}

inline constexpr std::array<const char *, 3> kCoderNames = {"sample-adaptive", "hybrid",
                                                            "block-adaptive"};

inline void add_roundtrip(gen::Inventory &inventory, const char *folder,
                          const std::string &description, const rt::Input &input) {
    inventory.add("fuzz_tools_roundtrip", folder, description, rt::serialize(input));
}

inline void add_coder_cases(gen::Inventory &inventory) {
    for (unsigned coder = 0; coder < 3U; ++coder) {
        const std::string name = kCoderNames[coder];
        rt::Input in = basic(coder);
        add_roundtrip(inventory, "coders", name + ", lossless, BIL", in);
        in.predictor.header.depth = 3;
        add_roundtrip(inventory, "coders", name + ", lossless, BIP", in);
        in.predictor.header.depth = 1;
        add_roundtrip(inventory, "coders", name + ", lossless, BI with M = 2", in);
        in.predictor.header.flags |= inputfmt::predictor::kSequential;
        add_roundtrip(inventory, "coders", name + ", lossless, BSQ", in);
        in = basic(coder);
        in.predictor.header.nx = 0;
        in.predictor.header.ny = 0;
        in.predictor.header.nz = 0;
        add_roundtrip(inventory, "coders", name + ", one sample", in);
        for (std::uint8_t pattern : {std::uint8_t{2}, std::uint8_t{3}}) {
            in = basic(coder);
            in.predictor.header.data_pattern = pattern;
            in.predictor.header.nx = 15;
            in.predictor.header.ny = 23;
            in.predictor.header.nz = 15;
            add_roundtrip(inventory, "coders",
                          name + (pattern == 2 ? ", random samples" : ", extreme samples"), in);
        }
        in = basic(coder);
        in.predictor.header.data_pattern = 4; // constant: long runs of mapped index zero
        in.predictor.header.nx = 15;
        in.predictor.header.ny = 210;
        add_roundtrip(inventory, "coders", name + ", constant image (low entropy)", in);
        for (unsigned word = 1; word < 8U; ++word) {
            in = basic(coder);
            in.header.word = static_cast<std::uint8_t>(word);
            add_roundtrip(inventory, "word_size",
                          name + ", output word of " + gen::num(word + 1U) + " bytes", in);
        }
        for (const unsigned depth : {2U, 3U, 4U, 8U, 9U, 16U, 17U, 24U, 31U, 32U}) {
            for (const bool is_signed : {false, true}) {
                in = basic(coder);
                in.predictor.header.dynamic_range = static_cast<std::uint8_t>(depth - 2U);
                in.predictor.header.data_pattern = 2;
                if (is_signed) {
                    in.predictor.header.flags |= inputfmt::predictor::kSigned;
                }
                if (depth <= 4U) {
                    in.header.coder_flags = 2; // restricted set, block-adaptive only
                }
                add_roundtrip(inventory, "dynamic_range",
                              name + ", D = " + gen::num(depth) +
                                  (is_signed ? ", signed" : ", unsigned"),
                              in);
            }
        }
    }
    rt::Input in = basic(0);
    in.header.coder_flags = 1;
    add_roundtrip(inventory, "coders", "sample-adaptive, accumulator table in the header", in);
}

inline void add_fidelity_cases(gen::Inventory &inventory) {
    static constexpr std::array<const char *, 4> kMethods = {"lossless", "absolute", "relative",
                                                             "absolute and relative"};
    for (unsigned coder = 0; coder < 3U; ++coder) {
        const std::string name = kCoderNames[coder];
        for (unsigned method = 1; method < 4U; ++method) {
            for (const unsigned dependent : {0U, 3U}) {
                rt::Input in = basic(coder);
                inputfmt::predictor::Header &p = in.predictor.header;
                p.fidelity = static_cast<std::uint8_t>(method | (dependent << 2U));
                p.da = 3;
                p.dr = 6;
                p.absolute = 5;
                p.relative = 20;
                p.band_pattern = 1;
                p.theta = 3;
                p.flags |= inputfmt::predictor::kFullMode;
                const std::string what =
                    name + ", " + kMethods[method] + (dependent != 0U ? ", band-dependent" : "");
                add_roundtrip(inventory, "fidelity", what, in);
                p.flags |= inputfmt::predictor::kPeriodic;
                for (const unsigned u : {0U, 2U}) {
                    p.period = static_cast<std::uint8_t>(u);
                    p.limit_pattern = 1;
                    add_roundtrip(inventory, "periodic", what + ", periodic, u = " + gen::num(u),
                                  in);
                }
                p.limit_pattern = 2;
                p.depth = 3;
                add_roundtrip(inventory, "periodic", what + ", periodic, extreme limits, BIP", in);
            }
        }
    }
}

inline void add_header_option_cases(gen::Inventory &inventory) {
    // every optional table in use: custom initialization, offsets, band-varying damping and
    // offset, accumulator table
    rt::Input all = basic(0);
    all.header.coder_flags = 1;
    inputfmt::predictor::Header &p = all.predictor.header;
    p.flags |= inputfmt::predictor::kCustomInit | inputfmt::predictor::kFullMode;
    p.q = 7;
    p.theta = 4;
    p.fidelity = 1;
    p.da = 3;
    p.absolute = 3;
    p.band_pattern = 1;
    const std::uint16_t present = rt::kOffsetsFlag | rt::kVaryingDamping | rt::kVaryingOffset;
    const std::array<std::pair<std::uint16_t, const char *>, 5> tables = {
        {{rt::kOffsetsInHeader, "weight exponent offset"},
         {rt::kInitInHeader, "weight initialization"},
         {rt::kDampingInHeader, "damping"},
         {rt::kOffsetTableInHeader, "offset"},
         {rt::kAccumulatorInHeader, "accumulator initialization"}}};
    all.header.header_flags = present | rt::kEveryTableInHeader;
    add_roundtrip(inventory, "header", "every optional table in the header", all);
    all.header.header_flags = present;
    add_roundtrip(inventory, "header", "every optional table omitted: all side information", all);
    for (const auto &[bit, name] : tables) {
        all.header.header_flags =
            static_cast<std::uint16_t>(present | (rt::kEveryTableInHeader & ~bit));
        add_roundtrip(inventory, "header", std::string("only the ") + name + " table omitted", all);
    }
    rt::Input in = basic(1);
    in.predictor.header.theta = 4;
    in.header.header_flags = rt::kNoRepresentativeSubpart;
    add_roundtrip(inventory, "header", "Theta = 4 without the Sample Representative subpart", in);
    in.header.header_flags = rt::kOffsetsFlag | rt::kOffsetsInHeader;
    add_roundtrip(inventory, "header", "Theta = 4, fixed damping and offset", in);
    for (const unsigned count : {1U, 2U, 3U, 255U}) {
        in = basic(2);
        in.header.tables = static_cast<std::uint8_t>(count);
        add_roundtrip(inventory, "header",
                      gen::num(count == 255U ? 15U : count) + " supplementary tables", in);
    }
}

inline void add_format_cases(gen::Inventory &inventory) {
    for (unsigned layout = 0; layout < 3U; ++layout) {
        for (const unsigned little : {0U, 4U}) {
            for (unsigned wider = 0; wider < 3U; ++wider) {
                rt::Input in = basic(0);
                in.predictor.header.dynamic_range = 5; // D 7: containers of 1, 2 and 4 bytes
                in.predictor.header.flags |= inputfmt::predictor::kSigned;
                in.header.raw = static_cast<std::uint8_t>(layout | little | (wider << 3U));
                add_roundtrip(inventory, "raw",
                              std::string("layout ") + gen::num(layout) +
                                  (little != 0U ? ", little endian" : ", big endian") +
                                  ", containers of " + gen::num(1U << wider) + " bytes",
                              in);
            }
        }
    }
}

inline void add_extreme_cases(gen::Inventory &inventory) {
    const std::array<std::pair<std::uint8_t, const char *>, 3> sizes = {
        {{rt::kWidest, "NX = 65536"}, {rt::kTallest, "NY = 65536"}, {rt::kDeepest, "NZ = 65536"}}};
    for (const auto &[size, name] : sizes) {
        for (unsigned coder = 0; coder < 3U; ++coder) {
            rt::Input in = basic(coder);
            in.header.size = size;
            in.predictor.header.nx = 0;
            in.predictor.header.ny = 0;
            in.predictor.header.nz = 0;
            add_roundtrip(inventory, "extreme",
                          std::string(name) + ", the others 1, " + kCoderNames[coder], in);
        }
        rt::Input in = basic(1);
        in.header.size = size;
        in.predictor.header.nx = 1;
        in.predictor.header.ny = 1;
        in.predictor.header.nz = 1;
        in.predictor.header.fidelity = 3U | (3U << 2U);
        in.predictor.header.flags |= inputfmt::predictor::kPeriodic;
        in.predictor.header.period = 0;
        in.predictor.header.limit_pattern = 1;
        in.predictor.header.da = 2;
        in.predictor.header.dr = 2;
        in.header.coder = size == rt::kWidest ? std::uint8_t{0} : std::uint8_t{1};
        add_roundtrip(inventory, "extreme",
                      std::string(name) + ", the others 2, periodic limits every frame", in);
    }
}

// ---------------------------------------------------------------------------------------------
// fuzz_tools_decode

/// @return the compressed image of a round-trip case, made by the library.
inline std::vector<std::uint8_t> compressed_of(const rt::Input &input) {
    const testing123::tools::ToolsCase test(input);
    const std::vector<std::uint8_t> raw = test.raw_image(test.predictor().samples());
    const auto sizes = ccsds123::compression_sizes(test.parameters);
    testing123::require(sizes.has_value());
    testing123::tools::Buffers buffers((*sizes).workspace);
    std::vector<std::uint8_t> out(static_cast<std::size_t>((*sizes).compressed_bytes));
    const auto size =
        ccsds123::compress(test.parameters, raw, test.format, buffers.view(), out, test.limits());
    testing123::require(size.has_value());
    out.resize(*size);
    return out;
}

/// A block-adaptive image whose coded data sets all use the no-compression option, which the
/// encoder chooses only for incompressible blocks: the decoder accepts it, and compressing the
/// result gives other bytes. Lossless, 8 x 4 x 1 samples with D = 8, J = 8; every mapped index
/// is 1.
inline std::vector<std::uint8_t> uncompressed_blocks_image() {
    ccsds123::Parameters p;
    p.image.nx = 8;
    p.image.ny = 4;
    p.image.nz = 1;
    p.image.dynamic_range = 8;
    p.encoding.coder = ccsds123::EntropyCoderType::BlockAdaptive;
    p.encoding.block_adaptive.block_size = 8;
    std::vector<std::uint8_t> bytes(64);
    ccsds123::PackerSink sink(bytes);
    ccsds123::write_header(p.image, p.predictor, p.encoding, p.header, sink);
    for (unsigned block = 0; block < 4U; ++block) {
        sink.write_bits(7U, 3U); // the identifier of no compression for 8-bit samples
        for (unsigned i = 0; i < 8U; ++i) {
            sink.write_bits(1U, 8U);
        }
    }
    ccsds123::append_fill_bits(sink, 1U);
    sink.finish();
    bytes.resize(static_cast<std::size_t>(sink.bit_count() / 8U));
    return bytes;
}

inline void add_decode_cases(gen::Inventory &inventory) {
    namespace fmt = inputfmt::tools_decode;
    const auto add = [&inventory](const char *folder, const std::string &description, unsigned raw,
                                  std::uint32_t seed, const std::vector<std::uint8_t> &image) {
        inventory.add(
            "fuzz_tools_decode", folder, description,
            fmt::serialize({.raw = static_cast<std::uint8_t>(raw), .seed = seed, .image = image}));
    };
    add("boundaries", "no bytes", 0, 0, {});
    add("boundaries", "12 zero bytes: a header that ends too early", 0, 0,
        std::vector<std::uint8_t>(12, 0));
    // NX = NY = NZ = 65536 (fields of zero) declares 2^48 samples: beyond the budget
    add("boundaries", "a header that declares 2^48 samples", 0, 0,
        {0, 0, 0, 0, 0, 0, 0, 0x20, 0, 0, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    add("block_options", "block-adaptive image with every block uncompressed", 0, 0,
        uncompressed_blocks_image());
    for (unsigned coder = 0; coder < 3U; ++coder) {
        const std::string name = kCoderNames[coder];
        rt::Input in = basic(coder);
        const std::vector<std::uint8_t> lossless = compressed_of(in);
        add("valid", name + ", lossless", 0, 0, lossless);
        add("valid", name + ", lossless, BIP little endian in 4 bytes", 13, 0, lossless);
        in.predictor.header.fidelity = 3U | (3U << 2U);
        in.predictor.header.flags |= inputfmt::predictor::kPeriodic;
        in.predictor.header.period = 1;
        in.predictor.header.limit_pattern = 1;
        in.predictor.header.da = 3;
        in.predictor.header.dr = 5;
        in.header.word = 3;
        const std::vector<std::uint8_t> near = compressed_of(in);
        add("valid", name + ", periodic limits, word of 4 bytes", 2, 0, near);
        rt::Input omitted = basic(coder);
        omitted.header.coder_flags = 1;
        omitted.header.header_flags = rt::kOffsetsFlag | rt::kVaryingDamping | rt::kVaryingOffset;
        omitted.predictor.header.flags |=
            inputfmt::predictor::kCustomInit | inputfmt::predictor::kFullMode;
        omitted.predictor.header.q = 7;
        omitted.predictor.header.theta = 3;
        omitted.predictor.header.fidelity = 1;
        omitted.predictor.header.da = 2;
        omitted.predictor.header.absolute = 2;
        const std::vector<std::uint8_t> side = compressed_of(omitted);
        add("side_information", name + ", omitted tables given as zeros", 0, 0, side);
        add("side_information", name + ", omitted tables given as random values", 1, 99, side);
        for (const std::size_t cut : {std::size_t{1}, std::size_t{4}, lossless.size() / 2U}) {
            std::vector<std::uint8_t> damaged = lossless;
            damaged.resize(damaged.size() - cut);
            add("damaged", name + ", " + gen::num(cut) + " bytes cut off", 0, 0, damaged);
        }
        std::vector<std::uint8_t> damaged = lossless;
        damaged.push_back(0);
        add("damaged", name + ", one byte appended", 0, 0, damaged);
        for (const std::size_t at : {std::size_t{19}, lossless.size() / 2U, lossless.size() - 1U}) {
            damaged = lossless;
            damaged[at] = static_cast<std::uint8_t>(damaged[at] ^ 0x10U);
            add("damaged", name + ", one bit of byte " + gen::num(at) + " changed", 0, 0, damaged);
        }
        // random data behind a valid header: byte 18 is the end of the header of a basic image
        damaged = near;
        for (std::size_t i = 24; i < damaged.size(); ++i) {
            damaged[i] = static_cast<std::uint8_t>(testing123::hash_of(5U, i, coder, 0U));
        }
        add("damaged", name + ", random body", 0, 0, damaged);
    }
}

// ---------------------------------------------------------------------------------------------
// fuzz_tools_header_params

namespace hp = inputfmt::tools_header_params;

/// A valid case: 2 x 2 x 3, P = 2, full mode, custom initialization, Theta = 2, absolute limits,
/// sample-adaptive coder with an accumulator table, every flag false but the representative
/// subpart, and `tables` valid 8-bit one-dimensional tables.
inline hp::Input header_case(unsigned tables) {
    hp::Input in;
    in.nx = 1;
    in.ny = 1;
    in.nz = 2;
    in.bands = 2;
    in.modes = 1U | 2U | 8U;
    in.theta = 2;
    in.flags = 8; // sample representative subpart
    in.tables = static_cast<std::uint8_t>(tables);
    for (hp::Table &table : in.records) {
        table.structure = 1;
        table.depth = 8;
    }
    return in;
}

inline void add_header_params_cases(gen::Inventory &inventory) {
    const auto add = [&inventory](const char *folder, const std::string &description,
                                  const hp::Input &input) {
        inventory.add("fuzz_tools_header_params", folder, description, hp::serialize(input));
    };
    add("valid", "no table", header_case(0));
    add("valid", "15 tables", header_case(15));
    for (const unsigned count : {16U, 17U}) {
        add("tables", gen::num(count) + " tables", header_case(count));
    }
    const auto table = [&add](const std::string &description, auto change) {
        hp::Input in = header_case(1);
        change(in.records[0]);
        add("tables", description, in);
    };
    table("reserved table type 3", [](hp::Table &t) { t.type = 3; });
    table("reserved purpose 5", [](hp::Table &t) { t.purpose = 5; });
    table("reserved purpose 9", [](hp::Table &t) { t.purpose = 9; });
    table("purpose 16", [](hp::Table &t) { t.purpose = 16; });
    table("purpose 15", [](hp::Table &t) { t.purpose = 15; });
    table("user-defined data 16", [](hp::Table &t) { t.user = 16; });
    table("structure 4", [](hp::Table &t) { t.structure = 4; });
    table("integer depth 0", [](hp::Table &t) { t.depth = 0; });
    table("integer depth 33", [](hp::Table &t) { t.depth = 33; });
    table("integer depth 32, largest element", [](hp::Table &t) {
        t.depth = 32;
        t.element = 0xFFFFFFFFU;
    });
    table("element of 9 bits in a table of 8", [](hp::Table &t) { t.element = 256; });
    table("one element too few", [](hp::Table &t) { t.count = 6; });
    table("one element too many", [](hp::Table &t) { t.count = 7; });
    const auto as_float = [](hp::Table &t, unsigned df, unsigned de, unsigned bias) {
        t.type = 2;
        t.significand = static_cast<std::uint8_t>(df);
        t.exponent = static_cast<std::uint8_t>(de);
        t.bias = static_cast<std::uint8_t>(bias);
    };
    for (const auto &[df, de, bias] : std::vector<std::array<unsigned, 3>>{
             {23, 8, 255}, {1, 2, 3}, {0, 8, 0}, {24, 8, 0}, {10, 1, 0}, {10, 9, 0}, {10, 5, 32}}) {
        table("float table with DF " + gen::num(df) + ", DE " + gen::num(de) + ", bias " +
                  gen::num(bias),
              [&](hp::Table &t) { as_float(t, df, de, bias); });
    }
    for (unsigned structure = 0; structure < 4U; ++structure) {
        table("signed table of structure " + gen::num(structure), [structure](hp::Table &t) {
            t.type = 1;
            t.structure = static_cast<std::uint8_t>(structure);
        });
    }
    // every combination of the flags that the rules couple, on a case where each is possible
    for (unsigned flags = 0; flags < 512U; flags += 1U) {
        // none, each one alone, all of them, and all but the subpart; the subpart alone is the
        // valid case above
        const bool coupled =
            flags != 8U && ((flags & (flags - 1U)) == 0U || flags == 511U || flags == (511U & ~8U));
        if (coupled) {
            hp::Input in = header_case(0);
            in.flags = static_cast<std::uint16_t>(flags);
            add("flags", "flags " + gen::num(flags), in);
        }
    }
    for (const auto &[flags, what] : std::vector<std::pair<unsigned, const char *>>{
             {8U | 2U, "offset table without the offset flag"},
             {8U | 32U, "damping table without band-varying damping"},
             {8U | 128U, "offset table without band-varying offset"}}) {
        hp::Input in = header_case(0);
        in.flags = static_cast<std::uint16_t>(flags);
        add("flags", what, in);
    }
    hp::Input in = header_case(0);
    in.theta = 0;
    add("flags", "representative subpart with Theta = 0", in);
    in = header_case(0);
    in.modes = 1U | 8U | 16U;
    in.flags = 4U | 256U;
    add("flags", "table flags with default initialization and an accumulator constant", in);
    in = header_case(0);
    in.modes = 1U | 2U;
    in.flags = 256U;
    add("flags", "accumulator table flag with the hybrid coder", in);
    for (const bool varying : {false, true}) {
        in = header_case(0);
        in.band = 1;
        in.damping = 3;
        in.flags = static_cast<std::uint16_t>(8U | (varying ? 16U : 0U));
        add("bands", varying ? "damping differs, band-varying" : "damping differs, fixed", in);
        in = header_case(0);
        in.band = 1;
        in.offset = 3;
        in.flags = static_cast<std::uint16_t>(8U | (varying ? 64U : 0U));
        add("bands", varying ? "offset differs, band-varying" : "offset differs, fixed", in);
    }
    in = header_case(0);
    in.flags = 0;
    in.damping = 1;
    add("bands", "damping without the representative subpart", in);
    in = header_case(0);
    in.flags = 0;
    in.offset = 1;
    add("bands", "offset without the representative subpart", in);
    for (const unsigned weight : {16U | 7U, 7U, (3U << 5U) | 7U}) {
        in = header_case(0);
        in.band = 2;
        in.weight = static_cast<std::uint8_t>(weight);
        add("bands", "weight exponent offset field " + gen::num(weight) + " without its flag", in);
        in.flags |= 1U;
        add("bands", "weight exponent offset field " + gen::num(weight) + " with its flag", in);
    }
}

} // namespace gen123::tools

#endif // CCSDS123X0B2_MAIN_GEN_TOOLS_CASES_HPP
