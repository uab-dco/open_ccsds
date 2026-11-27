// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Generator of the hand-made cases of the hybrid coder harnesses. Every claim of a description
// that can be checked is checked here: the parameters that a case stands for; with the reference
// model, the codes that a sequence reaches; and with the library, the status that a stream for
// the decoder gives. The expected statuses follow from the text: the invalid streams are built
// bit by bit, in the order of compression, each breaking one thing that a compressor guarantees.
// Tool code: the STL is used freely.
//
//   ccsds123x0b2_gen_hybrid_samples <sample dir> <inventory file>
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/hybrid_decoder.hpp>

#include "../fuzz/format_hybrid_decoder.hpp"
#include "../fuzz/format_hybrid_sequence.hpp"
#include "../fuzz/format_hybrid_tables.hpp"
#include "../fuzz/hybrid_reference.hpp"
#include "../fuzz/hybrid_support.hpp"
#include "gen_support.hpp"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace {

namespace sequence = inputfmt::hybrid_sequence;
using ccsds123::Status;
using gen::num;
using inputfmt::require;
using sequence::Kind;
using sequence::Record;
using Records = std::vector<Record>;
using Bytes = std::vector<std::uint8_t>;
/// Characters of bits or of input symbols, the string type of the reference model.
using Bits = testing123::String;

/// The parameters of a case, by their meaning.
struct Spec {
    unsigned d = 16;
    std::uint32_t nx = 1;
    std::uint32_t ny = 1;
    std::uint32_t nz = 1;
    bool bsq = false;
    bool periodic = false;
    unsigned limits = 0; ///< 0 absolute, 1 relative, 2 both
    bool absolute_dependent = false;
    bool relative_dependent = false;
    std::uint32_t depth = 1;
    unsigned period = 0;
    unsigned da = 1;
    unsigned dr = 1;
    unsigned umax = 18;
    unsigned gamma0 = 1;
    unsigned gamma_star = 6;
    unsigned word = 1;
    std::uint8_t mode = 0;  ///< how the initial accumulators are chosen
    std::uint64_t seed = 0; ///< their seed
};

/// @return the raw parameter fields that stand for the spec, checked to do so.
sequence::Params raw(const Spec &s) {
    const auto dimension = [](std::uint32_t value) {
        return value == 65536U ? sequence::kMaximumCode : static_cast<std::uint16_t>(value - 1U);
    };
    sequence::Params p;
    p.d = static_cast<std::uint8_t>(s.d - 2U);
    p.nx = dimension(s.nx);
    p.ny = dimension(s.ny);
    p.nz = dimension(s.nz);
    p.flags = static_cast<std::uint8_t>(
        (s.bsq ? sequence::kFlagBsq : 0U) | (s.periodic ? sequence::kFlagPeriodic : 0U) |
        (s.limits << sequence::kFlagKindShift) |
        (s.absolute_dependent ? sequence::kFlagAbsoluteBandDependent : 0U) |
        (s.relative_dependent ? sequence::kFlagRelativeBandDependent : 0U));
    p.depth = static_cast<std::uint16_t>(s.depth - 1U);
    p.period = static_cast<std::uint8_t>(s.period);
    p.absolute_bits = static_cast<std::uint8_t>(s.da - 1U);
    p.relative_bits = static_cast<std::uint8_t>(s.dr - 1U);
    p.umax = static_cast<std::uint8_t>(s.umax - 8U);
    p.gamma0 = static_cast<std::uint8_t>(s.gamma0 - 1U);
    p.gamma_star = static_cast<std::uint8_t>(s.gamma_star - std::max(4U, s.gamma0 + 1U));
    p.word = static_cast<std::uint8_t>(s.word - 1U);
    const sequence::Values v = sequence::values_of(p);
    require(v.dynamic_range == s.d && v.nx == s.nx && v.ny == s.ny && v.nz == s.nz);
    require(v.bsq == s.bsq && v.periodic == s.periodic && v.depth == s.depth);
    require(!s.periodic || (v.period == s.period && v.absolute == (s.limits != 1U) &&
                            v.relative == (s.limits != 0U)));
    require(v.absolute_bits == s.da && v.relative_bits == s.dr && v.umax == s.umax);
    require(v.gamma0 == s.gamma0 && v.gamma_star == s.gamma_star && v.word == s.word);
    return p;
}

Record record_of(Kind kind, unsigned arg, std::uint32_t operand = 0) {
    return Record{.kind = kind, .arg = static_cast<std::uint8_t>(arg), .operand = operand};
}
Record small(unsigned value) { return record_of(Kind::Small, value); }
Record top(unsigned below = 0) { return record_of(Kind::Top, below); }
Record shifted(unsigned byte, unsigned shift) { return record_of(Kind::Shifted, shift, byte); }
Record literal(std::uint32_t value) { return record_of(Kind::Literal, 0U, value); }

/// @return a record for `times` copies of `value`: value at most 15, times a multiple of the
///         factor 1, 2 or 3 that brings it to at most 256 of them (value at most 2 with 4).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a value and how often
Record run(unsigned value, unsigned times) {
    for (unsigned factor = 1; factor <= 4U; ++factor) {
        const unsigned arg = value + 16U * (factor - 1U);
        if (arg <= sequence::kMaxArg && times % factor == 0U && times / factor <= 256U) {
            return record_of(Kind::Run, arg, times / factor - 1U);
        }
    }
    require(false);
    return {};
}

/// A fixed linear congruential generator, so that the cases never change by accident.
class Pseudo {
  public:
    explicit Pseudo(std::uint64_t seed) : state_(seed) {}
    std::uint32_t next() {
        state_ = state_ * 6364136223846793005U + 1442695040888963407U;
        return static_cast<std::uint32_t>(state_ >> 32U);
    }

  private:
    std::uint64_t state_;
};

/// @return `count` literal records of pseudo-random 32-bit values.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): test data generator
Records noise(std::uint64_t seed, unsigned count) {
    Pseudo pseudo(seed);
    Records records;
    for (unsigned i = 0; i < count; ++i) {
        records.push_back(literal(pseudo.next()));
    }
    return records;
}

/// @return `count` values with a geometric distribution of mean about mean_1024 / 1024, and now
///         and then a value above `limit`.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): test data generator
Records geometric(std::uint64_t seed, unsigned count, std::uint32_t mean_1024, unsigned limit,
                  unsigned escape_every) {
    Pseudo pseudo(seed);
    Records records;
    const std::uint64_t more = (std::uint64_t{mean_1024} << 16U) / (1024U + mean_1024);
    for (unsigned i = 0; i < count; ++i) {
        unsigned value = 0;
        while (value < 40U && (pseudo.next() >> 16U) < more) {
            ++value;
        }
        if (escape_every != 0U && i % escape_every == escape_every - 1U) {
            value = limit + 1U + pseudo.next() % 4U;
        }
        records.push_back(small(value));
    }
    return records;
}

/// What the reference model did with a case.
struct Run {
    Bits bits; ///< the body with its fill bits
    unsigned high_entropy = 0;
    unsigned longest_k = 0;
    unsigned escapes = 0;
    unsigned rescales = 0;
    std::array<unsigned, 16> low_entropy = {};
};

hybrid_test::Setup setup_of(const Spec &s) {
    return hybrid_test::make_setup(sequence::values_of(raw(s)));
}

Run model_run(const Spec &s, const Records &records) {
    const hybrid_test::Setup setup = setup_of(s);
    const reference_hybrid::Parameters parameters{.nx = s.nx,
                                                  .nz = s.nz,
                                                  .d = s.d,
                                                  .da = s.da,
                                                  .dr = s.dr,
                                                  .umax = s.umax,
                                                  .gamma_star = s.gamma_star,
                                                  .gamma0 = s.gamma0};
    reference_hybrid::Encoder model(parameters,
                                    hybrid_test::make_initial_accumulators(setup, s.mode, s.seed));
    for (const ccsds123::Symbol &symbol : hybrid_test::make_symbols(setup, records)) {
        model.encode(symbol);
    }
    model.finish();
    model.fill(s.word);
    return Run{.bits = model.bits,
               .high_entropy = model.high_entropy_count,
               .longest_k = model.longest_k,
               .escapes = model.escape_count,
               .rescales = model.rescale_count,
               .low_entropy = model.low_entropy_count};
}

/// Adds a case of the two harnesses that take parameters and values.
void add_sequence(gen::Inventory &inventory, const std::string &folder,
                  const std::string &description, const Spec &spec, const Records &records) {
    const sequence::Input in{.header = {.params = raw(spec), .mode = spec.mode, .seed = spec.seed},
                             .records = records};
    const Bytes bytes = sequence::serialize(in);
    require(sequence::parse(bytes) == in);
    inventory.add("fuzz_hybrid_roundtrip", folder, description, bytes);
    inventory.add("fuzz_hybrid_reference", folder, description, bytes);
}

void add_basic(gen::Inventory &inventory) {
    add_sequence(inventory, "basic", "one sample, D=2, value 0: the tail repeats Sigma(0)=0",
                 {.d = 2}, {});
    add_sequence(inventory, "basic", "one sample, D=32, largest value and initial accumulator",
                 {.d = 32, .umax = 32, .gamma0 = 8, .gamma_star = 11, .word = 8, .mode = 1},
                 {top()});
    add_sequence(inventory, "basic", "two samples: one step of the statistics",
                 {.nx = 2, .mode = 2, .seed = 40}, {small(5), small(7)});
    add_sequence(inventory, "basic", "all four values of D=2 over two bands, BIP order",
                 {.d = 2, .nx = 9, .ny = 7, .nz = 2, .depth = 2, .mode = 3, .seed = 77},
                 noise(1, 126));
    add_sequence(inventory, "basic", "D=8, 5 x 6 x 4, pseudo-random values",
                 {.d = 8, .nx = 5, .ny = 6, .nz = 4, .mode = 3, .seed = 5}, noise(2, 120));
}

void add_dynamic_range(gen::Inventory &inventory) {
    for (const unsigned d : {2U, 3U, 4U, 5U, 8U, 16U, 17U, 24U, 31U, 32U}) {
        const Records records = {
            top(),      run(0, 20), top(1), small(1), literal(d),          shifted(1, d - 1U),
            run(0, 30), top(),      top(),  small(3), literal(0x9E3779B9U)};
        add_sequence(
            inventory, "dynamic_range", "D=" + num(d) + ": extreme values among zeros, 40 x 5 x 3",
            {.d = d, .nx = 40, .ny = 5, .nz = 3, .depth = 2, .mode = 3, .seed = d}, records);
    }
}

/// One case per low-entropy code: the initial accumulator lies in the range of the code and the
/// values keep the mean there.
void add_low_entropy(gen::Inventory &inventory) {
    for (unsigned code = 0; code < 16U; ++code) {
        // The middle of the range of Sigma 2^14 / Gamma of the code.
        const std::uint64_t high = reference_hybrid::kThreshold[code];
        const std::uint64_t low = code == 15U ? 0U : reference_hybrid::kThreshold[code + 1U];
        const std::uint64_t middle = (high + low) / 2U;
        const Spec spec{.nx = 64,
                        .ny = 32,
                        .gamma0 = 8,
                        .gamma_star = 9,
                        .mode = 2,
                        .seed = (middle * 256U) >> 14U};
        const unsigned limit = reference_hybrid::kLimit[code];
        const Records records =
            geometric(100U + code, 2048, static_cast<std::uint32_t>(middle >> 6U), limit,
                      code >= 13U ? 701U : 61U);
        const Run result = model_run(spec, records);
        require(result.low_entropy[code] > 20U && result.escapes > 0U && result.rescales > 0U);
        add_sequence(inventory, "low_entropy",
                     "values around the range of code " + num(code) + ", with escapes", spec,
                     records);
    }
    // Zeros only keep the accumulator at 0, so that code 15 takes every index: 255 of them fill
    // its input codeword 0^256 but for one, and the flush word is the longest prefix.
    for (const unsigned count : {255U, 256U, 257U}) {
        const Spec spec{.nx = count + 1U, .gamma_star = 4};
        require(model_run(spec, {}).low_entropy[15] == count);
        add_sequence(inventory, "low_entropy",
                     num(count) + " zeros for code 15, around its codeword 0^256", spec, {});
    }
    const Spec runs{.nx = 256, .ny = 4, .gamma_star = 11};
    add_sequence(
        inventory, "low_entropy", "long runs of zeros between single ones", runs,
        {run(0, 300), small(1), run(0, 270), small(1), run(0, 90), small(2), run(0, 45), small(1)});
}

/// Sigma 2^14 = Gamma T_i, where "<" and "<=" differ, is only reachable for code 3, whose
/// threshold 128672 is 32 times 4021: with Gamma = 512 m and Sigma = 4021 m, m = 1 to 3. (The
/// other thresholds, T0 included, would need a counter of 2^11 or more.) With gamma0 = 8 and
/// gamma* = 11, Gamma(t) = 256 + t up to t = 1791, and zeros keep Sigma at Sigma(0), so index
/// t = 512 m - 256 meets the boundary when Sigma(0) = 4021 m - 4 delta(t).
void add_threshold_boundaries(gen::Inventory &inventory) {
    constexpr unsigned kDelta = 7U; // above L_3 = 6, an input symbol of code 2, which has L = 8
    for (unsigned m = 1; m <= 3U; ++m) {
        const unsigned t = 512U * m - 256U;
        for (unsigned below = 0; below <= 1U; ++below) {
            const Spec spec{.nx = t + 1U,
                            .gamma0 = 8,
                            .gamma_star = 11,
                            .mode = 2,
                            .seed = 4021U * m - 4U * kDelta - below};
            Records records;
            for (unsigned left = t; left > 0U;) {
                const unsigned count = left < 768U ? left : 768U;
                records.push_back(run(0, count));
                left -= count;
            }
            records.push_back(small(kDelta));
            // The last index goes to code 2 on the boundary, and to code 3 one below it.
            const Run whole = model_run(spec, records);
            Spec shorter = spec;
            shorter.nx = t;
            const Run without = model_run(shorter, records);
            const unsigned code = below == 0U ? 2U : 3U;
            require(whole.low_entropy[code] == without.low_entropy[code] + 1U);
            add_sequence(inventory, "boundaries",
                         "Sigma 2^14 " + std::string(below == 0U ? "equals" : "just below") +
                             " Gamma T3 at Gamma=" + num(std::uint64_t{512} * m) + ": code " +
                             num(code),
                         spec, records);
        }
    }
}

void add_high_entropy(gen::Inventory &inventory) {
    // Constant values 2^e drive the mean to 2^e, and with it k.
    for (unsigned exponent = 4; exponent < 32U; exponent += 3) {
        const Spec spec{.d = 32, .nx = 50, .mode = 2, .seed = std::uint64_t{1} << exponent};
        const Records records = {shifted(1, exponent), shifted(1, exponent), small(0),
                                 shifted(3, exponent)};
        require(model_run(spec, records).high_entropy > 10U);
        add_sequence(inventory, "high_entropy", "D=32, values near 2^" + num(exponent), spec,
                     records);
    }
    const Spec largest{.d = 32, .nx = 200, .gamma0 = 8, .gamma_star = 11, .mode = 1};
    require(model_run(largest, {top()}).longest_k == 30U);
    add_sequence(inventory, "high_entropy",
                 "D=32, largest values: k = D - 2 = 30 and the widest accumulator, 45 bits",
                 largest, {top()});
    // With D = 3 or 4 the bound max(D - 2, 2) leaves only k = 2; for D = 3 it is above D - 2.
    for (const unsigned d : {3U, 4U}) {
        const Spec spec{.d = d, .nx = 80, .mode = 1};
        require(model_run(spec, {top()}).high_entropy > 40U);
        add_sequence(inventory, "high_entropy",
                     "D=" + num(d) + ", largest values: high entropy with k = 2", spec, {top()});
    }
    for (const unsigned umax : {8U, 9U, 17U, 31U, 32U}) {
        // A large value among small ones passes the unary limit.
        add_sequence(inventory, "high_entropy",
                     "unary length limit " + num(umax) + " passed by large values",
                     {.nx = 60, .umax = umax, .mode = 2, .seed = 200},
                     {small(20), small(22), top(), small(25), shifted(1, 12), small(30)});
        // Exactly Umax - 1 and Umax zeros, with the escape symbol of a low-entropy code.
        add_sequence(
            inventory, "high_entropy",
            "residual of an escape at the unary length limit " + num(umax),
            {.nx = 60, .umax = umax, .gamma0 = 8, .gamma_star = 11, .mode = 2, .seed = 256},
            {small(0), small(0), literal(umax), run(0, 20), literal(umax + 1U), run(0, 20),
             literal(umax + 2U), run(0, 20)});
    }
}

void add_statistics(gen::Inventory &inventory) {
    for (unsigned gamma0 = 1; gamma0 <= 8U; ++gamma0) {
        const unsigned low = std::max(4U, gamma0 + 1U);
        add_sequence(inventory, "statistics",
                     "gamma0=" + num(gamma0) + " with the smallest gamma*=" + num(low),
                     {.d = 12,
                      .nx = 300,
                      .nz = 2,
                      .gamma0 = gamma0,
                      .gamma_star = low,
                      .mode = 3,
                      .seed = gamma0},
                     geometric(gamma0, 97, 4096, 12, 13));
    }
    add_sequence(inventory, "statistics",
                 "gamma*=4, rescaled every 8 steps, odd and even accumulators",
                 {.d = 10, .nx = 7, .ny = 40, .gamma_star = 4, .mode = 1}, noise(3, 280));
    add_sequence(inventory, "statistics", "gamma*=11 with gamma0=1 past two rescalings",
                 {.d = 6, .nx = 128, .ny = 28, .gamma_star = 11}, geometric(9, 128, 2048, 12, 0));
    // The final accumulator is written in two parts when it is wider than 32 bits.
    for (const unsigned d : {21U, 22U, 23U}) {
        add_sequence(inventory, "statistics", "final accumulators of " + num(2U + d + 9U) + " bits",
                     {.d = d, .nx = 20, .nz = 3, .gamma_star = 9, .mode = 1}, {top(), small(2)});
    }
}

void add_orders_and_limits(gen::Inventory &inventory) {
    for (unsigned word = 1; word <= 8U; ++word) {
        add_sequence(inventory, "orders", "output word of " + num(word) + " bytes",
                     {.d = 9,
                      .nx = 11,
                      .ny = 3,
                      .nz = 2,
                      .word = word,
                      .mode = 2,
                      .seed = std::uint64_t{100} * word},
                     noise(word, 20));
    }
    const Spec base{.d = 14, .nx = 6, .ny = 9, .nz = 7, .mode = 3, .seed = 11};
    for (const std::uint32_t depth : {1U, 3U, 7U}) {
        Spec spec = base;
        spec.depth = depth;
        add_sequence(inventory, "orders", "BI order with interleaving depth " + num(depth), spec,
                     geometric(depth, 99, 3000, 8, 11));
    }
    Spec bsq = base;
    bsq.bsq = true;
    add_sequence(inventory, "orders", "BSQ order, seven bands sharing the active prefixes", bsq,
                 geometric(8, 99, 3000, 8, 11));
    for (unsigned limits = 0; limits < 3U; ++limits) {
        for (unsigned dependent = 0; dependent < 4U; ++dependent) {
            Spec spec = base;
            spec.periodic = true;
            spec.limits = limits;
            spec.absolute_dependent = (dependent & 1U) != 0U;
            spec.relative_dependent = (dependent & 2U) != 0U;
            spec.period = dependent;
            spec.depth = 2;
            spec.da = 1U + 4U * limits;
            spec.dr = 13U - 4U * limits;
            add_sequence(inventory, "periodic_limits",
                         "kinds " + num(limits) + " band dependence " + num(dependent) +
                             " period exponent " + num(dependent),
                         spec, noise(20U + limits * 4U + dependent, 77));
        }
    }
    add_sequence(inventory, "periodic_limits", "DA = DR = 16, the widest limits, every frame",
                 {.d = 32,
                  .nx = 3,
                  .ny = 10,
                  .nz = 4,
                  .periodic = true,
                  .limits = 2,
                  .absolute_dependent = true,
                  .relative_dependent = true,
                  .da = 16,
                  .dr = 16,
                  .mode = 3,
                  .seed = 3},
                 {top(), small(0), literal(0x12345678U)});
    add_sequence(inventory, "periodic_limits", "D=2: DA = DR = 1, period 2^9 over 600 frames",
                 {.d = 2, .nx = 2, .ny = 600, .periodic = true, .limits = 2, .period = 9},
                 {small(1), small(0), run(0, 40), top()});
}

void add_extremes(gen::Inventory &inventory) {
    add_sequence(inventory, "extreme", "NX = 65536, NY = NZ = 1", {.nx = 65536, .gamma_star = 11},
                 {run(0, 768), small(3), top(), run(1, 40)});
    add_sequence(inventory, "extreme", "NY = 65536, NX = NZ = 1",
                 {.d = 32, .ny = 65536, .umax = 32, .gamma_star = 4, .word = 8, .mode = 1},
                 {top(), run(0, 700), literal(0x80000000U), small(1), run(0, 600)});
    add_sequence(inventory, "extreme", "NZ = 65536, D = 32: 65536 final accumulators of 45 bits",
                 {.d = 32,
                  .nz = 65536,
                  .depth = 65536,
                  .gamma0 = 8,
                  .gamma_star = 11,
                  .word = 7,
                  .mode = 3,
                  .seed = 123},
                 noise(4, 100));
    add_sequence(inventory, "extreme", "NZ = 65536 in BSQ order, D = 2",
                 {.d = 2, .nz = 65536, .bsq = true, .gamma_star = 4}, noise(5, 100));
    add_sequence(inventory, "extreme",
                 "NZ = 65536 with both kinds of band-dependent periodic limits",
                 {.nz = 65536,
                  .periodic = true,
                  .limits = 2,
                  .absolute_dependent = true,
                  .relative_dependent = true,
                  .depth = 1,
                  .da = 3,
                  .dr = 15},
                 noise(6, 64));
}

// ------------------------------------------------------------------------------------------------
// Streams for the decoder

/// @return the status that the library decoder gives for a stream.
Status decode_status(const Spec &spec, const Bytes &stream) {
    const hybrid_test::Setup setup = setup_of(spec);
    ccsds123::SequenceCursor cursor(setup.sequence);
    std::vector<std::uint32_t> values(static_cast<std::size_t>(cursor.length()));
    std::vector<std::uint64_t> accumulators(setup.image.nz);
    ccsds123::HybridDecoder decoder;
    require(decoder.init(setup.image, setup.predictor.fidelity, setup.encoding,
                         ccsds123::ArrayView<std::uint64_t>(accumulators.data(),
                                                            accumulators.size())) == Status::Ok);
    testing123::SimpleBackwardBitSource source(stream);
    return ccsds123::decode_body_backward(
        cursor, decoder, source, ccsds123::ArrayView<std::uint32_t>(values.data(), values.size()));
}

/// @return the bits as bytes, with zeros after the last bit up to the next byte.
Bytes pack(const Bits &bits) {
    Bytes bytes((bits.size() + 7U) / 8U, 0U);
    for (std::size_t i = 0; i < bits.size(); ++i) {
        if (bits[i] == '1') {
            bytes[i / 8U] = static_cast<std::uint8_t>(bytes[i / 8U] | (0x80U >> (i % 8U)));
        }
    }
    return bytes;
}

void add_stream(gen::Inventory &inventory, const std::string &folder,
                const std::string &description, const Spec &spec, const Bytes &stream) {
    const inputfmt::hybrid_decoder::Input in{.params = raw(spec), .stream = stream};
    const Bytes bytes = inputfmt::hybrid_decoder::serialize(in);
    require(inputfmt::hybrid_decoder::parse(bytes) == in);
    inventory.add("fuzz_hybrid_decoder", folder, description, bytes);
}

/// Adds a stream, checking that the decoder gives the status that the description names.
void add_checked(gen::Inventory &inventory, const std::string &folder,
                 const std::string &description, const Spec &spec, const Bytes &stream,
                 Status expected) {
    require(decode_status(spec, stream) == expected);
    add_stream(inventory, folder, description, spec, stream);
}

/// The streams of one sequence: intact, cut and damaged.
void add_streams_of(gen::Inventory &inventory, const std::string &name, const Spec &spec,
                    const Records &records) {
    const Bytes stream = pack(model_run(spec, records).bits);
    add_checked(inventory, "valid", name, spec, stream, Status::Ok);
    Bytes longer = {0xFFU, 0x00U, 0x5AU};
    longer.insert(longer.end(), stream.begin(), stream.end());
    add_checked(inventory, "valid", name + ", with three bytes in front", spec, longer, Status::Ok);
    const Bytes cut(stream.begin() + 1, stream.end());
    add_checked(inventory, "truncated", name + " without its first byte", spec, cut,
                Status::TruncatedData);
    Pseudo pseudo(spec.seed + stream.size());
    for (unsigned i = 0; i < 4U; ++i) {
        Bytes damaged = stream;
        const std::size_t bit = pseudo.next() % (8U * stream.size());
        damaged[bit / 8U] = static_cast<std::uint8_t>(damaged[bit / 8U] ^ (0x80U >> (bit % 8U)));
        add_stream(inventory, "damaged", name + " with bit " + num(bit) + " inverted", spec,
                   damaged);
    }
    const Bytes shortened(stream.begin(), stream.end() - 1);
    add_stream(inventory, "damaged", name + " without its last byte", spec, shortened);
}

void add_streams_of_sequences(gen::Inventory &inventory) {
    add_streams_of(inventory, "D=8 BI image",
                   {.d = 8, .nx = 8, .ny = 8, .nz = 3, .depth = 3, .mode = 2, .seed = 9},
                   geometric(31, 192, 1500, 6, 23));
    add_streams_of(inventory, "low entropy with rescaling",
                   {.nx = 400, .gamma_star = 4, .mode = 2, .seed = 1},
                   geometric(32, 400, 100, 2, 97));
    add_streams_of(inventory, "zeros through code 15", {.nx = 600, .gamma_star = 11, .word = 4},
                   {});
    add_streams_of(inventory, "D=32 high entropy, 45-bit accumulators",
                   {.d = 32,
                    .nx = 30,
                    .nz = 2,
                    .umax = 8,
                    .gamma0 = 8,
                    .gamma_star = 11,
                    .word = 8,
                    .mode = 1},
                   {top(), small(0), literal(0xDEADBEEFU), shifted(7, 20)});
    add_streams_of(inventory, "periodic limits",
                   {.d = 12,
                    .nx = 10,
                    .ny = 12,
                    .nz = 3,
                    .periodic = true,
                    .limits = 2,
                    .relative_dependent = true,
                    .period = 1,
                    .da = 11,
                    .dr = 2,
                    .mode = 3,
                    .seed = 8},
                   geometric(33, 150, 5000, 4, 7));
    add_streams_of(inventory, "BSQ, D=2",
                   {.d = 2, .nx = 30, .ny = 3, .nz = 4, .bsq = true, .gamma_star = 5},
                   noise(34, 100));
}

/// @return the compressed image tail: the flush words of the 16 codes for the given active
///         prefixes (absent: the null one), the final accumulators and the one bit.
Bits tail(const Spec &spec, const std::vector<std::uint64_t> &accumulators,
          const std::map<unsigned, Bits> &prefixes = {}) {
    Bits bits;
    for (unsigned code = 0; code < 16U; ++code) {
        const auto found = prefixes.find(code);
        const auto *word = reference_hybrid::tables().flush[code].find(
            found == prefixes.end() ? Bits() : found->second);
        require(word != nullptr);
        bits += word->second;
    }
    for (const std::uint64_t value : accumulators) {
        bits += reference_hybrid::binary(value, 2U + spec.d + spec.gamma_star);
    }
    return bits + "1";
}

/// @return the output codeword of an input codeword.
Bits codeword(unsigned code, const Bits &input) {
    const auto *word = reference_hybrid::tables().code[code].find(input);
    require(word != nullptr);
    return word->second;
}

/// Adds a stream given as its bits to the folder of the hand-made invalid streams (and of the
/// valid ones that they are close to).
void add_bits(gen::Inventory &inventory, const std::string &description, const Spec &spec,
              const Bits &bits, Status expected) {
    add_checked(inventory, "invalid", description, spec, pack(bits), expected);
}

/// Broken tails and fill bits. All have NZ = 1.
void add_invalid_tails(gen::Inventory &inventory) {
    using reference_hybrid::binary;
    const Status invalid = Status::InvalidCodedData;
    const Spec one{.d = 8};
    const auto add = [&inventory](const std::string &description, const Spec &spec,
                                  const Bits &bits, Status expected) {
        add_bits(inventory, description, spec, bits, expected);
    };

    add_checked(inventory, "invalid", "empty stream", one, {}, Status::TruncatedData);
    add_checked(inventory, "invalid", "one zero byte: no one bit among the last 8 B bits", one,
                {0x00U}, invalid);
    add_checked(inventory, "invalid", "B=2: sixteen fill zeros after a one bit",
                {.d = 8, .word = 2}, {0x01U, 0x00U, 0x00U}, invalid);

    const Bits smallest = binary(0, 8) + tail(one, {0});
    add("smallest valid image, as the base of the next ones", one, smallest, Status::Ok);
    // The same body, moved by zeros in front (which nobody reads) so that its one bit ends a
    // byte, and then a whole byte of fill: one fill bit too many for B = 1.
    const Bits aligned = Bits((8U - smallest.size() % 8U) % 8U, '0') + smallest;
    add("exactly 8 B = 8 fill zeros after a complete body", one, aligned + Bits(8, '0'), invalid);
    // pack() completes the last byte with zeros: a length of 1 more than whole bytes gets 7.
    const Bits seven = Bits((9U - smallest.size() % 8U) % 8U, '0') + smallest;
    require(seven.size() % 8U == 1U);
    add("seven fill zeros after the same body, the most for B=1, valid", one, seven, Status::Ok);
    add("final accumulator equal to Gamma 2^(D + 2)", one,
        binary(0, 8) + tail(one, {std::uint64_t{2} << 10U}), invalid);
    add("one sample: Sigma(0) = 2^(D + gamma0), the first value out of range", one,
        binary(0, 8) + tail(one, {std::uint64_t{1} << 9U}), invalid);
    add("one sample: Sigma(0) = 2^(D + gamma0) - 1, the largest valid one", one,
        binary(0, 8) + tail(one, {(std::uint64_t{1} << 9U) - 1U}), Status::Ok);
    add("code 0 flushed with prefix 0 that no sample uses: a symbol is left over", one,
        binary(0, 8) + tail(one, {0}, {{0U, "0"}}), invalid);
    add("code 15 flushed with prefix 0^255 that no sample uses", one,
        binary(0, 8) + tail(one, {0}, {{15U, Bits(255, '0')}}), invalid);
    add("only the tail: delta(0) is missing", one, tail(one, {0}), Status::TruncatedData);
}

/// One broken guarantee per stream, in the coded samples. All have NZ = 1; with two samples,
/// gamma0 = 1 and gamma* = 6, Gamma(0) = 2 and Gamma(1) = 3.
void add_invalid_samples(gen::Inventory &inventory) {
    using reference_hybrid::binary;
    const Status invalid = Status::InvalidCodedData;
    const Spec two{.nx = 2};
    const auto add = [&inventory](const std::string &description, const Spec &spec,
                                  const Bits &bits, Status expected) {
        add_bits(inventory, description, spec, bits, expected);
    };

    // t = 1 with Sigma(1) = 0: low entropy, code 15, whose only digit is 0.
    add("delta(1) = 0 waiting in the flushed prefix of code 15, valid", two,
        binary(0, 16) + tail(two, {0}, {{15U, "0"}}), Status::Ok);
    add("codeword 0^256 for a single sample: 255 symbols are left over", two,
        binary(0, 16) + codeword(15, Bits(256, '0')) + tail(two, {0}), invalid);
    // X with residual 0 says delta = 1, and Sigma(0) = 0 - 4.
    add("accumulator that steps back below zero", two,
        binary(0, 16) + "1" + codeword(15, "X") + tail(two, {0}), invalid);

    // t = 1 with Sigma(1) = 3 * 1000: high entropy with k = 7, so a zero is 0000000 1.
    add("high-entropy zero with k=7, valid", two, binary(0, 16) + "00000001" + tail(two, {3000}),
        Status::Ok);

    // t = 1, D=16: the escape form of a GPO2 codeword with a value that has the other form.
    add("escape form of a reversed GPO2 codeword with the value 0", two,
        binary(0, 16) + binary(0, 16) + Bits(18, '0') + tail(two, {3000}), invalid);
    add("escape form of the residual with a value below Umax", two,
        binary(0, 16) + binary(17, 16) + Bits(18, '0') + codeword(15, "X") + tail(two, {0}),
        invalid);

    // D=4: high entropy with k = 2 and five groups of four: delta = 16.
    const Spec four{.d = 4, .nx = 2};
    add("high-entropy value of 2^D", four,
        binary(0, 4) +
            "00"
            "1"
            "0000" +
            tail(four, {150}),
        invalid);
    // D=3: Sigma(1) = 45 is in the range of code 0, whose digit 9 does not fit in 3 bits.
    const Spec three{.d = 3, .nx = 2};
    add("low-entropy digit of 2^D or more", three,
        binary(0, 3) + codeword(0, "9") + tail(three, {45}), invalid);

    // Sigma(1) just below Gamma(1) 2^(D + 2) and delta = 0 give Sigma(0) above its bound.
    add("accumulator that steps back to a value of Gamma 2^(D + 2) or more", two,
        binary(0, 16) + Bits(14, '0') + "1" + tail(two, {(std::uint64_t{3} << 18U) - 1U}), invalid);

    // gamma* = 4: the statistics are rescaled at t = 14. All accumulators are 0, so every index
    // is one of code 15; the rescaling bit 1 says the older accumulator was odd: 2 * 0 - 1.
    const Spec rescaled{.d = 8, .nx = 15, .gamma_star = 4};
    add("rescaling bit that makes the older accumulator negative", rescaled,
        binary(0, 8) + "1" + tail(rescaled, {0}, {{15U, Bits(14, '0')}}), invalid);
    add("rescaling bit 0 in the same place, valid", rescaled,
        binary(0, 8) + "0" + tail(rescaled, {0}, {{15U, Bits(14, '0')}}), Status::Ok);
}

// ------------------------------------------------------------------------------------------------
// The tables

/// @return walk bytes for a sequence of input symbols of a code, runs of zeros compressed.
Bytes walk_of(unsigned code, const Bits &symbols) {
    Bytes walk;
    std::size_t i = 0;
    while (i < symbols.size()) {
        std::size_t zeros = 0;
        while (i + zeros < symbols.size() && symbols[i + zeros] == '0' && zeros < 128U) {
            ++zeros;
        }
        if (zeros > 0U) {
            walk.push_back(
                static_cast<std::uint8_t>(inputfmt::hybrid_tables::kRunFlag | (zeros - 1U)));
            i += zeros;
            continue;
        }
        const char c = symbols[i];
        const unsigned limit = reference_hybrid::kLimit[code];
        const unsigned index = c == 'X'   ? limit + 1U
                               : c <= '9' ? static_cast<unsigned>(c - '0')
                                          : static_cast<unsigned>(c - 'A') + 10U;
        walk.push_back(static_cast<std::uint8_t>(index));
        ++i;
    }
    return walk;
}

/// @return the words of a table one after the other, at the end of the bytes.
Bytes concatenated(const std::vector<std::pair<Bits, Bits>> &entries) {
    Bits bits;
    for (const auto &entry : entries) {
        bits += entry.second;
    }
    bits.insert(0, (8U - bits.size() % 8U) % 8U, '0'); // zeros in front, not at the end
    return pack(bits);
}

void add_table_case(gen::Inventory &inventory, const std::string &folder,
                    const std::string &description, const inputfmt::hybrid_tables::Input &in) {
    const Bytes bytes = inputfmt::hybrid_tables::serialize(in);
    require(inputfmt::hybrid_tables::parse(bytes) == in);
    inventory.add("fuzz_hybrid_tables", folder, description, bytes);
}

/// One case per kind of damage and table, spread over the codes: the table builder of the
/// library must refuse each damaged copy, which the harness checks.
void add_damaged_tables(gen::Inventory &inventory) {
    using inputfmt::hybrid_tables::Damage;
    const std::array<const char *, inputfmt::hybrid_tables::kDamageCount> names = {
        "",
        "a bit of a codeword inverted",
        "a codeword one bit longer or shorter",
        "an input symbol replaced",
        "a row left out",
        "a row twice",
        "a run that starts one later",
        "a run that ends one later"};
    Pseudo pseudo(4242);
    for (unsigned damage = 1; damage < inputfmt::hybrid_tables::kDamageCount; ++damage) {
        for (unsigned table = 0; table < 2U; ++table) {
            for (unsigned i = 0; i < 4U; ++i) {
                const unsigned code = (damage * 5U + i * 4U + table) % 16U;
                // The runs and the replaced symbol need a row with symbols or a range; any row
                // will do for the others.
                add_table_case(inventory, "damaged_tables",
                               "code " + num(code) +
                                   (table == 0U ? " code table" : " flush table") + " with " +
                                   names[damage] + ", variant " + num(i),
                               {.code = static_cast<std::uint8_t>(code),
                                .damage = static_cast<std::uint8_t>(damage),
                                .table = static_cast<std::uint8_t>(table),
                                .row = static_cast<std::uint16_t>(pseudo.next()),
                                .position = static_cast<std::uint8_t>(i),
                                .choice = static_cast<std::uint8_t>(pseudo.next()),
                                .walk = {},
                                .bits = {}});
            }
        }
    }
}

/// @return the number of the row of a table that is written with these symbols and starts at
///         this r.
std::uint16_t row_of(const ccsds123::internal::annex_b::Table &table, const Bits &symbols,
                     unsigned first_run) {
    for (std::size_t i = 0; i < table.size; ++i) {
        if (table.rows[i].symbols == symbols && table.rows[i].first_run == first_run) {
            return static_cast<std::uint16_t>(i);
        }
    }
    require(false);
    return 0;
}

/// Damage chosen to reach each way in which the table builder refuses tables.
void add_aimed_damage(gen::Inventory &inventory) {
    using inputfmt::hybrid_tables::Damage;
    namespace annex_b = ccsds123::internal::annex_b;
    const auto add = [&inventory](const std::string &description, unsigned code, Damage damage,
                                  bool flush_table, std::uint16_t row, unsigned position,
                                  unsigned choice) {
        add_table_case(inventory, "damaged_tables", description,
                       {.code = static_cast<std::uint8_t>(code),
                        .damage = static_cast<std::uint8_t>(damage),
                        .table = static_cast<std::uint8_t>(flush_table ? 1U : 0U),
                        .row = row,
                        .position = static_cast<std::uint8_t>(position),
                        .choice = static_cast<std::uint8_t>(choice),
                        .walk = {},
                        .bits = {}});
    };
    const auto replace = [](char from, char to) {
        const auto characters = inputfmt::hybrid_tables::kDamageCharacters;
        const std::size_t size = characters.size();
        return static_cast<unsigned>((characters.find(to) + size - characters.find(from)) % size -
                                     1U);
    };
    const std::uint16_t last_x = row_of(annex_b::kCodeTables[0], "X", 0);
    add("symbol X of code 0 replaced by 0: a codeword that is a proper prefix", 0, Damage::Symbol,
        false, last_x, 0, replace('X', '0'));
    add("symbol X replaced by Z, which is no symbol", 0, Damage::Symbol, false, last_x, 0,
        replace('X', 'Z'));
    add("symbol X replaced by a character below 0", 0, Damage::Symbol, false, last_x, 0,
        replace('X', '-'));
    add("codeword of 012 in code 0 with bit 2 inverted: a suffix of codewords already in the tree",
        0, Damage::Value, false, row_of(annex_b::kCodeTables[0], "012", 0), 2, 0);
    add("21-bit codeword of code 12 made 22 bits long", 12, Damage::Length, false,
        row_of(annex_b::kCodeTables[12], "0020X", 0), 0, 0);
    add("10-bit flush word of code 8 made 11 bits long", 8, Damage::Length, true,
        row_of(annex_b::kFlushTables[8], "00021", 0), 0, 0);
    add("run of code 15 that asks for a prefix of 256 zeros", 15, Damage::LastRun, false,
        row_of(annex_b::kCodeTables[15], "X", 0), 0, 0);
    add("run of code 13 that goes through the codeword 0^46", 13, Damage::LastRun, false,
        row_of(annex_b::kCodeTables[13], "1", 27), 0, 0);
    add("flush table of code 15 left empty", 15, Damage::Delete, true, 0, 0, 0);
    add("input codeword 8X of code 0 made 9X: one proper prefix more than flush entries", 0,
        Damage::Symbol, false, row_of(annex_b::kCodeTables[0], "8X", 0), 0, replace('8', '9'));
}

void add_tables(gen::Inventory &inventory) {
    for (unsigned code = 0; code < 16U; ++code) {
        const auto codewords =
            reference_hybrid::expand(ccsds123::internal::annex_b::kCodeTables[code]);
        const auto flush =
            reference_hybrid::expand(ccsds123::internal::annex_b::kFlushTables[code]);
        Bits every;
        for (const auto &entry : codewords) {
            every += entry.first;
        }
        add_table_case(inventory, "every_word",
                       "code " + num(code) +
                           ": every input codeword in turn, every output codeword backwards",
                       {.code = static_cast<std::uint8_t>(code),
                        .walk = walk_of(code, every),
                        .bits = concatenated(codewords)});
        add_table_case(
            inventory, "every_word", "code " + num(code) + ": every flush word backwards",
            {.code = static_cast<std::uint8_t>(code), .walk = {}, .bits = concatenated(flush)});
    }
}

} // namespace

int main(int argc, char **argv) {
    gen::Inventory inventory;
    add_basic(inventory);
    add_dynamic_range(inventory);
    add_low_entropy(inventory);
    add_threshold_boundaries(inventory);
    add_high_entropy(inventory);
    add_statistics(inventory);
    add_orders_and_limits(inventory);
    add_extremes(inventory);
    add_streams_of_sequences(inventory);
    add_invalid_tails(inventory);
    add_invalid_samples(inventory);
    add_tables(inventory);
    add_damaged_tables(inventory);
    add_aimed_damage(inventory);
    const gen123::Module module{.title = "Hand-made cases of the hybrid coder",
                                .program = "ccsds123x0b2_gen_hybrid_samples",
                                .harnesses = {"fuzz_hybrid_roundtrip", "fuzz_hybrid_reference",
                                              "fuzz_hybrid_decoder", "fuzz_hybrid_tables"}};
    return gen123::run_generator(module, inventory, argc, argv);
}
