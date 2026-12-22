// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the compressor (4.2 and 5.3). Input format: format_encoder.hpp. Each output vector is
// read back field by field and compared with what its inputs say it must hold. These properties
// are stated on vectors of single bits: they catch slips of the word
// level code, not a misreading of the standard. The differential test against the independent
// reference model is separate work.
//
// Properties:
//   - a length outside 1 to 65535 is refused; memory with any one vector a word short is
//     refused; a refused init leaves a running stream as it is;
//   - a cycle is refused exactly when 3.3.2 does not allow its parameters, writes nothing and
//     changes nothing: the accepted cycles alone give the same output vectors;
//   - o_t has 7 to max_packet_bits(F) bits, and nothing of the memory needs to be set before;
//   - the mask follows equations 6 and 7;
//   - o_t is, field by field and with nothing after u_t: RLE(X_t), whose positions are those of
//     the OR of D over the lags 0 to V_t (D_t the difference of successive masks); V_t, which is
//     R_t for t <= R_t and else the largest value up to min(t, 15) with D zero on the lags
//     R_t + 1 to V_t (equation 14); e_t, k_t, c_t and d_t (equations 13 and 17 to 20); q_t, from
//     which M_t is recovered (equation 21); and u_t (equation 22).
//
// @req 3.2 3.3 4.2 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/core/encoder.hpp>
#include <devtool/fuzz.hpp>

#include "format_encoder.hpp"
#include "literal_primitives.hpp"
#include "output_encoder.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using ccsds124::Status;
using inputfmt::vector_spec::Bits;
using inputfmt::vector_spec::to_text;
using testing124::EncoderRun;
using testing124::require;

namespace format = inputfmt::encoder;

/// Reads an output vector, one field after another.
class PacketText {
  public:
    explicit PacketText(std::string_view text) : text_(text) {}

    /// @return the next bit.
    bool bit() {
        require(position_ < text_.size());
        return text_[position_++] == '1';
    }

    /// @param[in] count a number of bits.
    /// @return the next count bits.
    std::string_view bits(std::size_t count) {
        require(count <= text_.size() - position_);
        const std::string_view field = text_.substr(position_, count);
        position_ += count;
        return field;
    }

    /// @param[in] expected what must come next.
    void expect(std::string_view expected) { require(bits(expected.size()) == expected); }

    /// Reads RLE(<v>).
    ///
    /// @param[in] length F.
    /// @return v.
    Bits run_length(std::size_t length) {
        Bits vector(length, false);
        std::size_t next = 0;
        for (;;) {
            const literal124::Word word = literal124::next_word(text_.substr(position_));
            require(word.kind == literal124::Kind::Count ||
                    word.kind == literal124::Kind::Terminator);
            position_ += word.length;
            if (word.kind == literal124::Kind::Terminator) {
                return vector;
            }
            next += word.value;
            require(next <= length);
            vector[next - 1] = true;
        }
    }

    /// @return whether every bit has been read.
    [[nodiscard]] bool at_end() const { return position_ == text_.size(); }

  private:
    std::string_view text_;
    std::size_t position_ = 0;
};

/// What the harness remembers of the accepted cycles.
struct History {
    std::vector<Bits> change;   ///< D_t, for every t
    std::vector<bool> new_mask; ///< p_t, for every t
    Bits previous_input;
    Bits mask;
    Bits build;
};

/// Equations 6 to 8.
///
/// @param[in,out] history the past; the current cycle is added.
/// @param[in] cycle the current cycle.
/// @param[in] initial_mask M0.
void update_history(History &history, const format::Cycle &cycle, const Bits &initial_mask) {
    const std::size_t length = cycle.input.size();
    const bool first = history.change.empty();
    Bits change(length, false);
    Bits mask = initial_mask;
    Bits build(length, false);
    if (!first) {
        const bool p = cycle.params.new_mask;
        for (std::size_t i = 0; i < length; ++i) {
            const bool delta = cycle.input[i] != history.previous_input[i];
            build[i] = !p && (delta || history.build[i]);
            mask[i] = delta || (p ? history.build[i] : history.mask[i]);
            change[i] = mask[i] != history.mask[i];
        }
    }
    history.change.push_back(change);
    history.new_mask.push_back(cycle.params.new_mask);
    history.previous_input = cycle.input;
    history.mask = mask;
    history.build = build;
}

/// @param[in] history the past, with the current cycle t.
/// @param[in] lag 0 to t.
/// @return whether D_(t-lag) is zero.
bool unchanged(const History &history, std::size_t lag) {
    const Bits &change = history.change[history.change.size() - 1 - lag];
    return std::ranges::find(change, true) == change.end();
}

/// Checks V_t against equation 14.
void check_level(const History &history, unsigned robustness, unsigned level) {
    const std::size_t time = history.change.size() - 1;
    require(level <= 15 && level >= robustness);
    if (time <= robustness) {
        require(level == robustness);
        return;
    }
    const std::size_t most = std::min<std::size_t>(time, 15);
    require(level <= most);
    for (std::size_t lag = robustness + 1U; lag <= level; ++lag) {
        require(unchanged(history, lag));
    }
    require(level == most || !unchanged(history, level + 1U)); // C_t is the largest
}

/// The values of h_t that u_t needs.
struct HeaderFields {
    Bits changes; ///< the positions coded by RLE(X_t): <X_t>
    bool c_is_one = false;
};

/// Reads h_t (equation 15) and checks every field.
HeaderFields check_h(PacketText &packet, const History &history, const format::Cycle &cycle) {
    const std::size_t length = cycle.input.size();
    const std::size_t time = history.change.size() - 1;
    HeaderFields fields;
    fields.changes = packet.run_length(length);
    unsigned level = 0;
    for (unsigned i = 0; i < 4; ++i) {
        level = 2 * level + (packet.bit() ? 1U : 0U); // BIT_4(V_t)
    }
    check_level(history, cycle.params.robustness, level);

    // Equation 16: X_t covers D over the window of R_t. The cycles between R_t and V_t did not
    // change the mask (unless t <= R_t, where V_t = R_t), so it is also the OR over V_t.
    Bits window(length, false);
    for (std::size_t lag = 0; lag <= std::min<std::size_t>(level, time); ++lag) {
        for (std::size_t i = 0; i < length; ++i) {
            window[i] = window[i] || history.change[time - lag][i];
        }
    }
    require(fields.changes == window);

    std::string predictable; // y_t, equation 17: from the highest changed position down
    bool any_change = false;
    for (std::size_t i = length; i != 0; --i) {
        if (fields.changes[i - 1]) {
            any_change = true;
            predictable.push_back(history.mask[i - 1] ? '0' : '1');
        }
    }
    if (level > 0 && any_change) {
        const bool some = predictable.find('1') != std::string::npos;
        require(packet.bit() == some); // e_t
        if (some) {
            packet.expect(predictable); // k_t
            std::size_t set = 0;
            for (std::size_t lag = 0; lag <= std::min<std::size_t>(level, time); ++lag) {
                set += history.new_mask[time - lag] ? 1U : 0U;
            }
            fields.c_is_one = packet.bit();
            require(fields.c_is_one == (set > 1)); // equation 20
        }
    }
    require(packet.bit() == (!cycle.params.send_mask && !cycle.params.uncompressed)); // d_t
    return fields;
}

/// Reads q_t (equation 21) and u_t (equation 22) and checks them.
void check_q_u(PacketText &packet, const History &history, const format::Cycle &cycle,
               const HeaderFields &fields) {
    const std::size_t length = cycle.input.size();
    const bool no_flags = !cycle.params.send_mask && !cycle.params.uncompressed;
    if (!no_flags) {
        require(packet.bit() == cycle.params.send_mask);
        if (cycle.params.send_mask) {
            const Bits transformed = packet.run_length(length);
            Bits mask(length, false);
            bool below = false;
            for (std::size_t i = 0; i < length; ++i) {
                below = transformed[i] != below;
                mask[i] = below;
            }
            require(mask == history.mask);
        }
        require(packet.bit() == cycle.params.uncompressed);
    }
    if (cycle.params.uncompressed) {
        packet.expect(literal124::count(static_cast<std::uint32_t>(length)));
        packet.expect(to_text(cycle.input));
    } else {
        Bits select = history.mask;
        if (fields.c_is_one) {
            for (std::size_t i = 0; i < length; ++i) {
                select[i] = select[i] || fields.changes[i];
            }
        }
        packet.expect(literal124::extract(to_text(cycle.input), to_text(select)));
    }
    require(packet.at_end());
}

/// init() with each vector of the memory one word short.
void check_short_memory(EncoderRun &run, const format::Input &in) {
    const testing124::Words mask = testing124::to_words(in.initial_mask);
    for (unsigned which = 0; which < 5; ++which) {
        ccsds124::EncoderMemory memory = run.memory();
        const auto shorten = [](ccsds124::VectorView &v) {
            v = ccsds124::subview(v, 0, v.size() - 1);
        };
        ccsds124::VectorView *const views[] = {&memory.previous_input, &memory.mask, &memory.build,
                                               &memory.change_ring, &memory.window};
        shorten(*views[which]);
        require(run.encoder().init(in.length, testing124::view(mask), memory) ==
                Status::InsufficientMemory);
    }
}

void check_stream(const format::Input &in, const std::vector<std::string> &lines) {
    require(lines.size() == in.cycles.size());
    EncoderRun run(in.length);
    require(run.init(in.initial_mask) == Status::Ok);
    EncoderRun accepted_only(in.length);
    require(accepted_only.init(in.initial_mask) == Status::Ok);
    History history;
    for (std::size_t n = 0; n < in.cycles.size(); ++n) {
        const format::Cycle &cycle = in.cycles[n];
        require(run.step(cycle) == lines[n]); // the same input gives the same output
        require((lines[n] != "refused") == cycle.allowed);
        if (n == 0) {
            // A refused init must not disturb the stream.
            require(run.encoder().init(0, ccsds124::ConstVectorView(), run.memory()) ==
                    Status::InvalidParameter);
            check_short_memory(run, in);
        }
        if (!cycle.allowed) {
            continue;
        }
        require(accepted_only.step(cycle) == lines[n]);
        update_history(history, cycle, in.initial_mask);
        require(run.mask() == history.mask);
        require(lines[n].size() >= 7 && lines[n].size() <= ccsds124::max_packet_bits(in.length));
        PacketText packet(lines[n]);
        const HeaderFields fields = check_h(packet, history, cycle);
        check_q_u(packet, history, cycle, fields);
    }
}

/// @param[in] text lines that each end with a newline.
/// @return the lines.
std::vector<std::string> split_lines(const std::string &text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        require(end != std::string::npos);
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const format::Input in = format::parse(input);
    const std::string output = testing124::encoder_output(input);
    if (!in.length_allowed()) {
        require(output == "init refused\n");
        return 0;
    }
    check_stream(in, split_lines(output));
    return 0;
}
