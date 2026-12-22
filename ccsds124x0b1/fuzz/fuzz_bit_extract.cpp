// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Harness: the bit extraction function BE (5.2.4) and the mask transform of equation 21
// (5.3.3.2). Input format: format_bit_extract.hpp. Both are checked against the equations written
// out in literal_primitives.hpp.
//
// Properties, for vectors a, b and c of F bits:
//   - the two walks give BE(a, b) and BE(<a>, <b>), and the inverting one BE(<~a>, <b>); each has
//     as many bits as b has ones;
//   - each deposit reads back what the matching walk wrote: the result is a where b has ones and
//     c elsewhere, and exactly those bits are consumed; without the last bit the source overruns;
//   - the transform of a is a XOR (a<<), its inverse gives a back, and transforming the inverse
//     of c gives c back (so every transformed mask stands for one mask).
//
// @req 5.2.4 1.6.1 5.3.3.2
//
// cppcheck stops following all branches of the included headers here and reports that as a note,
// which --error-exitcode counts as a failure; the note is about the analysis, not about the code.
// cppcheck-suppress-file normalCheckLevelMaxBranches
#include <ccsds124x0b1/core/bit_extract.hpp>
#include <ccsds124x0b1/core/mask_transform.hpp>
#include <devtool/fuzz.hpp>

#include "core_vectors.hpp"
#include "format_bit_extract.hpp"
#include "literal_primitives.hpp"
#include "output_primitives.hpp"
#include "simple_bit_stream.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using inputfmt::vector_spec::Bits;
using inputfmt::vector_spec::to_text;
using testing124::require;
using testing124::SimpleBitSink;
using testing124::SimpleBitSource;
using testing124::view;
using testing124::Words;

/// Checks one walk and its deposit.
///
/// @param[in] in the input.
/// @param[in] reversed whether the walk is the one of BE(<a>, <b>).
/// @param[in] written what the walk wrote.
void check_deposit(const inputfmt::bit_extract::Input &in, bool reversed,
                   const SimpleBitSink &written) {
    const Words select = testing124::to_words(in.b);
    const std::vector<std::uint8_t> bytes = written.bytes();
    SimpleBitSource source(bytes, written.bit_count());
    Words target = testing124::to_words(in.c);
    if (reversed) {
        ccsds124::read_reversed_bit_deposit(source, view(select), view(target));
    } else {
        ccsds124::read_bit_deposit(source, view(select), view(target));
    }
    require(!source.overrun());
    require(source.bit_count() == written.bit_count());
    const Bits got = testing124::from_words(target, in.length);
    for (std::size_t i = 0; i < in.length; ++i) {
        require(got[i] == (in.b[i] ? in.a[i] : in.c[i]));
    }
    if (written.bit_count() != 0) {
        SimpleBitSource part(bytes, written.bit_count() - 1U);
        if (reversed) {
            ccsds124::read_reversed_bit_deposit(part, view(select), view(target));
        } else {
            ccsds124::read_bit_deposit(part, view(select), view(target));
        }
        require(part.overrun());
    }
}

void check_extract(const inputfmt::bit_extract::Input &in) {
    const Words a = testing124::to_words(in.a);
    const Words b = testing124::to_words(in.b);
    const std::string a_text = to_text(in.a);
    const std::string b_text = to_text(in.b);
    const auto ones = static_cast<std::uint64_t>(std::ranges::count(b_text, '1'));

    SimpleBitSink straight;
    ccsds124::write_bit_extract(view(a), view(b), straight);
    require(straight.text() == literal124::extract(a_text, b_text));
    require(straight.bit_count() == ones);
    check_deposit(in, false, straight);

    SimpleBitSink backwards;
    ccsds124::write_reversed_bit_extract(view(a), view(b), false, backwards);
    require(backwards.text() ==
            literal124::extract(literal124::reversed(a_text), literal124::reversed(b_text)));
    require(backwards.bit_count() == ones);
    check_deposit(in, true, backwards);

    SimpleBitSink inverted;
    ccsds124::write_reversed_bit_extract(view(a), view(b), true, inverted);
    require(inverted.text() ==
            literal124::extract(literal124::reversed(literal124::inverted(a_text)),
                                literal124::reversed(b_text)));
}

/// @param[in] mask words of a vector of F bits.
/// @param[in] length F.
/// @return the words of mask XOR (mask<<).
Words transform(const Words &mask, std::uint32_t length) {
    Words out(mask.size(), 0U);
    std::uint32_t below = 0U;
    for (std::uint32_t w = 0; w < mask.size(); ++w) {
        out[w] = ccsds124::mask_transform_word(mask[w], below, ccsds124::word_mask(length, w));
        below = mask[w];
    }
    return out;
}

void check_transform(const inputfmt::bit_extract::Input &in) {
    const Words a = testing124::to_words(in.a);
    Words forward = transform(a, in.length);
    require(to_text(testing124::from_words(forward, in.length)) ==
            literal124::xor_with_left_shift(to_text(in.a)));
    ccsds124::invert_mask_transform(view(forward), in.length);
    require(forward == a);

    const Words c = testing124::to_words(in.c);
    Words back = c;
    ccsds124::invert_mask_transform(view(back), in.length);
    static_cast<void>(testing124::from_words(back, in.length)); // nothing above bit F-1
    require(transform(back, in.length) == c);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const inputfmt::bit_extract::Input in = inputfmt::bit_extract::parse(input);
    require(!testing124::bit_extract_output(input).empty());
    check_extract(in);
    check_transform(in);
    return 0;
}
