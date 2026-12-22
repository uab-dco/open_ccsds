// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the parameter and memory checks of SampleAdaptiveEncoder::init and
// SampleAdaptiveDecoder::init. Input format: format_sample_adaptive_params.hpp. The statuses are
// compared with a plain list of the constraints of the standard written in this file. When init
// succeeds, the largest value is coded and decoded at the first and second sample of the first
// and the last band.
//
// @req 3.2.2 3.3.1 4.8.2 5.4.2 5.4.3.2.2.2 5.4.3.2.3.2 5.4.3.2.3.3 5.4.3.2.3.4
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds123x0b2/core/sample_adaptive_coder.hpp>
#include <devtool/fuzz.hpp>

#include "format_sample_adaptive_params.hpp"
#include "sample_adaptive_checks.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace {

namespace fmt = inputfmt::sample_adaptive_params;
using ccsds123::Status;
using testing123::require;
using Int = std::int64_t;

Int two_to(Int bits) { return static_cast<Int>(std::uint64_t{1} << static_cast<unsigned>(bits)); }

bool within(Int value, Int low, Int high) { return value >= low && value <= high; }

bool image_is_valid(const fmt::Input &in) {
    return within(in.nx, 1, 65536) && within(in.ny, 1, 65536) && within(in.nz, 1, 65536) &&
           within(in.dynamic_range, 2, 32);
}

/// One kind of error limit that the method uses. Precondition: a valid image.
bool limit_is_valid(const fmt::Input &in, Int depth, Int kind, Int constant, bool periodic) {
    if (!within(depth, 1, std::min<Int>(in.dynamic_range - 1, 16))) {
        return false;
    }
    if (kind == 1) { // band dependent
        return true;
    }
    return kind == 0 && (periodic || constant < two_to(depth));
}

bool fidelity_is_valid(const fmt::Input &in) {
    const Int method = in.method % 6;
    const bool periodic = (in.periodic & 1U) != 0U;
    if (method > 3 || (periodic && (method == 0 || in.period > 9))) {
        return false;
    }
    const bool absolute = method == 1 || method == 3;
    const bool relative = method == 2 || method == 3;
    if (absolute && !limit_is_valid(in, in.da, in.absolute_kind % 3, in.constant_a, periodic)) {
        return false;
    }
    return !relative || limit_is_valid(in, in.dr, in.relative_kind % 3, in.constant_r, periodic);
}

Int table_length(const fmt::Input &in) {
    const Int change = (unsigned{in.init_kind} >> 1U) & 3U;
    return static_cast<Int>(in.nz) + (change % 3 == 1 ? -1 : (change % 3 == 2 ? 1 : 0));
}

bool coder_is_valid(const fmt::Input &in) {
    const Int order = in.order % 3;
    if (order > 1 || (order == 1 && (in.periodic & 1U) != 0U)) {
        return false;
    }
    if (!within(in.unary_limit, 8, 32) || !within(in.count_exponent, 1, 8) ||
        !within(in.counter_size, std::max<Int>(4, in.count_exponent + 1), 11)) {
        return false;
    }
    const Int largest = std::min<Int>(in.dynamic_range - 2, 14);
    if ((in.init_kind & 1U) == 0U) {
        return in.constant <= largest;
    }
    // the table: one element per band, the last of those being the odd one
    return table_length(in) >= static_cast<Int>(in.nz) && in.odd_value <= largest &&
           (in.nz == 1U || in.table_value <= largest);
}

Int state_change(const fmt::Input &in) {
    const Int change = ((unsigned{in.init_kind} >> 3U) & 3U) % 3U;
    return change == 1 ? -1 : (change == 2 ? 1 : 0);
}

Status expected_status(const fmt::Input &in) {
    if (!image_is_valid(in)) {
        return Status::InvalidImageParameter;
    }
    if (!fidelity_is_valid(in)) {
        return Status::InvalidPredictorParameter;
    }
    if (!coder_is_valid(in)) {
        return Status::InvalidEncodingParameter;
    }
    return state_change(in) < 0 ? Status::InsufficientMemory : Status::Ok;
}

/// Codes and decodes the largest value at the first two samples of a band.
// NOLINTBEGIN(bugprone-easily-swappable-parameters): band and value are conventional
void use_coders(ccsds123::SampleAdaptiveEncoder &encoder, ccsds123::SampleAdaptiveDecoder &decoder,
                std::uint32_t z, std::uint32_t value) {
    // NOLINTEND(bugprone-easily-swappable-parameters)
    std::array<ccsds123::Symbol, 2> symbols = {};
    symbols[1].slot.at.x = 1U; // t = 1 (the slot need not be of this image's width)
    testing123::SimpleBitSink sink;
    for (ccsds123::Symbol &symbol : symbols) {
        symbol.slot.at.z = z;
        symbol.value = value;
        encoder.encode(symbol, sink);
    }
    encoder.finish(sink);
    const std::vector<std::uint8_t> bytes = sink.bytes();
    testing123::SimpleBitSource source(bytes);
    for (const ccsds123::Symbol &symbol : symbols) {
        std::uint32_t decoded = 0;
        require(decoder.decode(symbol.slot, source, decoded) == Status::Ok);
        require(decoded == value);
    }
    // cppcheck-suppress knownConditionTrueFalse ; the interface lets a decoder fail here
    require(decoder.finish(source) == Status::Ok && !source.overrun());
    require(static_cast<std::uint64_t>(source.position()) == sink.bit_count());
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const fmt::Input in = fmt::parse({data, size});
    ccsds123::ImageParams image;
    image.nx = in.nx;
    image.ny = in.ny;
    image.nz = in.nz;
    image.dynamic_range = in.dynamic_range;
    ccsds123::FidelityParams fidelity;
    fidelity.method = static_cast<ccsds123::FidelityMethod>(in.method % 6U);
    fidelity.periodic_update = (in.periodic & 1U) != 0U;
    fidelity.update_period_exponent = in.period;
    fidelity.absolute.bit_depth = in.da;
    fidelity.absolute.assignment =
        static_cast<ccsds123::ErrorLimitAssignment>(in.absolute_kind % 3U);
    fidelity.absolute.constant = in.constant_a;
    fidelity.relative.bit_depth = in.dr;
    fidelity.relative.assignment =
        static_cast<ccsds123::ErrorLimitAssignment>(in.relative_kind % 3U);
    fidelity.relative.constant = in.constant_r;

    ccsds123::EncodingParams encoding;
    encoding.order = static_cast<ccsds123::SampleOrder>(in.order % 3U);
    encoding.sample_adaptive.unary_length_limit = in.unary_limit;
    encoding.sample_adaptive.initial_count_exponent = in.count_exponent;
    encoding.sample_adaptive.rescaling_counter_size = in.counter_size;
    encoding.sample_adaptive.use_accumulator_constant = (in.init_kind & 1U) == 0U;
    encoding.sample_adaptive.accumulator_constant = in.constant;

    // The table and the state memory have exactly the sizes that the input asks for. Their sizes
    // follow NZ only when NZ is valid.
    const bool sized = in.nz >= 1U && in.nz <= 65536U;
    std::vector<std::uint8_t> table;
    if (sized) {
        table.assign(static_cast<std::size_t>(table_length(in)), in.table_value);
        if (table.size() >= in.nz) {
            table[in.nz - 1U] = in.odd_value;
        }
    }
    encoding.sample_adaptive.accumulator_table = {table.data(), table.size()};
    const std::size_t required =
        sized ? (encoding.order == ccsds123::SampleOrder::BandSequential ? 1U : in.nz) : 1U;
    std::vector<ccsds123::SampleAdaptiveBandState> encoder_state = testing123::sa_garbage_state(
        static_cast<std::size_t>(static_cast<Int>(required) + state_change(in)));
    std::vector<ccsds123::SampleAdaptiveBandState> decoder_state = encoder_state;

    const Status expected = expected_status(in);
    ccsds123::SampleAdaptiveEncoder encoder;
    ccsds123::SampleAdaptiveDecoder decoder;
    require(encoder.init(image, fidelity, encoding, testing123::sa_view(encoder_state)) ==
            expected);
    require(decoder.init(image, fidelity, encoding, testing123::sa_view(decoder_state)) ==
            expected);
    if (expected == Status::Ok) {
        const std::uint32_t value = ccsds123::max_unsigned_of_width(image.dynamic_range);
        use_coders(encoder, decoder, 0U, value);
        require(encoder.init(image, fidelity, encoding, testing123::sa_view(encoder_state)) ==
                Status::Ok);
        require(decoder.init(image, fidelity, encoding, testing123::sa_view(decoder_state)) ==
                Status::Ok);
        use_coders(encoder, decoder, image.nz - 1U, value);
    }
    return 0;
}
