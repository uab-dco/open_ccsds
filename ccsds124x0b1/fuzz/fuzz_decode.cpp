// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: decode first. Input format: format_decode.hpp: output vectors of any bits, with loss
// counts. The decoder is derived (the standard has none).
//
// Properties of the start: an F above 2^16 - 1 and memory with a view that is too short are
// refused.
// Properties, for every output vector:
//   - the decoder gives one of its statuses and reads no bit past the end when it accepts; after
//     a refusal F, the mask and the vector are as before (checked also by DecoderRun);
//   - an accepted one that gave a mask or a vector is, bit for bit, what the standard writes for
//     what was read: the fields of h_t and q_t as the parser gives them, with k_t and q_t taken
//     again from the decoded mask and u_t from the decoded mask and vector (equations 11 and 15
//     to 22, written out in literal_primitives.hpp). Without the mask only u_t of an
//     uncompressed one can be checked; without the vector, the length of u_t.
// Properties of the recovering decoder (core/recovering_decoder.hpp), which is given the same
// output vectors as units, with room to keep none, three or all of them: those that every call of
// RecoveringRun checks, and no memory misused (the sanitizers). What such bits give backwards has
// no oracle.
// Properties of decode_unit (a transport that says how long an output vector is), for both
// decoders, with and without the history: for an output vector that was read whole, a unit of
// exactly the bits read gives what decode() gives, and a unit that is said to be one bit shorter is
// truncated.
// Property at the end (decode first):
//   - the vectors that were delivered, compressed again with valid parameters (R_t, f_t, r_t and
//     p_t taken from the stream as far as it holds them and 3.3.2 allows; M0 of zeros) and
//     decompressed again, come out as they were. The compressed bits need not be the same: R_t,
//     p_t and M0 are not in the stream.
//
// @req 5.2 5.3
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/core/decoder.hpp>
#include <ccsds124x0b1/core/packet_parser.hpp>
#include <devtool/fuzz.hpp>

#include "core_vectors.hpp"
#include "decoder_run.hpp"
#include "format_decode.hpp"
#include "literal_primitives.hpp"
#include "output_decoder.hpp"
#include "output_encoder.hpp"
#include "output_recovery.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using ccsds124::Status;
using inputfmt::vector_spec::Bits;
using inputfmt::vector_spec::from_text;
using inputfmt::vector_spec::to_text;
using testing124::Decoded;
using testing124::DecoderRun;
using testing124::require;
using testing124::Words;

/// The prefix of an output vector, read again, with <X_t> as text.
struct Prefix {
    ccsds124::PacketPrefix values;
    std::string changes; ///< <X_t>, bit F-1 first
};

/// Reads h_t and q_t of an output vector that the decoder accepted.
Prefix parse_again(std::string_view bits, std::uint32_t length) {
    const std::vector<std::uint8_t> bytes = testing124::pack_bits(bits);
    testing124::SimpleBitSource source(bytes, bits.size());
    Words changes(ccsds124::word_count(length), testing124::kGarbageWord);
    Words values = changes;
    Words transform = changes;
    const ccsds124::PrefixVectors vectors{.changes = testing124::view(changes),
                                          .values = testing124::view(values),
                                          .transform = testing124::view(transform)};
    Prefix prefix;
    require(ccsds124::parse_prefix(source, length, vectors, prefix.values) == Status::Ok);
    prefix.changes = to_text(testing124::from_words(changes, length));
    return prefix;
}

/// @return a OR b, two vectors as text of the same length.
std::string text_or(const std::string &a, const std::string &b) {
    require(a.size() == b.size());
    std::string out(a);
    for (std::size_t i = 0; i < a.size(); ++i) {
        out[i] = a[i] == '1' || b[i] == '1' ? '1' : '0';
    }
    return out;
}

/// @return h_t and q_t as equations 15 to 21 write them for this mask, <X_t> and the values.
std::string prefix_text(const Prefix &prefix, const std::string &mask) {
    const ccsds124::PacketPrefix &v = prefix.values;
    std::string text = literal124::run_length(literal124::reversed(prefix.changes)) +
                       literal124::bit_k(v.effective_robustness, 4);
    const bool changed = prefix.changes.find('1') != std::string::npos;
    if (v.effective_robustness > 0 && changed) {
        const std::string y =
            literal124::extract(literal124::reversed(literal124::inverted(mask)),
                                literal124::reversed(prefix.changes)); // equation 17
        const bool some = y.find('1') != std::string::npos;
        text += some ? "1" + y + (v.new_mask_twice ? "1" : "0") : "0";
    }
    text += v.no_flags ? "1" : "0";
    if (!v.no_flags) {
        text += v.mask_sent ? "1" + literal124::run_length(
                                        literal124::reversed(literal124::xor_with_left_shift(mask)))
                            : "0";
    }
    return text;
}

/// @return what follows q_t for an uncompressed output vector.
std::string raw_text(const std::string &vector) {
    return "1" + literal124::count(static_cast<std::uint32_t>(vector.size())) + vector;
}

/// Checks the bits that were read against what was decoded from them.
///
/// @param[in] bits the bits consumed: all of o_t.
/// @param[in] d what the decoder gave, with a mask or a vector.
/// @param[in] prefix h_t and q_t, read again.
/// @return r_t.
bool check_bits(std::string_view bits, const Decoded &d, const Prefix &prefix) {
    if (!d.result.mask_synchronized) {
        // Only a vector that was sent: it ends the output vector.
        const std::string tail = raw_text(d.vector);
        require(bits.ends_with(tail));
        return true;
    }
    const std::string expected = prefix_text(prefix, d.mask);
    require(bits.starts_with(expected));
    const std::string_view u = bits.substr(expected.size());
    const bool uncompressed = !prefix.values.no_flags && !u.empty() && u.front() == '1';
    if (uncompressed) {
        require(d.result.vector_delivered);
        require(u == raw_text(d.vector));
        return true;
    }
    if (!prefix.values.no_flags) {
        require(!u.empty() && u.front() == '0');
    }
    const std::string select =
        prefix.values.new_mask_twice ? text_or(prefix.changes, d.mask) : d.mask;
    const std::size_t flag = prefix.values.no_flags ? 0 : 1;
    require(u.size() == flag + static_cast<std::size_t>(std::ranges::count(select, '1')));
    if (d.result.vector_delivered) {
        require(u.substr(flag) == literal124::extract(d.vector, select)); // equation 22
    }
    return false;
}

/// A delivered vector, and the parameters to compress it with again.
struct Delivered {
    Bits vector;
    inputfmt::encoder::Params params;
};

/// @return parameters that 3.3.2 allows at time t, taken from the stream as far as possible.
inputfmt::encoder::Params parameters_again(const ccsds124::PacketPrefix &v, bool uncompressed,
                                           std::size_t t) {
    inputfmt::encoder::Params params;
    params.robustness = std::min<unsigned>(v.effective_robustness, 7U);
    params.new_mask = v.new_mask_twice;
    params.send_mask = v.mask_sent;
    params.uncompressed = uncompressed;
    const bool both = params.send_mask && params.uncompressed;
    if (t == 0) {
        params.send_mask = true;
        params.uncompressed = true;
    } else if (t <= params.robustness && !both) {
        params.robustness = 0;
    }
    return params;
}

void check_again(const std::vector<Delivered> &delivered, std::uint32_t length) {
    testing124::EncoderRun encoder(length);
    require(encoder.init(Bits(length, false)) == Status::Ok);
    DecoderRun decoder(length, length);
    for (const Delivered &one : delivered) {
        const inputfmt::encoder::Cycle cycle{
            .params = one.params, .allowed = true, .input = one.vector};
        const std::string bits = encoder.step(cycle);
        require(bits != "refused");
        const Decoded d = decoder.decode(bits, testing124::lost_count(0));
        require(d.status == Status::Ok && d.result.vector_delivered);
        require(d.vector == to_text(one.vector));
    }
}

/// Starts that the decoder must refuse, whatever the input: an F above 2^16 - 1, and memory with
/// one view that is one word too short, each view in turn. A decoder refused so is not started.
void check_refused_starts(const inputfmt::decode::Input &in) {
    Words block(ccsds124::decoder_memory_words(in.largest), testing124::kGarbageWord);
    const ccsds124::DecoderMemory whole =
        ccsds124::make_decoder_memory(testing124::view(block), in.largest);
    ccsds124::Decoder decoder;
    require(decoder.init(65536U, whole) == Status::InvalidParameter);
    // The first six are members of the base that a PlainDecoderMemory is.
    using View = ccsds124::VectorView ccsds124::DecoderMemory::*;
    constexpr std::array<View, 12> kViews{
        &ccsds124::DecoderMemory::mask,         &ccsds124::DecoderMemory::vector,
        &ccsds124::DecoderMemory::changes,      &ccsds124::DecoderMemory::values,
        &ccsds124::DecoderMemory::next_mask,    &ccsds124::DecoderMemory::next_vector,
        &ccsds124::DecoderMemory::select,       &ccsds124::DecoderMemory::change_ring,
        &ccsds124::DecoderMemory::last_changes, &ccsds124::DecoderMemory::last_values,
        &ccsds124::DecoderMemory::build,        &ccsds124::DecoderMemory::input_lags};
    for (const auto view : kViews) {
        ccsds124::DecoderMemory memory = whole;
        memory.*view = ccsds124::subview(memory.*view, 0U, (memory.*view).size() - 1U);
        require(decoder.init(in.largest, memory) == Status::InsufficientMemory);
        // With F unknown, only a view without any word is too short.
        if (ccsds124::word_count(in.largest) == 1U) {
            require(decoder.init(0U, memory) == Status::InsufficientMemory);
        }
    }
    require(decoder.capacity() == 0U && decoder.vector_length() == 0U);
}

void check_recovering(const inputfmt::decode::Input &in) {
    const auto all = static_cast<std::uint32_t>(std::min<std::size_t>(in.records.size(), 32U));
    for (const std::uint32_t records : {0U, 3U, all}) {
        // The kept output vectors of the longest F take much memory: few of them there.
        const std::uint32_t kept = in.largest > 4096U ? std::min(records, 3U) : records;
        testing124::RecoveringRun decoder(in.length, in.largest, kept);
        std::vector<testing124::Earlier> earlier;
        for (const inputfmt::decode::Record &record : in.records) {
            static_cast<void>(
                decoder.decode(record.bits, testing124::record_loss(record), earlier));
        }
        // Two refused units with the largest loss count: the counts must not wrap around.
        const ccsds124::LossCount huge{.known = true, .lost = 0xFFFFFFFFU};
        for (unsigned i = 0; i < 2U; ++i) {
            require(decoder.decode("", huge, earlier).status != Status::Ok);
        }
    }
}

/// @param[in,out] decoder the decoder before the record; it is left as it was.
/// @param[in] record an output vector that decode() accepted.
/// @param[in] plain what decode() gave for it.
template <typename Run>
void check_units(Run &decoder, const inputfmt::decode::Record &record, const Decoded &plain) {
    const ccsds124::LossCount loss = testing124::record_loss(record);
    const std::uint64_t read = plain.result.bits_consumed;
    const typename Run::State before = decoder.save();
    const Decoded exact = decoder.decode_unit(record.bits, read, loss);
    require(exact.status == Status::Ok);
    require(exact.result.mask_synchronized == plain.result.mask_synchronized);
    require(exact.result.vector_delivered == plain.result.vector_delivered);
    decoder.restore(before);
    require(decoder.decode_unit(record.bits, read - 1U, loss).status == Status::TruncatedData);
    decoder.restore(before);
}

/// The properties of decode_unit for the decoder without the history, over the same records.
void check_plain_units(const inputfmt::decode::Input &in) {
    testing124::PlainDecoderRun decoder(in.length, in.largest);
    for (const inputfmt::decode::Record &record : in.records) {
        const testing124::PlainDecoderRun::State before = decoder.save();
        const Decoded d = decoder.decode(record.bits, testing124::record_loss(record));
        if (d.status == Status::Ok && d.result.bits_consumed != 0U) {
            const testing124::PlainDecoderRun::State after = decoder.save();
            decoder.restore(before);
            check_units(decoder, record, d);
            decoder.restore(after);
        }
    }
}

void check_input(const inputfmt::decode::Input &in) {
    check_refused_starts(in);
    check_recovering(in);
    check_plain_units(in);
    DecoderRun decoder(in.length, in.largest);
    std::vector<Delivered> delivered;
    for (const inputfmt::decode::Record &record : in.records) {
        const Words kept = decoder.kept();
        const DecoderRun::State before = decoder.save();
        const Decoded d = decoder.decode(record.bits, testing124::record_loss(record));
        if (d.status == Status::Ok && d.result.bits_consumed != 0U) {
            const DecoderRun::State after = decoder.save();
            decoder.restore(before);
            check_units(decoder, record, d);
            decoder.restore(after);
        }
        if (d.status != Status::Ok) {
            require(decoder.kept() == kept);
            continue;
        }
        require(d.result.bits_consumed <= record.bits.size());
        if (!d.result.mask_synchronized && !d.result.vector_delivered) {
            continue;
        }
        const std::uint32_t length = decoder.decoder().vector_length();
        require(length >= 1 && length <= decoder.decoder().capacity());
        const std::string_view read =
            std::string_view(record.bits).substr(0, d.result.bits_consumed);
        const Prefix prefix = parse_again(read, length);
        require(prefix.values.effective_robustness == d.result.effective_robustness);
        const bool uncompressed = check_bits(read, d, prefix);
        if (d.result.vector_delivered) {
            delivered.push_back(Delivered{
                .vector = from_text(d.vector),
                .params = parameters_again(prefix.values, uncompressed, delivered.size())});
        }
    }
    if (!delivered.empty()) {
        check_again(delivered, decoder.decoder().vector_length());
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    static_cast<void>(testing124::decode_output(input));
    check_input(inputfmt::decode::parse(input));
    return 0;
}
