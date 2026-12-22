// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Input format of fuzz_hybrid_roundtrip and fuzz_hybrid_reference, described once for the
// harnesses (parse) and for the case generator (serialize): the parameters of an image and of the
// hybrid coder, the initial accumulator values, and the values of the entropy coder input
// sequence. fuzz_hybrid_decoder uses the same parameter record (format_hybrid_decoder.hpp).
//
//   parameters   17 bytes
//     0      d           D = 2 + value % 31
//     1-2    nx          65535: NX = 65536; else 1 + value % 4096
//     3-4    ny          65535: NY = 65536; else 1 + value % 4096
//     5-6    nz          65535: NZ = 65536; else 1 + value % 1024
//                        The first dimension that is 65536 keeps it and the other two become 1.
//                        Else NY is at most 16384 / NX and NZ at most 16384 / (NX NY).
//     7      flags       bit 0 BSQ order (else BI); bit 1 periodic error limit updating (ignored
//                        in BSQ order); bits 2-3 with periodic updating: 0 absolute limits,
//                        1 relative, 2 or 3 both; bit 4 absolute limits band dependent; bit 5
//                        relative limits band dependent
//     8-9    depth       M = 1 + value % NZ
//     10     period      u = value % 10
//     11     da          DA = 1 + value % min(D - 1, 16)
//     12     dr          DR = 1 + value % min(D - 1, 16)
//     13     umax        Umax = 8 + value % 25
//     14     gamma0      gamma0 = 1 + value % 8
//     15     gamma_star  gamma* = low + value % (12 - low), low = max(4, gamma0 + 1)
//     16     word        B = 1 + value % 8
//   accumulators 9 bytes
//     17     mode        value % 4: 0 all zero; 1 all the largest, 2^(D + gamma0) - 1; 2 the
//                        seed reduced modulo 2^(D + gamma0) for every band; 3 a different value
//                        per band derived from the seed
//     18-25  seed
//   tail         rest    up to 4096 records, each giving one or more values of the sequence.
//                        A record starts with an opcode byte: kind = opcode % 5, arg =
//                        opcode / 5. `top` is the largest value of the slot (2^D - 1, or
//                        2^DA - 1, or 2^DR - 1).
//                          0 small    the value arg, at most top                      (1 byte)
//                          1 run      one more byte n: the value arg % 16, at most top,
//                                     (n + 1) (1 + arg / 16) times                  (2 bytes)
//                          2 top      the value top - arg, at least 0                 (1 byte)
//                          3 shifted  one more byte b: b 2^(arg % 32), at most top  (2 bytes)
//                          4 literal  four more bytes: their value modulo top + 1   (5 bytes)
//                        The records are used in order, again and again; without records every
//                        value is 0. Bytes past the end of the input read as zero.
#ifndef CCSDS123X0B2_FUZZ_FORMAT_HYBRID_SEQUENCE_HPP
#define CCSDS123X0B2_FUZZ_FORMAT_HYBRID_SEQUENCE_HPP

#include "../../common/fuzz/format_field.hpp"

#include <algorithm>

namespace inputfmt::hybrid_sequence {

inline constexpr Field kD{.offset = 0, .size = 1};
inline constexpr Field kNx{.offset = 1, .size = 2};
inline constexpr Field kNy{.offset = 3, .size = 2};
inline constexpr Field kNz{.offset = 5, .size = 2};
inline constexpr Field kFlags{.offset = 7, .size = 1};
inline constexpr Field kDepth{.offset = 8, .size = 2};
inline constexpr Field kPeriod{.offset = 10, .size = 1};
inline constexpr Field kAbsoluteBits{.offset = 11, .size = 1};
inline constexpr Field kRelativeBits{.offset = 12, .size = 1};
inline constexpr Field kUmax{.offset = 13, .size = 1};
inline constexpr Field kGamma0{.offset = 14, .size = 1};
inline constexpr Field kGammaStar{.offset = 15, .size = 1};
inline constexpr Field kWord{.offset = 16, .size = 1};
inline constexpr std::size_t kParamsSize = 17;
static_assert(tiles(std::array{kD, kNx, kNy, kNz, kFlags, kDepth, kPeriod, kAbsoluteBits,
                               kRelativeBits, kUmax, kGamma0, kGammaStar, kWord},
                    kParamsSize));

inline constexpr Field kMode{.offset = 0, .size = 1}; ///< relative to kParamsSize
inline constexpr Field kSeed{.offset = 1, .size = 8};
inline constexpr std::size_t kHeaderSize = kParamsSize + 9;
static_assert(tiles(std::array{kMode, kSeed}, kHeaderSize - kParamsSize));

inline constexpr std::uint16_t kMaximumCode = 65535; ///< the code of a dimension of 65536
inline constexpr std::uint32_t kSampleBudget = 16384;
inline constexpr std::size_t kMaxRecords = 4096;

inline constexpr unsigned kFlagBsq = 1U;
inline constexpr unsigned kFlagPeriodic = 2U;
inline constexpr unsigned kFlagKindShift = 2U;
inline constexpr unsigned kFlagAbsoluteBandDependent = 16U;
inline constexpr unsigned kFlagRelativeBandDependent = 32U;

/// The raw parameter fields.
struct Params {
    std::uint8_t d = 0;
    std::uint16_t nx = 0;
    std::uint16_t ny = 0;
    std::uint16_t nz = 0;
    std::uint8_t flags = 0;
    std::uint16_t depth = 0;
    std::uint8_t period = 0;
    std::uint8_t absolute_bits = 0;
    std::uint8_t relative_bits = 0;
    std::uint8_t umax = 0;
    std::uint8_t gamma0 = 0;
    std::uint8_t gamma_star = 0;
    std::uint8_t word = 0;
    bool operator==(const Params &) const = default;
};

/// What the raw parameter fields stand for.
struct Values {
    unsigned dynamic_range = 2;
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
    bool bsq = false;
    bool periodic = false;
    bool absolute = false;
    bool relative = false;
    bool absolute_band_dependent = false;
    bool relative_band_dependent = false;
    std::uint32_t depth = 1;
    unsigned period = 0;
    unsigned absolute_bits = 1;
    unsigned relative_bits = 1;
    unsigned umax = 8;
    unsigned gamma0 = 1;
    unsigned gamma_star = 4;
    unsigned word = 1;
};

/// @param[in] params raw fields.
/// @return their meaning.
[[nodiscard]] inline Values values_of(const Params &params) {
    Values v;
    v.dynamic_range = 2U + params.d % 31U;
    const auto dimension = [](std::uint16_t code, std::uint32_t modulus) {
        return code == kMaximumCode ? 65536U : 1U + code % modulus;
    };
    v.nx = dimension(params.nx, 4096U);
    v.ny = dimension(params.ny, 4096U);
    v.nz = dimension(params.nz, 1024U);
    if (params.nx == kMaximumCode) {
        v.ny = 1U;
        v.nz = 1U;
    } else if (params.ny == kMaximumCode) {
        v.nx = 1U;
        v.nz = 1U;
    } else if (params.nz == kMaximumCode) {
        v.nx = 1U;
        v.ny = 1U;
    } else {
        v.ny = std::min(v.ny, std::max(1U, kSampleBudget / v.nx));
        v.nz = std::min(v.nz, std::max(1U, kSampleBudget / (v.nx * v.ny)));
    }
    v.bsq = (params.flags & kFlagBsq) != 0U;
    v.periodic = (params.flags & kFlagPeriodic) != 0U && !v.bsq;
    const unsigned kind = (params.flags >> kFlagKindShift) & 3U;
    v.absolute = kind != 1U;
    v.relative = kind != 0U;
    v.absolute_band_dependent = (params.flags & kFlagAbsoluteBandDependent) != 0U;
    v.relative_band_dependent = (params.flags & kFlagRelativeBandDependent) != 0U;
    v.depth = 1U + params.depth % v.nz;
    v.period = params.period % 10U;
    const unsigned limit_depth = std::min(v.dynamic_range - 1U, 16U);
    v.absolute_bits = 1U + params.absolute_bits % limit_depth;
    v.relative_bits = 1U + params.relative_bits % limit_depth;
    v.umax = 8U + params.umax % 25U;
    v.gamma0 = 1U + params.gamma0 % 8U;
    const unsigned low = std::max(4U, v.gamma0 + 1U);
    v.gamma_star = low + params.gamma_star % (12U - low);
    v.word = 1U + params.word % 8U;
    return v;
}

enum class Kind : std::uint8_t { Small, Run, Top, Shifted, Literal };
inline constexpr unsigned kKindCount = 5;
inline constexpr unsigned kMaxArg = 50; ///< the largest arg that every kind can hold

/// One record of the tail.
struct Record {
    Kind kind = Kind::Small;
    std::uint8_t arg = 0;
    std::uint32_t operand = 0; ///< the byte of Run and Shifted, the four bytes of Literal
    bool operator==(const Record &) const = default;
};

/// @param[in] kind a record kind.
/// @return the number of operand bytes.
[[nodiscard]] inline std::size_t operand_size(Kind kind) {
    if (kind == Kind::Literal) {
        return 4;
    }
    return kind == Kind::Run || kind == Kind::Shifted ? 1 : 0;
}

struct Header {
    Params params;
    std::uint8_t mode = 0;
    std::uint64_t seed = 0;
    bool operator==(const Header &) const = default;
};

struct Input {
    Header header;
    std::vector<Record> records;
    bool operator==(const Input &) const = default;
};

/// @param[in] data the input.
/// @return the parameter record at its start.
[[nodiscard]] inline Params parse_params(std::span<const std::uint8_t> data) {
    const auto byte = [&data](const Field &f) {
        return static_cast<std::uint8_t>(get(data, 0, f));
    };
    const auto word = [&data](const Field &f) {
        return static_cast<std::uint16_t>(get(data, 0, f));
    };
    return Params{.d = byte(kD),
                  .nx = word(kNx),
                  .ny = word(kNy),
                  .nz = word(kNz),
                  .flags = byte(kFlags),
                  .depth = word(kDepth),
                  .period = byte(kPeriod),
                  .absolute_bits = byte(kAbsoluteBits),
                  .relative_bits = byte(kRelativeBits),
                  .umax = byte(kUmax),
                  .gamma0 = byte(kGamma0),
                  .gamma_star = byte(kGammaStar),
                  .word = byte(kWord)};
}

/// @param[in,out] out receives the parameter record at its start.
/// @param[in] p the fields.
inline void put_params(std::vector<std::uint8_t> &out, const Params &p) {
    put(out, 0, kD, p.d);
    put(out, 0, kNx, p.nx);
    put(out, 0, kNy, p.ny);
    put(out, 0, kNz, p.nz);
    put(out, 0, kFlags, p.flags);
    put(out, 0, kDepth, p.depth);
    put(out, 0, kPeriod, p.period);
    put(out, 0, kAbsoluteBits, p.absolute_bits);
    put(out, 0, kRelativeBits, p.relative_bits);
    put(out, 0, kUmax, p.umax);
    put(out, 0, kGamma0, p.gamma0);
    put(out, 0, kGammaStar, p.gamma_star);
    put(out, 0, kWord, p.word);
}

/// Parses any byte string.
///
/// @param[in] data the input, possibly empty.
/// @return the header and the records.
[[nodiscard]] inline Input parse(std::span<const std::uint8_t> data) {
    Input in;
    in.header.params = parse_params(data);
    in.header.mode = static_cast<std::uint8_t>(get(data, kParamsSize, kMode));
    in.header.seed = get(data, kParamsSize, kSeed);
    std::size_t at = tail_region(data.size(), kHeaderSize).start;
    while (at < data.size() && in.records.size() < kMaxRecords) {
        Record record;
        record.kind = static_cast<Kind>(data[at] % kKindCount);
        record.arg = static_cast<std::uint8_t>(data[at] / kKindCount);
        ++at;
        const std::size_t size = operand_size(record.kind);
        for (std::size_t i = 0; i < size && at < data.size(); ++i, ++at) {
            record.operand |= std::uint32_t{data[at]} << (8U * i);
        }
        in.records.push_back(record);
    }
    return in;
}

/// @param[in] in an input with at most kMaxRecords records, arguments at most kMaxArg and
///            operands that fit their size.
/// @return the bytes of the input file.
[[nodiscard]] inline std::vector<std::uint8_t> serialize(const Input &in) {
    require(in.records.size() <= kMaxRecords);
    std::vector<std::uint8_t> out;
    put_params(out, in.header.params);
    put(out, kParamsSize, kMode, in.header.mode);
    put(out, kParamsSize, kSeed, in.header.seed);
    for (const Record &record : in.records) {
        require(record.arg <= kMaxArg);
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned>(record.kind) +
                                                kKindCount * record.arg));
        const std::size_t size = operand_size(record.kind);
        require(size == 4 || (record.operand >> (8U * size)) == 0U);
        for (std::size_t i = 0; i < size; ++i) {
            out.push_back(static_cast<std::uint8_t>(record.operand >> (8U * i)));
        }
    }
    return out;
}

/// Hands out the values of the sequence that the records stand for.
class ValueSource {
  public:
    /// @param[in] records the records; they must outlive the source.
    explicit ValueSource(const std::vector<Record> &records) : records_(records) {}

    /// @param[in] width the number of bits of the slot, 1 to 32.
    /// @return the next value, below 2^width.
    [[nodiscard]] std::uint32_t next(unsigned width) {
        if (records_.empty()) {
            return 0U;
        }
        const Record &record = records_[at_];
        const std::uint64_t top = (std::uint64_t{1} << width) - 1U;
        const std::uint64_t value = value_of(record, top);
        const std::uint32_t times =
            record.kind == Kind::Run ? (record.operand + 1U) * (1U + record.arg / 16U) : 1U;
        if (++used_ >= times) {
            used_ = 0U;
            at_ = (at_ + 1U) % records_.size();
        }
        return static_cast<std::uint32_t>(value);
    }

  private:
    [[nodiscard]] static std::uint64_t value_of(const Record &record, std::uint64_t top) {
        switch (record.kind) {
        case Kind::Small:
            return std::min<std::uint64_t>(record.arg, top);
        case Kind::Run:
            return std::min<std::uint64_t>(record.arg % 16U, top);
        case Kind::Top:
            return record.arg <= top ? top - record.arg : 0U;
        case Kind::Shifted:
            return std::min(std::uint64_t{record.operand} << (record.arg % 32U), top);
        case Kind::Literal:
            break;
        }
        return record.operand % (top + 1U);
    }

    const std::vector<Record> &records_;
    std::size_t at_ = 0;
    std::uint32_t used_ = 0;
};

} // namespace inputfmt::hybrid_sequence

#endif // CCSDS123X0B2_FUZZ_FORMAT_HYBRID_SEQUENCE_HPP
