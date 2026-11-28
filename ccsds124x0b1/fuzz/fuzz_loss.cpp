// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decompression when output vectors are lost. Input format: format_loss.hpp. The loss
// counts given to the decoder are true, except where the fate table makes them unknown.
//
// What the decoder must give is stated here apart from its code. V_t comes from equation 14 of the
// reference model (reference_model.hpp) applied to the masks of the compressor. "The last mask"
// and "the last vector" are those of the last output vector that gave one; both are forgotten when
// the loss count is unknown. For an output vector o_t that arrives whole:
//   the mask is obtained when F is known (given, or sent now or before) and either f_t = 1, or
//   no more than V_t output vectors lie between the one of the last mask and o_t, or V_t > 0 and
//   X_t (equation 16) has a '1' at every position;
//   the vector is obtained when r_t = 1, or when the mask is obtained and no more than V_t output
//   vectors lie between the one of the last vector and o_t.
//
// Properties:
//   - safety: every vector and every mask that the decoder gives equal those of the compressor;
//   - recovery: it gives them in exactly the cases above, so also (2.1, 3.1) after the loss of up
//     to R_t or V_t output vectors that follow a decoded one, and always (1.2) for an output
//     vector with f_t = r_t = 1, whatever was lost;
//   - an output vector that arrives without its last bit gives nothing, and is reported as
//     truncated when its end would have been read; it counts for the ages like a lost one,
//     although the caller does not count it.
//
// @req 3.3 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <devtool/fuzz.hpp>

#include "format_loss.hpp"
#include "output_decoder.hpp"
#include "reference_model.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace {

using ccsds124::Status;
using inputfmt::loss::Fate;
using testing124::Arrival;
using testing124::require;

/// What the statement above remembers.
struct Expectation {
    bool length_known = false;
    std::optional<std::size_t> last_mask;   ///< time index of the last mask obtained
    std::optional<std::size_t> last_vector; ///< time index of the last vector obtained
};

/// What must come out of one output vector that arrives whole.
struct Outcome {
    int level = 0; ///< V_t
    bool mask = false;
    bool vector = false;
};

/// @return whether no more than `level` output vectors lie between `last` and t.
bool recent(const std::optional<std::size_t> &last, std::size_t t, int level) {
    return last.has_value() && t - *last - 1 <= static_cast<std::size_t>(level);
}

Outcome expected_outcome(const Expectation &past, const inputfmt::encoder::Params &params,
                         std::size_t t, const ccsds124ref::History &change) {
    Outcome out;
    out.level = ccsds124ref::effective_robustness(static_cast<int>(t),
                                                  static_cast<int>(params.robustness), change);
    const bool length_known = past.length_known || params.uncompressed;
    const ccsds124ref::Vector x =
        ccsds124ref::x_vector(static_cast<int>(t), static_cast<int>(params.robustness), change);
    const bool every_position = std::ranges::all_of(x, [](bool bit) { return bit; });
    out.mask = length_known && (params.send_mask || recent(past.last_mask, t, out.level) ||
                                (out.level > 0 && every_position));
    out.vector = params.uncompressed || (out.mask && recent(past.last_vector, t, out.level));
    return out;
}

void check_whole(const Arrival &arrival, const Outcome &expected, const testing124::Sent &sent,
                 const inputfmt::vector_spec::Bits &input) {
    const testing124::Decoded &d = arrival.decoded;
    require(d.status == Status::Ok);
    require(d.result.effective_robustness == expected.level);
    require(d.result.mask_synchronized == expected.mask);
    require(d.result.vector_delivered == expected.vector);
    // Safety: nothing that is delivered is wrong.
    require(!expected.mask || d.mask == inputfmt::vector_spec::to_text(sent.mask));
    require(!expected.vector || d.vector == inputfmt::vector_spec::to_text(input));
    const bool read_whole = expected.mask || expected.vector;
    require(!read_whole || d.result.bits_consumed == sent.bits.size());
}

void check_damaged(const Arrival &arrival, const Outcome &if_whole) {
    const testing124::Decoded &d = arrival.decoded;
    require(!d.result.mask_synchronized && !d.result.vector_delivered);
    if (if_whole.mask || if_whole.vector) {
        require(d.status == Status::TruncatedData);
    } else {
        require(d.status == Status::TruncatedData || d.status == Status::Ok);
    }
}

void check_run(const testing124::LossRun &run, bool learn_length) {
    Expectation past;
    past.length_known = !learn_length;
    ccsds124ref::History mask;
    ccsds124ref::History change;
    for (std::size_t t = 0; t < run.sent.size(); ++t) {
        const testing124::Sent &sent = run.sent[t];
        const inputfmt::encoder::Cycle &cycle = run.in.cycles[sent.cycle];
        mask.push_back(sent.mask);
        change.push_back(ccsds124ref::change_vector(static_cast<int>(t), mask));
        const Arrival &arrival = run.arrivals[t];
        if (arrival.fate == Fate::Lost) {
            continue;
        }
        if (arrival.fate == Fate::CountUnknown) {
            past.last_mask.reset();
            past.last_vector.reset();
        }
        const Outcome expected = expected_outcome(past, cycle.params, t, change);
        if (arrival.fate == Fate::Damaged) {
            check_damaged(arrival, expected);
            continue;
        }
        check_whole(arrival, expected, sent, cycle.input);
        if (expected.mask) {
            past.last_mask = t;
        }
        if (expected.vector) {
            past.last_vector = t;
            past.length_known = true;
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const testing124::LossRun run = testing124::loss_run(input);
    static_cast<void>(testing124::loss_text(run));
    require(run.arrivals.size() == run.sent.size());
    check_run(run, inputfmt::loss::parse(input).learn_length);
    return 0;
}
