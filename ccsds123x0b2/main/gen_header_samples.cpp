// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Case generator of the header module. The parameter cases (fuzz_header_writer and
// fuzz_header_roundtrip, format_header.hpp) cover every optional part of the header, the largest
// tables and the extreme field values. The reader cases (fuzz_header_reader,
// format_header_reader.hpp) are headers written by the reference model, then, for the rejected
// ones, changed in one place. Each reader case states the status that the standard asks of
// read_header, and the generator fails when the library gives another one.
//
// Usage: ccsds123x0b2_gen_header_samples <sample dir> <inventory file>
//   (ccsds123x0b2/sample and ccsds123x0b2/doc/vectors-header.md in the repository)
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include "../fuzz/format_header.hpp"
#include "../fuzz/format_header_reader.hpp"
#include "../fuzz/header_support.hpp"
#include "gen_support.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace {

namespace in_params = inputfmt::header;
namespace in_reader = inputfmt::header_reader;
namespace support = testing123::header;
using ccsds123::Status;
using Input = in_params::Input;
using Edit = std::function<void(Input &)>;

// ---------------------------------------------------------------------------------------------
// Raw field values for wanted parameter values

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the two raw fields and the wanted value
void dimension(std::uint8_t &scale, std::uint16_t &value, std::uint32_t wanted) {
    scale = wanted <= 8U ? 0U : (wanted <= 600U ? 30U : 31U);
    value = static_cast<std::uint16_t>(wanted - 1U);
}
void set_nx(Input &in, std::uint32_t n) { dimension(in.nx_scale, in.nx, n); }
void set_ny(Input &in, std::uint32_t n) { dimension(in.ny_scale, in.ny, n); }
void set_nz(Input &in, std::uint32_t n) { dimension(in.nz_scale, in.nz, n); }
void set_d(Input &in, unsigned d) { in.depth = static_cast<std::uint8_t>(d - 2U); }

// The cases combine the flag constants below, which are bytes; C++ promotes them to int, where
// they stay small and non-negative.
// NOLINTBEGIN(hicpp-signed-bitwise)
constexpr std::uint8_t kSigned = 1U;
constexpr std::uint8_t kBsq = 2U;
constexpr std::uint8_t kHybrid = 1U << 2U;
constexpr std::uint8_t kBlock = 2U << 2U;

constexpr std::uint8_t kReduced = 1U;
constexpr std::uint8_t kCustom = 1U;
constexpr std::uint8_t kInitTable = 2U;
constexpr std::uint8_t kOffsetsUsed = 4U;
constexpr std::uint8_t kOffsetsTable = 8U;

constexpr std::uint8_t kRepresentative = 1U;
constexpr std::uint8_t kVaryingDamping = 2U;
constexpr std::uint8_t kDampingTable = 4U;
constexpr std::uint8_t kVaryingOffset = 8U;
constexpr std::uint8_t kOffsetTable = 16U;

constexpr std::uint8_t kAbsolute = 1U;
constexpr std::uint8_t kRelative = 2U;
constexpr std::uint8_t kBoth = 3U;
constexpr std::uint8_t kPeriodic = 4U;
constexpr std::uint8_t kAbsoluteByBand = 8U;
constexpr std::uint8_t kRelativeByBand = 16U;

constexpr std::uint8_t kMinimum = 0U;
constexpr std::uint8_t kMaximum = 1U;
constexpr std::uint8_t kRandom = 3U;
constexpr std::uint8_t kAlternate = 4U;

/// A small ordinary image: NX = 6, NY = 4, NZ = 5, D = 16, P = 3, full mode, Omega = 14, Q
/// unused, lossless, BI order, M = 1, sample-adaptive coder with K = 3.
Input ordinary() {
    Input in;
    set_nx(in, 6);
    set_ny(in, 4);
    set_nz(in, 5);
    set_d(in, 16);
    in.p = 3;
    in.omega = 10;
    in.tinc = 2;
    in.q = 2; // Q = 5 with custom initialization
    in.theta = 3;
    in.da = 7;
    in.dr = 7;
    in.abs_constant = 4;
    in.rel_constant = 9;
    in.gamma_star = 2;
    in.k = 3;
    in.value_mode = kRandom;
    in.seed = 1;
    return in;
}

/// Every field at its smallest value.
Input smallest() {
    Input in;
    set_d(in, 2);
    in.word = 0;
    in.umax = 0;
    in.gamma_star = 0;
    in.vmin = 0;
    in.vmax = 0;
    in.r = 0;
    in.interval = 0;
    in.block_size = 0;
    in.value_mode = kMinimum;
    return in;
}

/// Every field at its largest value, dimensions apart.
Input largest() {
    Input in = ordinary();
    set_d(in, 32);
    in.image_flags = kSigned;
    in.user_data = 255;
    in.m = 65535;
    in.word = 7;
    in.p = 15;
    in.mode = 3U << 1U;
    in.omega = 15;
    in.r = 255;
    in.tinc = 7;
    in.vmin = 15;
    in.vmax = 0;
    in.q = 19;
    in.theta = 4;
    in.sr_flags = kRepresentative;
    in.fixed_damping = 15;
    in.fixed_offset = 15;
    in.fidelity = kBoth;
    in.u = 9;
    in.da = 15;
    in.dr = 15;
    in.abs_constant = 65535;
    in.rel_constant = 65535;
    in.umax = 24;
    in.gamma0 = 7;
    in.gamma_star = 2;
    in.k = 14;
    in.block_size = 3;
    in.interval = 4095;
    in.value_mode = kMaximum;
    return in;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the order of the record's fields
in_params::TableRecord record(unsigned type, unsigned purpose, unsigned structure, unsigned depth,
                              unsigned exponent_depth = 8, unsigned bias = 127) {
    in_params::TableRecord out;
    out.type = static_cast<std::uint8_t>(type);
    out.purpose = static_cast<std::uint8_t>(purpose < 5U ? purpose : purpose - 5U);
    out.structure = static_cast<std::uint8_t>(structure);
    out.user_data = static_cast<std::uint8_t>(purpose);
    out.depth = static_cast<std::uint8_t>(depth - 1U);
    out.exponent_depth = static_cast<std::uint8_t>(exponent_depth - 2U);
    out.bias = static_cast<std::uint8_t>(bias);
    return out;
}

constexpr unsigned kUnsigned = 0;
constexpr unsigned kTwoComplement = 1;
constexpr unsigned kFloat = 2;
constexpr unsigned k0d = 0;
constexpr unsigned k1d = 1;
constexpr unsigned kZx = 2;
constexpr unsigned kYx = 3;

// ---------------------------------------------------------------------------------------------
// Parameter cases

void add_parameters(gen::Inventory &inventory, const std::string &folder,
                    const std::string &description, const Input &in) {
    const std::vector<std::uint8_t> bytes = in_params::serialize(in);
    inventory.add("fuzz_header_writer", folder, description, bytes);
    inventory.add("fuzz_header_roundtrip", folder, description, bytes);
}

void add_variant(gen::Inventory &inventory, const std::string &folder,
                 const std::string &description, Input in, const Edit &edit) {
    edit(in);
    add_parameters(inventory, folder, description, in);
}

void coder_cases(gen::Inventory &inventory) {
    const auto add = [&](const std::string &description, const Edit &edit) {
        add_variant(inventory, "coders", description, ordinary(), edit);
    };
    inventory.add("fuzz_header_writer", "coders", "empty input", {});
    inventory.add("fuzz_header_roundtrip", "coders", "empty input", {});
    add("sample-adaptive coder with K", [](Input &) {});
    add("sample-adaptive coder, no K, accumulator table", [](Input &in) { in.acc_flags = 2; });
    add("sample-adaptive coder, no K, table omitted (side information)",
        [](Input &in) { in.acc_flags = 0; });
    add("hybrid coder", [](Input &in) { in.image_flags = kHybrid; });
    add("block-adaptive coder", [](Input &in) { in.image_flags = kBlock; });
    for (unsigned j = 0; j < 4U; ++j) {
        add("block-adaptive coder, D = 4, restricted code options, block size code " + gen::num(j),
            [j](Input &in) {
                in.image_flags = kBlock;
                set_d(in, 4);
                in.block_size = static_cast<std::uint8_t>(j);
                in.block_flags = 1;
                in.interval = static_cast<std::uint16_t>(j);
            });
    }
}

void image_cases(gen::Inventory &inventory) {
    const auto add = [&](const std::string &description, const Edit &edit) {
        add_variant(inventory, "image", description, ordinary(), edit);
    };
    add_parameters(inventory, "image", "every field at its smallest value", smallest());
    add_parameters(inventory, "image", "every field at its largest value, small image", largest());
    add_variant(inventory, "image", "every field at its largest value, hybrid coder", largest(),
                [](Input &in) { in.image_flags = kHybrid; });
    add_variant(inventory, "image", "every field at its largest value, block coder", largest(),
                [](Input &in) { in.image_flags = kBlock; });
    for (const unsigned d : {2U, 3U, 15U, 16U, 17U, 31U, 32U}) {
        add("D = " + gen::num(d), [d](Input &in) { set_d(in, d); });
    }
    add("NX = 65536, other dimensions 1", [](Input &in) {
        set_nx(in, 65536);
        set_ny(in, 1);
        set_nz(in, 1);
    });
    add("NY = 65536, other dimensions 1: reduced mode, column sums", [](Input &in) {
        set_nx(in, 1);
        set_ny(in, 65536);
        set_nz(in, 1);
    });
    add("NZ = 65536, other dimensions 1, M = NZ (both fields zero)", [](Input &in) {
        set_nx(in, 1);
        set_ny(in, 1);
        set_nz(in, 65536);
        in.m = 65535;
    });
    add("NX = 1, narrow column sums", [](Input &in) {
        set_nx(in, 1);
        in.mode = 1U << 1U;
    });
    add("BSQ order", [](Input &in) { in.image_flags = kBsq; });
    add("B = 8 (field zero), signed samples, user data 255", [](Input &in) {
        in.word = 7;
        in.image_flags = kSigned;
        in.user_data = 255;
    });
    for (unsigned sum = 0; sum < 4U; ++sum) {
        add("local sum type " + gen::num(sum) + ", reduced mode",
            [sum](Input &in) { in.mode = static_cast<std::uint8_t>(kReduced | (sum << 1U)); });
    }
    add("R = D + Omega + 2 = 53, the largest lower bound", [](Input &in) {
        set_d(in, 32);
        in.omega = 15;
        in.r = 0;
    });
}

void weight_cases(gen::Inventory &inventory) {
    const auto add = [&](const std::string &description, const Edit &edit) {
        add_variant(inventory, "weights", description, ordinary(), edit);
    };
    add("custom initialization, table", [](Input &in) { in.weight_flags = kCustom | kInitTable; });
    add("custom initialization, table omitted", [](Input &in) { in.weight_flags = kCustom; });
    add("custom initialization, table, Q = 3, extreme components", [](Input &in) {
        in.weight_flags = kCustom | kInitTable;
        in.q = 0;
        in.value_mode = kAlternate;
    });
    add("custom initialization, table, Q = Omega + 3 = 22, extreme components", [](Input &in) {
        in.weight_flags = kCustom | kInitTable;
        in.omega = 15;
        in.q = 19;
        in.value_mode = kAlternate;
    });
    add("weight exponent offset table",
        [](Input &in) { in.weight_flags = kOffsetsUsed | kOffsetsTable; });
    add("weight exponent offset table, offsets -6 and 5", [](Input &in) {
        in.weight_flags = kOffsetsUsed | kOffsetsTable;
        in.value_mode = kAlternate;
    });
    add("weight exponent offsets used, table omitted",
        [](Input &in) { in.weight_flags = kOffsetsUsed; });
    add("both weight tables",
        [](Input &in) { in.weight_flags = kCustom | kInitTable | kOffsetsUsed | kOffsetsTable; });
    add("both weight tables, reduced mode", [](Input &in) {
        in.weight_flags = kCustom | kInitTable | kOffsetsUsed | kOffsetsTable;
        in.mode = kReduced;
    });
    add("both weight tables, empty: reduced mode and P = 0", [](Input &in) {
        in.weight_flags = kCustom | kInitTable | kOffsetsUsed | kOffsetsTable;
        in.mode = kReduced;
        in.p = 0;
    });
    add("both weight tables omitted but empty (reduced mode, NZ = 1): nothing is missing",
        [](Input &in) {
            in.weight_flags = kCustom | kOffsetsUsed;
            in.mode = kReduced;
            set_nz(in, 1);
        });
    add("both weight tables omitted, reduced mode", [](Input &in) {
        in.weight_flags = kCustom | kOffsetsUsed;
        in.mode = kReduced;
    });
    add("both weight tables, P = 15 with NZ = 20", [](Input &in) {
        in.weight_flags = kCustom | kInitTable | kOffsetsUsed | kOffsetsTable;
        in.p = 15;
        set_nz(in, 20);
    });
}

void quantization_cases(gen::Inventory &inventory) {
    const auto add = [&](const std::string &description, const Edit &edit) {
        add_variant(inventory, "quantization", description, ordinary(), edit);
    };
    for (const std::uint8_t method : {kAbsolute, kRelative, kBoth}) {
        const std::string name = "method " + gen::num(method);
        add(name + ", band-independent", [method](Input &in) { in.fidelity = method; });
        add(name + ", band-dependent", [method](Input &in) {
            in.fidelity = static_cast<std::uint8_t>(method | kAbsoluteByBand | kRelativeByBand);
        });
        add(name + ", periodic updating, u = 9", [method](Input &in) {
            in.fidelity = static_cast<std::uint8_t>(method | kPeriodic | kRelativeByBand);
            in.u = 9;
        });
        add(name + ", BSQ order (no Error Limit Update Period block)", [method](Input &in) {
            in.image_flags = kBsq;
            in.fidelity = static_cast<std::uint8_t>(method | kAbsoluteByBand);
        });
    }
    add("periodic updating, u = 0", [](Input &in) {
        in.fidelity = kBoth | kPeriodic;
        in.u = 0;
    });
    add("D = 32, DA = DR = 16 (field zero), constants 65535", [](Input &in) {
        set_d(in, 32);
        in.fidelity = kBoth;
        in.da = 15;
        in.dr = 15;
        in.abs_constant = 65535;
        in.rel_constant = 65535;
    });
    add("D = 2, DA = DR = 1, band-dependent", [](Input &in) {
        set_d(in, 2);
        in.fidelity = kBoth | kAbsoluteByBand | kRelativeByBand;
        in.value_mode = kAlternate;
    });
}

void representative_cases(gen::Inventory &inventory) {
    const auto add = [&](const std::string &description, const Edit &edit) {
        add_variant(inventory, "representative", description, ordinary(), edit);
    };
    add("subpart with fixed values, lossless: offset zero", [](Input &in) {
        in.sr_flags = kRepresentative;
        in.fixed_damping = 7;
    });
    for (unsigned theta = 1; theta <= 4U; ++theta) {
        for (const unsigned tables : {0U, unsigned{kDampingTable}, unsigned{kOffsetTable},
                                      unsigned{kDampingTable | kOffsetTable}}) {
            add("Theta = " + gen::num(theta) + ", band-varying, table flags " + gen::num(tables),
                [theta, tables](Input &in) {
                    in.theta = static_cast<std::uint8_t>(theta);
                    in.fidelity = kAbsolute;
                    in.sr_flags = static_cast<std::uint8_t>(kRepresentative | kVaryingDamping |
                                                            kVaryingOffset | tables);
                });
        }
    }
    add("band-varying damping and fixed offset", [](Input &in) {
        in.fidelity = kAbsolute;
        in.sr_flags = kRepresentative | kVaryingDamping | kDampingTable;
        in.fixed_offset = 5;
    });
    add("fixed damping and band-varying offset", [](Input &in) {
        in.fidelity = kRelative;
        in.sr_flags = kRepresentative | kVaryingOffset | kOffsetTable;
        in.fixed_damping = 5;
    });
    add("lossless with band-varying offsets, all zero, offset table",
        [](Input &in) { in.sr_flags = kRepresentative | kVaryingOffset | kOffsetTable; });
    add("Theta > 0 without the subpart", [](Input &in) { in.theta = 4; });
    add("every table omitted at once", [](Input &in) {
        in.weight_flags = kCustom | kOffsetsUsed;
        in.fidelity = kBoth;
        in.sr_flags = kRepresentative | kVaryingDamping | kVaryingOffset;
        in.acc_flags = 0;
    });
}

/// Every table that the header can carry at once.
void all_tables(Input &in) {
    in.weight_flags = kCustom | kInitTable | kOffsetsUsed | kOffsetsTable;
    in.fidelity = kBoth | kAbsoluteByBand | kRelativeByBand;
    in.sr_flags = kRepresentative | kVaryingDamping | kDampingTable | kVaryingOffset | kOffsetTable;
    in.acc_flags = 2;
}

void supplementary_cases(gen::Inventory &inventory) {
    const auto add = [&](const std::string &description, const Edit &edit) {
        add_variant(inventory, "supplementary", description, ordinary(), edit);
    };
    const std::vector<std::string> types = {"unsigned", "signed", "float"};
    const std::vector<std::string> structures = {"0D", "1D", "2D-zx", "2D-yx"};
    for (unsigned type = 0; type < 3U; ++type) {
        for (unsigned structure = 0; structure < 4U; ++structure) {
            add("one " + types[type] + " " + structures[structure] + " table",
                [type, structure](Input &in) {
                    in.tau = 1;
                    in.tables[0] = record(type, type + structure, structure, 11);
                });
        }
    }
    for (const unsigned depth : {1U, 32U}) {
        for (const unsigned type : {kUnsigned, kTwoComplement}) {
            add(types[type] + " table, DI = " + gen::num(depth) + ", extreme elements",
                [type, depth](Input &in) {
                    in.tau = 1;
                    in.value_mode = kAlternate;
                    in.tables[0] = record(type, 15, k1d, depth);
                });
        }
    }
    add("float table, DF = 1, DE = 2, bias 0", [](Input &in) {
        in.tau = 1;
        in.value_mode = kAlternate;
        in.tables[0] = record(kFloat, 0, k1d, 1, 2, 0);
    });
    add("float table, DF = 23, DE = 8 (field zero), bias 255", [](Input &in) {
        in.tau = 1;
        in.value_mode = kAlternate;
        in.tables[0] = record(kFloat, 10, k1d, 23, 8, 255);
    });
    add("15 tables of every type, structure and purpose", [](Input &in) {
        in.tau = 15;
        for (unsigned i = 0; i < 15U; ++i) {
            const unsigned purpose = i % 11U < 5U ? i % 11U : i % 11U + 5U;
            in.tables.at(i) = record(i % 3U, purpose, i % 4U, 1U + i * 11U % 23U, 2U + i % 7U, i);
        }
    });
    add("supplementary tables and every other table", [](Input &in) {
        all_tables(in);
        in.tau = 3;
        in.tables[0] = record(kUnsigned, 1, k0d, 7);
        in.tables[1] = record(kTwoComplement, 2, kZx, 3);
        in.tables[2] = record(kFloat, 3, kYx, 10, 5, 15);
    });
}

/// The largest tables: one dimension at its maximum, the others minimal.
void largest_table_cases(gen::Inventory &inventory) {
    const auto add = [&](const std::string &description, const Edit &edit) {
        add_variant(inventory, "largest", description, ordinary(), [&edit](Input &in) {
            set_nx(in, 1);
            set_ny(in, 1);
            set_nz(in, 1);
            edit(in);
        });
    };
    add("NZ = 65536: weight initialization table, P = 15, Q = 22, full mode", [](Input &in) {
        set_nx(in, 2);
        set_nz(in, 65536);
        in.mode = 0;
        in.p = 15;
        in.omega = 15;
        in.q = 19;
        in.weight_flags = kCustom | kInitTable;
    });
    add("NZ = 65536: weight exponent offset table, P = 15, full mode", [](Input &in) {
        set_nx(in, 2);
        set_nz(in, 65536);
        in.mode = 0;
        in.p = 15;
        in.weight_flags = kOffsetsUsed | kOffsetsTable;
    });
    add("NZ = 65536: both error limit tables (DA = DR = 15), damping and offset tables, "
        "accumulator table",
        [](Input &in) {
            set_nz(in, 65536);
            in.da = 14;
            in.dr = 14;
            in.p = 0;
            all_tables(in);
            in.weight_flags = 0;
            in.theta = 4;
        });
    add("NZ = 65536: unsigned 32-bit 1D table", [](Input &in) {
        set_nz(in, 65536);
        in.tau = 1;
        in.tables[0] = record(kUnsigned, 0, k1d, 32);
    });
    add("2D-zx table with NZ = 65536, NX = 1", [](Input &in) {
        set_nz(in, 65536);
        in.tau = 1;
        in.tables[0] = record(kTwoComplement, 1, kZx, 5);
    });
    add("2D-zx table with NX = 65536, NZ = 1", [](Input &in) {
        set_nx(in, 65536);
        in.tau = 1;
        in.tables[0] = record(kFloat, 2, kZx, 23);
    });
    add("2D-yx table with NY = 65536, NX = 1", [](Input &in) {
        set_ny(in, 65536);
        in.tau = 1;
        in.tables[0] = record(kUnsigned, 3, kYx, 1);
    });
    add("2D-yx table with NX = 65536, NY = 1", [](Input &in) {
        set_nx(in, 65536);
        in.tau = 1;
        in.tables[0] = record(kTwoComplement, 4, kYx, 2);
    });
}

void tail_cases(gen::Inventory &inventory) {
    add_variant(inventory, "values", "table values taken from the tail bytes", ordinary(),
                [](Input &in) {
                    all_tables(in);
                    in.value_mode = 2;
                    in.values = {0x00, 0x11, 0x22, 0x33, 0xFF, 0xFF, 0xFF, 0xFF, 0x80, 0x01};
                });
    add_variant(inventory, "values", "tail value mode without a tail", ordinary(), [](Input &in) {
        all_tables(in);
        in.value_mode = 2;
    });
}

// ---------------------------------------------------------------------------------------------
// Reader cases

const char *name_of(Status status) {
    switch (status) {
    case Status::Ok:
        return "Ok";
    case Status::InvalidCodedData:
        return "InvalidCodedData";
    case Status::TruncatedData:
        return "TruncatedData";
    case Status::InsufficientMemory:
        return "InsufficientMemory";
    case Status::MissingSideInformation:
        return "MissingSideInformation";
    case Status::InvalidPredictorParameter:
        return "InvalidPredictorParameter";
    case Status::InvalidEncodingParameter:
        return "InvalidEncodingParameter";
    default:
        return "another status";
    }
}

/// The header of a parameter set, written by the reference model.
struct Header {
    std::vector<std::uint8_t> bytes;
    std::size_t predictor = 0; ///< bit at which the Predictor Metadata starts
};

Header header_of(const Input &in) {
    const in_params::ParameterSet set = in_params::parameters(in);
    const reference123::header::Parameters p{.image = set.image,
                                             .predictor = set.predictor,
                                             .encoding = set.encoding,
                                             .header = set.header};
    return Header{.bytes = reference123::header::encode(p),
                  .predictor = 8U * reference123::header::image_metadata_size(p)};
}

/// Overwrites a field.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): position, width and value of a field
void patch(std::vector<std::uint8_t> &bytes, std::size_t bit, unsigned width, std::uint32_t value) {
    for (unsigned i = 0; i < width; ++i) {
        const std::size_t at = bit + i;
        const auto mask = static_cast<std::uint8_t>(0x80U >> (at % 8U));
        const bool set = ((value >> (width - 1U - i)) & 1U) != 0U;
        std::uint8_t &byte = bytes.at(at / 8U);
        byte = static_cast<std::uint8_t>(set ? byte | mask : byte & (0xFFU ^ mask));
    }
}

/// The status that read_header gives for a reader case, with the memory that the harness gives
/// it (all reader cases that read_header_sizes rejects have NZ of at most 64).
Status status_of(const in_reader::Input &in) {
    testing123::SimpleBitSource source(in.data);
    ccsds123::HeaderSizes sizes;
    support::Capacity capacity{.bands = 64U, .accumulators = 64U, .tables = 15U, .elements = 4096U};
    if (ccsds123::read_header_sizes(source, sizes) == Status::Ok) {
        capacity = {.bands = sizes.image.nz,
                    .accumulators = sizes.image.nz,
                    .tables = sizes.supplementary_table_count,
                    .elements = static_cast<std::size_t>(sizes.supplementary_element_count)};
    }
    support::Storage storage(capacity);
    ccsds123::SideInformation supplied;
    for (std::size_t i = 0; i < support::kSideKinds.size(); ++i) {
        supplied.*support::kSideKinds[i] = ((in.control >> i) & 1U) != 0U;
    }
    if ((in.control & in_reader::kInvalidSideValues) == 0U) {
        for (ccsds123::BandParams &band : storage.bands) {
            band.damping = 0U;
            band.offset = 0U;
            band.intra_band_offset = 0;
            band.inter_band_offset.fill(0);
            band.directional_weight_init.fill(0);
            band.central_weight_init.fill(0);
        }
        std::ranges::fill(storage.accumulators, std::uint8_t{0});
    }
    support::Parsed parsed = support::marker_parsed();
    return support::read(in.data, storage, supplied, parsed);
}

class ReaderCases {
  public:
    explicit ReaderCases(gen::Inventory &inventory) : inventory_(inventory) {}

    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): folder, then description
    void add(const std::string &folder, const std::string &description,
             const std::vector<std::uint8_t> &data, Status expected,
             std::uint8_t control = in_reader::kSupplyAll, std::uint8_t shorten = 0) {
        const in_reader::Input in{.control = control, .shorten = shorten, .data = data};
        const Status status = status_of(in);
        if (status != expected) {
            static_cast<void>(std::fprintf(stderr, "%s: expected %s, read_header gives %s\n",
                                           description.c_str(), name_of(expected),
                                           name_of(status)));
            std::abort();
        }
        const std::string text = description + ": " + name_of(expected);
        const std::vector<std::uint8_t> bytes = in_reader::serialize(in);
        for (const gen::Case &c : inventory_.cases()) {
            if (c.harness == "fuzz_header_reader" && c.folder == folder && c.bytes == bytes) {
                static_cast<void>(std::fprintf(stderr, "duplicate: %s\n", text.c_str()));
                std::abort();
            }
        }
        inventory_.add("fuzz_header_reader", folder, text, bytes);
    }

    /// A rejected header: `base` with one field overwritten.
    void reject(const std::string &description, const Header &base, std::size_t bit, unsigned width,
                std::uint32_t value) {
        std::vector<std::uint8_t> bytes = base.bytes;
        patch(bytes, bit, width, value);
        add("invalid", description, bytes, Status::InvalidCodedData);
    }

  private:
    gen::Inventory &inventory_;
};

void accepted_reader_cases(ReaderCases &cases) {
    const auto accepted = [&](const std::string &description, const Edit &edit) {
        Input in = ordinary();
        edit(in);
        cases.add("accepted", description, header_of(in).bytes, Status::Ok);
    };
    accepted("lossless, sample-adaptive coder", [](Input &) {});
    accepted("hybrid coder", [](Input &in) { in.image_flags = kHybrid; });
    accepted("block-adaptive coder", [](Input &in) { in.image_flags = kBlock; });
    accepted("every table", all_tables);
    accepted("every table omitted, all supplied", [](Input &in) {
        in.weight_flags = kCustom | kOffsetsUsed;
        in.fidelity = kBoth;
        in.sr_flags = kRepresentative | kVaryingDamping | kVaryingOffset;
        in.acc_flags = 0;
    });
    accepted("three supplementary tables and BSQ order", [](Input &in) {
        in.image_flags = kBsq;
        in.fidelity = kAbsolute;
        in.tau = 3;
        in.tables[0] = record(kUnsigned, 1, k0d, 7);
        in.tables[1] = record(kTwoComplement, 2, kZx, 3);
        in.tables[2] = record(kFloat, 3, kYx, 10, 5, 15);
    });
    accepted("periodic updating", [](Input &in) { in.fidelity = kBoth | kPeriodic; });
    cases.add("accepted", "every field at its smallest value", header_of(smallest()).bytes,
              Status::Ok);
    cases.add("accepted", "every field at its largest value", header_of(largest()).bytes,
              Status::Ok);

    std::vector<std::uint8_t> with_body = header_of(ordinary()).bytes;
    with_body.insert(with_body.end(), {0xDE, 0xAD, 0xBE, 0xEF});
    cases.add("accepted", "a header followed by other bytes", with_body, Status::Ok);
}

/// One side information at a time, declared by nobody.
void side_information_cases(ReaderCases &cases) {
    const std::vector<std::pair<std::string, Edit>> omitted = {
        {"weight initialization table", [](Input &in) { in.weight_flags = kCustom; }},
        {"weight exponent offset table", [](Input &in) { in.weight_flags = kOffsetsUsed; }},
        {"damping table", [](Input &in) { in.sr_flags = kRepresentative | kVaryingDamping; }},
        {"offset table", [](Input &in) { in.sr_flags = kRepresentative | kVaryingOffset; }},
        {"accumulator initialization table", [](Input &in) { in.acc_flags = 0; }},
    };
    for (std::size_t i = 0; i < omitted.size(); ++i) {
        Input in = ordinary();
        omitted[i].second(in);
        const std::vector<std::uint8_t> bytes = header_of(in).bytes;
        const auto others = static_cast<std::uint8_t>(in_reader::kSupplyAll & ~(1U << i));
        cases.add("side", omitted[i].first + " omitted and not declared", bytes,
                  Status::MissingSideInformation, others);
        cases.add("side", omitted[i].first + " omitted and declared", bytes, Status::Ok,
                  static_cast<std::uint8_t>(1U << i));
        const bool accumulators = i == 4U;
        cases.add("side", omitted[i].first + " omitted, supplied values invalid", bytes,
                  accumulators ? Status::InvalidEncodingParameter
                               : Status::InvalidPredictorParameter,
                  in_reader::kSupplyAll | in_reader::kInvalidSideValues);
        cases.add("side", omitted[i].first + " not declared, values invalid", bytes,
                  Status::MissingSideInformation,
                  static_cast<std::uint8_t>(others | in_reader::kInvalidSideValues));
    }
}

void memory_and_truncation_cases(ReaderCases &cases) {
    Input in = ordinary();
    all_tables(in);
    in.tau = 2;
    in.tables[0] = record(kUnsigned, 0, k1d, 9);
    in.tables[1] = record(kFloat, 10, k0d, 23);
    const Header full = header_of(in);
    for (unsigned shorten = 0; shorten < 4U; ++shorten) {
        cases.add("memory", "every table, also with memory array " + gen::num(shorten) + " short",
                  full.bytes, Status::Ok, in_reader::kSupplyAll | in_reader::kShortMemory,
                  static_cast<std::uint8_t>(shorten));
    }
    const Input constant = ordinary();
    cases.add("memory", "no accumulator table in use: that array may be short",
              header_of(constant).bytes, Status::Ok,
              in_reader::kSupplyAll | in_reader::kShortMemory, 1);

    // Prefixes ending inside every part of the header.
    for (std::size_t length = 1; length < full.bytes.size(); ++length) {
        cases.add("truncated", "every table, cut to " + gen::num(length) + " bytes",
                  {full.bytes.begin(), full.bytes.begin() + static_cast<std::ptrdiff_t>(length)},
                  Status::TruncatedData);
    }
    for (const unsigned coder : {unsigned{kHybrid}, unsigned{kBlock}}) {
        Input other = ordinary();
        other.image_flags = static_cast<std::uint8_t>(coder);
        std::vector<std::uint8_t> bytes = header_of(other).bytes;
        bytes.pop_back();
        cases.add("truncated", "coder metadata cut, image flags " + gen::num(coder), bytes,
                  Status::TruncatedData);
    }

    // A claim of 15 tables, the first with 2^32 elements of 32 bits, in a few bytes.
    Input huge = ordinary();
    set_nx(huge, 65536);
    set_ny(huge, 65536);
    huge.tau = 1;
    huge.tables[0] = record(kUnsigned, 0, k0d, 32);
    Header claim = header_of(huge);
    patch(claim.bytes, 92, 4, 15); // tau
    patch(claim.bytes, 105, 2, 3); // Table Structure: two-dimensional-yx
    claim.bytes.resize(24, 0xFF);
    // read_header_sizes reports TruncatedData; read_header, given room for 4096 elements only,
    // stops before them.
    cases.add("memory", "a table of 2^32 elements in 24 bytes", claim.bytes,
              Status::InsufficientMemory);
}

/// Bit positions are those of table 5-3.
void invalid_essential_cases(ReaderCases &cases) {
    const Header base = header_of(ordinary());
    cases.reject("essential: reserved bit after Sample Type", base, 57, 1, 1);
    cases.reject("essential: reserved bits after Interleaving Depth", base, 80, 2, 1);
    cases.reject("essential: reserved bit after Entropy Coder Type", base, 87, 1, 1);
    cases.reject("essential: reserved bits after Fidelity Control Method", base, 90, 2, 2);
    cases.reject("essential: D = 1", base, 58, 5, 1);
    cases.reject("essential: entropy coder type 11", base, 85, 2, 3);
    cases.reject("essential: M = 6 above NZ = 5", base, 64, 16, 6);
    cases.reject("essential: M = 65536 (field zero) above NZ", base, 64, 16, 0);
    Input bsq = ordinary();
    bsq.image_flags = kBsq;
    cases.reject("essential: interleaving depth field not zero with BSQ order", header_of(bsq), 64,
                 16, 1);
}

/// Bit positions are those of table 5-4 and 5.3.2.3.2; the first table starts at bit 96.
void invalid_supplementary_cases(ReaderCases &cases) {
    Input integer = ordinary();
    integer.tau = 1;
    integer.tables[0] = record(kUnsigned, 0, k0d, 2);
    const Header base = header_of(integer);
    cases.reject("table: type 11", base, 96, 2, 3);
    cases.reject("table: reserved bits after Table Type", base, 98, 2, 1);
    cases.reject("table: reserved purpose 5", base, 100, 4, 5);
    cases.reject("table: reserved purpose 9", base, 100, 4, 9);
    cases.reject("table: reserved bit after Table Purpose", base, 104, 1, 1);
    cases.reject("table: reserved bit after Table Structure", base, 107, 1, 1);
    // 5 bits of DI and one element of 2 bits: the fill bit is bit 119.
    cases.reject("table: fill bit of an integer table", base, 119, 1, 1);

    Input real = ordinary();
    real.tau = 1;
    real.tables[0] = record(kFloat, 0, k0d, 5, 4, 7);
    const Header floats = header_of(real);
    cases.reject("float table: DF = 0", floats, 112, 5, 0);
    cases.reject("float table: DF = 24", floats, 112, 5, 24);
    cases.reject("float table: exponent depth field 1", floats, 117, 3, 1);
    // 5 + 3 + 4 bits and an element of 10: 22 bits, then 2 fill bits.
    cases.reject("float table: fill bits", floats, 134, 2, 1);
}

/// Bit positions are those of table 5-6, from the start of the Predictor Metadata.
void invalid_primary_cases(ReaderCases &cases) {
    const Header base = header_of(ordinary());
    const std::size_t at = base.predictor;
    cases.reject("primary: reserved bit", base, at, 1, 1);
    cases.reject("primary: R field 1", base, at + 10, 6, 1);
    cases.reject("primary: R = 31", base, at + 10, 6, 31);
    cases.reject("primary: log2 tinc - 4 = 8", base, at + 20, 4, 8);
    cases.reject("primary: vmin above vmax", base, at + 24, 4, 15);
    cases.reject("primary: offset table flag without offset flag", base, at + 32, 1, 1);
    cases.reject("primary: init table flag with default initialization", base, at + 34, 1, 1);
    cases.reject("primary: Q field with default initialization", base, at + 35, 5, 1);

    Input custom = ordinary();
    custom.weight_flags = kCustom;
    cases.reject("primary: Q = 2", header_of(custom), at + 35, 5, 2);
    cases.reject("primary: Q = Omega + 4", header_of(custom), at + 35, 5, 18);

    Input deep = ordinary();
    set_d(deep, 32);
    deep.omega = 15; // D + Omega + 2 = 53
    deep.r = 0;
    cases.reject("primary: R below D + Omega + 2", header_of(deep), at + 10, 6, 52);

    Input column = ordinary();
    set_nx(column, 1);
    cases.reject("primary: full mode with NX = 1", header_of(column), at + 6, 1, 0);
    cases.reject("primary: neighbor-oriented sums with NX = 1", header_of(column), at + 8, 2, 0);
}

void invalid_table_cases(ReaderCases &cases) {
    Input weights = ordinary();
    weights.weight_flags = kOffsetsUsed | kOffsetsTable;
    weights.value_mode = kMinimum;
    const Header offsets = header_of(weights);
    // The table starts after the 40 bits of the Primary subpart.
    cases.reject("weight exponent offset -7", offsets, offsets.predictor + 40, 4, 9);
    cases.reject("weight exponent offset 6", offsets, offsets.predictor + 40, 4, 6);
    cases.reject("weight exponent offset 7, an inter-band one", offsets, offsets.predictor + 56, 4,
                 7);
    // NZ = 5, P = 3, full mode: 5 intra-band and 9 inter-band offsets, 56 bits, no fill. In
    // reduced mode there are the 9 inter-band ones, 36 bits, and 4 fill bits.
    weights.mode = kReduced;
    const Header reduced = header_of(weights);
    cases.reject("weight exponent offset table: fill bits", reduced, reduced.predictor + 76, 4, 1);

    Input init = ordinary();
    init.weight_flags = kCustom | kInitTable;
    init.mode = kReduced;
    const Header table = header_of(init);
    // 9 components of Q = 5 bits: 45 bits, then 3 fill bits.
    cases.reject("weight initialization table: fill bits", table, table.predictor + 85, 3, 1);
}

/// The Quantization subpart starts 40 bits into the Predictor Metadata: the Error Limit Update
/// Period block, then the Absolute Error Limit block.
void invalid_quantization_cases(ReaderCases &cases) {
    Input in = ordinary();
    in.fidelity = kAbsolute;
    in.da = 4; // DA = 5
    const Header base = header_of(in);
    const std::size_t period = base.predictor + 40;
    const std::size_t block = period + 8;
    cases.reject("update period: reserved first bit", base, period, 1, 1);
    cases.reject("update period: reserved middle bits", base, period + 2, 2, 1);
    cases.reject("update period: exponent field without periodic updating", base, period + 4, 4, 1);
    cases.reject("absolute limit: reserved first bit", base, block, 1, 1);
    cases.reject("absolute limit: reserved middle bits", base, block + 2, 2, 2);
    cases.reject("absolute limit: DA = 16 (field zero) with D = 16", base, block + 4, 4, 0);
    cases.reject("absolute limit: fill bits after A*", base, block + 13, 3, 1);

    in.fidelity = kAbsolute | kPeriodic;
    const Header periodic = header_of(in);
    cases.reject("update period: u = 10", periodic, period + 4, 4, 10);

    in.fidelity = kRelative | kRelativeByBand;
    const Header relative = header_of(in); // DR = 8: no fill after five values of 8 bits
    in.dr = 4;                             // DR = 5: 25 bits and 7 fill bits
    const Header filled = header_of(in);
    cases.reject("relative limit: DR = 16 with D = 16", relative, block + 4, 4, 0);
    cases.reject("relative limit: fill bits after rz", filled, block + 33, 7, 1);
    std::vector<std::uint8_t> cut = relative.bytes;
    cut.resize(block / 8U + 3U);
    cases.add("truncated", "cut between the relative error limits", cut, Status::TruncatedData);
}

/// Table 5-12: in lossless compression the subpart follows the Primary subpart.
void invalid_representative_cases(ReaderCases &cases) {
    Input fixed = ordinary();
    fixed.sr_flags = kRepresentative;
    fixed.theta = 2;
    const Header base = header_of(fixed);
    const std::size_t at = base.predictor + 40;
    cases.reject("representative: reserved bits before Theta", base, at, 5, 16);
    cases.reject("representative: Theta = 0", base, at + 5, 3, 0);
    cases.reject("representative: Theta = 5", base, at + 5, 3, 5);
    cases.reject("representative: reserved bit before the damping flags", base, at + 8, 1, 1);
    cases.reject("representative: reserved bit before the fixed damping", base, at + 11, 1, 1);
    cases.reject("representative: reserved bit before the offset flags", base, at + 16, 1, 1);
    cases.reject("representative: reserved bit before the fixed offset", base, at + 19, 1, 1);
    cases.reject("representative: damping table without band-varying damping", base, at + 10, 1, 1);
    cases.reject("representative: offset table without band-varying offset", base, at + 18, 1, 1);
    cases.reject("representative: fixed damping 2^Theta", base, at + 12, 4, 4);
    cases.reject("representative: fixed offset not zero in lossless", base, at + 20, 4, 1);

    Input lossy = fixed;
    lossy.fidelity = kAbsolute;
    const Header near = header_of(lossy);
    cases.reject("representative: fixed offset 2^Theta", near, near.bytes.size() * 8U - 20, 4, 4);

    Input varying = fixed;
    varying.sr_flags =
        kRepresentative | kVaryingDamping | kDampingTable | kVaryingOffset | kOffsetTable;
    varying.value_mode = kMinimum;
    const Header tables = header_of(varying);
    cases.reject("representative: fixed damping field with band-varying damping", tables, at + 12,
                 4, 1);
    cases.reject("representative: fixed offset field with band-varying offset", tables, at + 20, 4,
                 1);
    // Five values of 2 bits and 6 fill bits in each table.
    cases.reject("damping table: fill bits", tables, at + 34, 6, 1);
    cases.reject("offset table: value not zero in lossless", tables, at + 40, 2, 1);
    cases.reject("offset table: fill bits", tables, at + 50, 6, 1);
}

/// Tables 5-13 to 5-15: in a lossless header without tables the Entropy Coder Metadata is the
/// last two bytes.
void invalid_coder_cases(ReaderCases &cases) {
    const Header base = header_of(ordinary());
    const std::size_t at = base.bytes.size() * 8U - 16U;
    cases.reject("sample-adaptive: Umax = 7", base, at, 5, 7);
    cases.reject("sample-adaptive: Umax = 1", base, at, 5, 1);
    Input counter = ordinary();
    counter.gamma0 = 4; // gamma0 = 5
    cases.reject("sample-adaptive: gamma* = 5 below gamma0 + 1", header_of(counter), at + 5, 3, 1);
    cases.reject(
        "sample-adaptive: K = 14 with D = 12",
        [] {
            Input shallow = ordinary();
            set_d(shallow, 12);
            return header_of(shallow);
        }(),
        at + 11, 4, 14);
    cases.reject("sample-adaptive: table flag with K", base, at + 15, 1, 1);

    Input table = ordinary();
    table.acc_flags = 2;
    set_d(table, 12);
    const Header with_table = header_of(table);
    // Two bytes of table 5-13, then five values of 4 bits and 4 fill bits.
    const std::size_t entries = with_table.bytes.size() * 8U - 24U;
    cases.reject("accumulator table: value 11 with D = 12", with_table, entries, 4, 11);
    cases.reject("accumulator table: fill bits", with_table, entries + 20, 4, 1);

    Input hybrid = ordinary();
    hybrid.image_flags = kHybrid;
    const Header h = header_of(hybrid);
    const std::size_t h_at = h.bytes.size() * 8U - 16U;
    cases.reject("hybrid: reserved bits", h, h_at + 11, 5, 1);
    cases.reject("hybrid: Umax = 7", h, h_at, 5, 7);

    Input block = ordinary();
    block.image_flags = kBlock;
    const Header b = header_of(block);
    const std::size_t b_at = b.bytes.size() * 8U - 16U;
    cases.reject("block-adaptive: reserved bit", b, b_at, 1, 1);
    cases.reject("block-adaptive: restricted code options with D = 16", b, b_at + 3, 1, 1);
}

void reader_cases(gen::Inventory &inventory) {
    ReaderCases cases(inventory);
    cases.add("truncated", "empty input", {}, Status::TruncatedData);
    accepted_reader_cases(cases);
    side_information_cases(cases);
    memory_and_truncation_cases(cases);
    invalid_essential_cases(cases);
    invalid_supplementary_cases(cases);
    invalid_primary_cases(cases);
    invalid_table_cases(cases);
    invalid_quantization_cases(cases);
    invalid_representative_cases(cases);
    invalid_coder_cases(cases);
}

} // namespace
// NOLINTEND(hicpp-signed-bitwise)

int main(int argc, char **argv) {
    gen::Inventory inventory;
    coder_cases(inventory);
    image_cases(inventory);
    weight_cases(inventory);
    quantization_cases(inventory);
    representative_cases(inventory);
    supplementary_cases(inventory);
    largest_table_cases(inventory);
    tail_cases(inventory);
    reader_cases(inventory);
    const gen123::Module module{
        .title = "Cases of the header module",
        .program = "ccsds123x0b2_gen_header_samples",
        .harnesses = {"fuzz_header_writer", "fuzz_header_roundtrip", "fuzz_header_reader"}};
    return gen123::run_generator(module, inventory, argc, argv);
}
