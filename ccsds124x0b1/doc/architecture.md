# CCSDS 124.0-B-1 overview

<div class="downloads" data-standard="ccsds124x0b1"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 124.0-B-1 (February 2023), Robust Compression of Fixed-Length Housekeeping Data, compresses
a sequence of binary vectors of F bits without loss, one output vector for each input vector, in a
way that tolerates lost packets.

This implementation gives the compressor, a decompressor and a recovering decompressor that also
decodes backwards over kept output vectors, a C++23 library over a hardware-ready C++17 core, and
command-line tools. It lives in the namespace `ccsds124`.

To compress files, start with the [command-line tools](tools.md). To use it from your own code,
start with `src/ccsds124.hpp`. The rest of this page is for developers: the layout of the
directory (section 1), the layers (2), how vectors are represented (3), the files and their memory
(4), the data flow (5), the shared code (6), loss recovery (7), the tests (8) and the file layouts
and refusals of the decoder (9).

## Use in your project

- Link the target `dco::ccsds124x0b1` from a CMake project that includes the repository
- The full setup, and the examples of the other standards, are in "Reuse and extend" on the documentation site
- This program compresses synthetic data, decompresses it and compares

`CMakeLists.txt`, after the `add_executable(my_app main.cpp)` of your project:

```cmake
add_subdirectory(${OPENCCSDS_DIR} open_ccsds EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE dco::ccsds124x0b1)
```

`main.cpp`:

```cpp
#include <ccsds124x0b1/ccsds124.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
    constexpr std::uint32_t length = 64; // F, bits per input vector
    constexpr std::size_t bytes = ccsds124::vector_bytes(length);

    std::vector<std::uint32_t> encoder_memory(ccsds124::compressor_memory_words(length));
    std::vector<std::uint32_t> decoder_memory(ccsds124::decompressor_memory_words(length));
    const std::array<std::uint8_t, bytes> mask{}; // initial mask M_0

    ccsds124::Compressor compressor;
    ccsds124::Decompressor decompressor;
    if (!compressor.init(length, mask, encoder_memory) ||
        !decompressor.init(decoder_memory, length)) {
        return 1;
    }

    std::size_t total = 0;
    for (unsigned t = 0; t < 100; ++t) {
        std::array<std::uint8_t, bytes> input{0xA5};
        input[bytes - 1] = static_cast<std::uint8_t>(t);
        // Robustness level 1: the first two cycles must send the mask and the vector.
        const ccsds124::CycleParams cycle{
            .robustness = 1, .send_mask = t <= 1, .uncompressed = t <= 1};

        std::array<std::uint8_t, ccsds124::max_packet_bytes(length)> packet{};
        const auto size = compressor.compress(cycle, input, packet);
        if (!size) {
            return 1;
        }
        total += size->bytes;

        std::array<std::uint8_t, bytes> decoded{};
        const auto result = decompressor.decompress(std::span(packet).first(size->bytes),
                                                    {.known = true, .lost = 0}, decoded);
        if (!result || !result->vector_delivered || decoded != input) {
            return 1;
        }
    }
    std::printf("124: %zu bytes to %zu bytes, OK\n", 100 * bytes, total);
}
```

## 1. Layout

```
src/core/       hardware-ready core                                                   C++17
src/            software library: public interface, octets and words, framing, adapters C++23
main/           command-line tools and their test, case generators, checks, the C++17 check
fuzz/           harnesses, input formats (format_*.hpp), test support
sample/in/      cases, one directory per harness;  sample/out/  expected outputs
doc/            this page, the tools, case inventories (vectors-*.md)
```

The root `CMakeLists.txt` registers the directory with one line
(`dco_add_project(ccsds124x0b1 DEPENDS common)`).

## 2. Layers

```
main/            thin tools                                                           C++23
   |
src/*.hpp        library: std::expected, caller memory, octets and words, adapters    C++23
   |             (common/hw/ BitPacker and BitUnpacker are used by the adapters)
   |
src/core/        stages, state, encoder, packet parser, decoder                       C++17
```

Dependencies point downwards only. The core includes only its own headers and C++17 standard
headers that need no heap. It has no bit packer: it is a template over a bit sink or a bit source
(`core/stream_interface.hpp`), and it knows no bytes, because an output vector is a string of
bits of any length (5.3.1). Rules of the core: no heap, recursion, exceptions, virtual calls,
files or system calls; loops bounded by the parameter limits; every array whose size depends on F
is passed in by the caller. Errors are plain `Status` values (`core/status.hpp`).

## 3. Vector representation

An F-bit vector is W = ceil(F / 32) words of 32 bits in caller memory (`core/bit_vector.hpp`).
Bit i of the standard (1.6.1) is bit i % 32 of word i / 32. Bits of the last word above bit F-1
are zero; this is a caller contract (asserted), and the library, which reads exactly F bits from
the octets of a vector, sets nothing above them. At most W = 2048.

The standard reverses vectors in several places. With this layout no reversal is materialized:

| In the standard | In the core |
|---|---|
| RLE(<a>), used for X_t and for q_t | walk a from bit 0 upward and code the gaps |
| <X_t> | the stored vector "window changes", the OR of the D of the window, not reversed |
| y_t = BE(<~M_t>, X_t) | walk <X_t> from its highest bit down and emit ~M_t |
| BE(I_t, mask) | walk the mask from bit 0 up and emit I_t |
| I_t, sent as it is | the last word first, then downward |
| M_t XOR (M_t<<) | word by word, with the top bit of the previous word as carry |

A field is built as `field = (field << 1) | bit` in walk order, so the first bit of the walk is
the first bit transmitted. Every loop is bounded by W, 32 or a constant.

## 4. Core files

| File | Contents | Clauses |
|---|---|---|
| `limits.hpp`, `status.hpp`, `contracts.hpp` | ranges, status values, contract checks | 3, 5.2.2, 5.3 |
| `array_view.hpp` | a view of caller memory (local copy, section 6) | |
| `stream_interface.hpp` | what a bit sink and a bit source are, with traits | 1.6.1 |
| `bit_ops.hpp` | bit width and lowest '1' of a word | |
| `bit_vector.hpp` | the vector representation | 1.6.1 |
| `params.hpp` | `CycleParams` (R_t, p_t, f_t, r_t) and the checks of F and of one cycle | 3.2, 3.3 |
| `counter_code.hpp` | COUNT, written and read | 5.2.2 |
| `run_length.hpp` | RLE(<a>), written and read | 5.2.3 |
| `bit_extract.hpp` | BE(a, b) and BE(<a>, <b>) to a sink, and the matching deposits from a source | 5.2.4 |
| `mask_transform.hpp` | M XOR (M<<) and its inverse | 5.3.3.2 |
| `mask_update.hpp` | B_t, M_t, D_t | 4.2 |
| `change_history.hpp` | the last D_t, which of the last 16 cycles changed or had p = 1; V_t, <X_t>, the count behind c_t | 5.3.2.2, 5.3.3.1 |
| `encoder.hpp` | `Encoder`: one output vector per input vector; sizes | 5.3 |
| `packet_parser.hpp` | reading h_t and q_t, which need no state (derived) | inverse of 5.3 |
| `decoder.hpp` | one output vector at a time, forwards: `Decoder`, and `PlainDecoder` without the history; sizes (derived) | inverse of 5.3 |
| `stream_history.hpp` | `StreamHistory`: what the earlier output vectors say of the compressor, to refuse what none writes after them, for `Decoder` only (derived) | 4.2, 5.3 |
| `word_source.hpp` | a bit source over bits kept in words | |
| `recovering_decoder.hpp` | `RecoveringDecoder`: forwards, and backwards over kept output vectors; sizes (derived) | inverse of 5.3; 1.2, 2.1 |

### Encoder state

| Item | Size | Note |
|---|---|---|
| previous input, mask, build | W words each | updated in place, in one pass |
| ring of D_t | 8 W words | the current one and the 7 before it that eq. 16 can need (R_t <= 7) |
| window | W words | work space: <X_t>, and then the mask of u_t |
| which D_t were nonzero | 16 bits | V_t looks back up to 15 cycles; the vectors are not needed |
| which cycles had p_t = 1 | 16 bits | for c_t |
| cycle counter | 0 to 15, saturating | enough for t = 0, t <= R_t and min(t, 15) |

The 12 W words are in `EncoderMemory`, owned by the caller. They need no initialization: the
window takes only cycles that have happened. F = 65535: 96 KiB. F = 4096: 6 KiB.

A cycle with parameters that are refused changes nothing. A sink that overflows is sticky and the
encoder has advanced: the library prevents it by asking for room for `max_packet_bytes(F)`
octets before the call.

`max_packet_bits(F)` is not in the standard. Bound, with n = floor(F / 2), m = F mod 2 and c the
length of COUNT(F). A run-length code with w ones costs most per coded position when every count
is 2 (8 bits for 2 positions, against 1 bit for 1 position with a count of 1). So RLE is at most
8 n + m + 2 bits, and RLE(X_t) plus the w bits of k_t at most 9 n + 2 m + 2. Then
h_t <= 9 n + 2 m + 9 (the 4 bits of V_t and e_t, c_t, d_t added), q_t <= 8 n + m + 3 and
u_t <= 1 + c + F. Sum: 13 + c + F + 17 n + 3 m. F = 1: 18 bits. F = 65535: 622619 bits. The
three parts are bounded separately; all the same, one output vector reaches the bound for
F = 65535. For even F the bound is not claimed to be reached.

### Decoder state

The standard specifies the compressor; the decoder is derived from it.

| Item | Size | Note |
|---|---|---|
| kept mask, kept vector | W words each | the committed state |
| <X_t>, the values of k_t, next mask, next vector | W words each | work space; an output vector is committed only when it is accepted |
| F, capacity | two registers | F is 0 while unknown |
| age of the mask, age of the vector | 0 to 16 | output vectors since the one each belongs to; 16: too old or none |
| output vectors before the next one | 0 to 16 | t, as far as the loss counts tell; 16: large or unknown |
| history: ring of D_t | 7 W words | the change vectors of the lags 1 to 7 that are known |
| history: lag of the last input change | 4 W words | 4 bits per position |
| history: B_t, <X_u> and y_u of the last header, work space for D_t | 4 W words | |
| history: per lag, D zero or not, p, c and V | about 40 octets | registers |

The 21 W words are in `DecoderMemory`, owned by the caller, and need no initialization. With F
unknown, W is what the memory allows and bounds the accepted F. F = 65535: 168 KiB. All but 6 W
of them, and the registers of the history, are there only to refuse what no compressor writes,
and only `Decoder` has them: `PlainDecoder` takes the 6 W of a `PlainDecoderMemory` (F = 65535:
48 KiB) and the rows of the table above the history.

`RecoveringDecoder` takes two `PlainDecoder`, 2 W of work space and, for each of the N output
vectors that it can keep (N is chosen at the start, 0 to 65535), one record and the words of the
longest o_t (`recovering_memory_words`). F = 65535: 112 KiB and 77832 octets for each kept one.

### Library files

| File | Contents | Clauses |
|---|---|---|
| `ccsds124.hpp` | the public interface: `Compressor`, `Decompressor`, `RecoveringDecompressor`, sizes, `Error` | 3.2, 3.3, 5.3 |
| `raw_vectors.hpp` | the octets of an input vector (section 9) | 1.6.1 |
| `framing.hpp` | `FramedReader`: output vectors in one block of octets (section 9). `ccsds124.hpp` does not depend on it | 2.2 |
| `bit_stream_adapters.hpp` | `PackerSink`, `UnpackerSource` over memory, from `common/hw/` (local copy, section 6) | 1.6.1 |

The library keeps no memory of its own. A compressor takes `compressor_memory_words(F)` words:
the 12 W of the core and W more for the input vector as words (F = 65535: 104 KiB). A
decompressor takes the 21 W of the core. One object serves one stream, one call one vector.
Compression writes o_t alone, with zero bits up to an octet, into an output of at least
`max_packet_bytes(F)` octets. Decompression takes octets that start with o_t and the number of
output vectors lost before it, and gives the same `DecodeResult` as the core. Errors are
`std::expected` values.

The [tools](tools.md) are in `main/`: `compress.cpp`, `decompress.cpp`, `schedule.hpp` (the
parameters of each cycle, section 9) and `tool_support.hpp`.

## 5. Data flow

```
COMPRESSION, one cycle
                  CycleParams (R, p, f, r)
                       |
 I_t ----> mask_update (4.2) ----> M_t, B_t, D_t          state: I, M, B
 (W words)      |                     |
                |             change_history (14,16,20) --> V_t, <X_t>, count of p
                |                     |                    state: D ring, 2 registers
                v                     v
           h: RLE(<X>) V  e k c d   (counter_code, run_length, bit_extract)
           q: [ '1' RLE(<M XOR M<<>) | '0' ]                (mask_transform)
           u: [ r ] BE(I, M or <X>|M)  or  COUNT(F) I
                |
                v
           sink (template)

DECOMPRESSION, one output vector
 source (template) --> packet_parser (no state: h, q) --> r, COUNT(F)
                            |
 loss count --> ages --> next mask: from q, or from the kept mask when its age <= V_t
                            |
                         next vector: from u, or kept vector + bits of u when its age <= V_t
                            |
                    commit what is known (age 0); the other gets older   only if accepted
```

In software, `Compressor` turns the octets of I_t into words (`raw_vectors.hpp`) and gives the
core a `PackerSink`; `Decompressor` gives it an `UnpackerSource` over the octets of the packet and
turns a delivered vector back into octets.

Software and hardware use the same stages. Nothing here is claimed to meet a data rate, and no
synthesis has been tried.

## 6. Local copies

Nothing is included from another standard, so some helpers are local copies of those of the
CCSDS 123.0-B-2 project. Each copy says so in its first comment.

| Copy here | Original in `ccsds123x0b2/` | Changes in the copy |
|---|---|---|
| `src/core/array_view.hpp` | `src/core/array_view.hpp` | namespace |
| `src/bit_stream_adapters.hpp` | `src/bit_stream_adapters.hpp`, the two forward adapters | namespace; the backward adapter and what only it uses are left out. Its harness is `fuzz/fuzz_adapters.cpp`, the forward part of `fuzz_tools_streams` of 123, with the octet layout added |
| `src/core/stream_interface.hpp` | `src/core/entropy_interface.hpp`, the sink and source traits | the source also needs `bit_count()` |
| `fuzz/test_support.hpp`, `fuzz/simple_bit_stream.hpp` | the files of the same names | namespace; forward classes only; the source counts bits and may end inside a byte; the sink gives its bits and their text |
| `main/gen_support.hpp` | `main/gen_support.hpp` | names; one sentence of the inventory. Expected outputs are added by `main/gen_expected.hpp` |
| `main/tool_support.hpp` | `main/tool_support.hpp`, the generic parts | namespace; `describe()` is that of this library; no repeatable options and no `has()` or `values()`; `read_number` takes its limits |
| the loop in `CMakeLists.txt` | `CMakeLists.txt` | names |

`common/hw/` (bit packer and unpacker) and `common/` (word sink and source) are used as they
are, by the library.

## 7. Loss recovery

The forward decoder uses V_t. These properties of it are what recovery is built on.

| Property | Where the standard motivates it |
|---|---|
| the number of lost output vectors is an input, which may be unknown | 2.2: the format does not give it |
| V_t is in `PacketPrefix` and in the result | 2.1: effective robustness level |
| the mask and the vector have an age each | 2.1 items a to c; f_t and r_t are independent |
| h_t and q_t are read without state; applying them is a separate step | 5.3: only u_t needs the mask |
| the decoder keeps no packet history; a caller can keep packets and read them again | 1.2 and 2.1 speak of decoding earlier packets and of "backwards" use |
| the whole state is caller memory and a small object, so it can be saved and restored | same |
| F, the mask and the vector change only when an output vector is accepted; a refused one only makes them older | 2.2: damaged data must not silently destroy a good state |
| one output vector per call; boundaries are decided outside | 2.2: boundaries and markers are mission specific |

Backward decoding is done by `RecoveringDecoder` (`core/recovering_decoder.hpp`), beside the
forward decoder. For it, the forward decoder has a count of the output vectors before the next
one, three methods that only the recovering decoder uses (to restore a state, to learn F and to
try an output vector against a mask), and the check of the length of a unit.

## 8. Tests

Cases are harness inputs, run by the replay driver under ctest. The replay driver only checks the
properties of a harness. Each harness also defines a text output for an input
(`fuzz/output_*.hpp`), and the test `ccsds124x0b1_expected` (`main/check_expected.cpp`) compares
it with `sample/out/<harness>/` for the cases that have an expected output. Those are worked out
by hand and written as text in the generators. Generators: `gen_primitive_samples`,
`gen_encoder_samples`, `gen_reference_samples`, `gen_decoder_samples`, `gen_library_samples`,
`gen_extreme_samples`, `gen_recovery_samples`; inventories `vectors-primitives.md`,
`vectors-encoder.md`, `vectors-reference.md`, `vectors-decoder.md`, `vectors-library.md`,
`vectors-extreme.md` and `vectors-recovery.md`.
The run over the external vectors under `sample/private/` (`main/verify_samples.cpp`, label
`samples`, one test per set, skipped when the data are absent; they take minutes in `bin-dev`)
compares the library with those vectors.
Three more tests replay the cases of `fuzz_encoder` through `fuzz_encoder_reference`,
`fuzz_roundtrip` and `fuzz_tools_roundtrip`, which take the same input format. The test
`ccsds124x0b1_tools` runs the tools as programs (`main/tools_test.cmake`). The test of
`fuzz_extreme` has the label `extreme`: it is slow without optimization, mostly in the reference
model, so `ctest -LE extreme` gives a quick run.

| Harness | Input format | Property |
|---|---|---|
| `fuzz_counter` | `format_counter.hpp` | COUNT as table 5-1, read back; any stream read or refused as the table says |
| `fuzz_run_length` | `format_run_length.hpp` | RLE as equation 10, read back; any stream read or refused |
| `fuzz_bit_extract` | `format_bit_extract.hpp` | BE as equation 11 in both walks; the deposits and the mask transform invert |
| `fuzz_encoder` | `format_encoder.hpp` | the mask follows equations 6 and 7; every output vector read back field by field against equations 13 to 22; refusals; memory |
| `fuzz_encoder_reference` | `format_encoder.hpp` | the core gives what the independent reference model gives |
| `fuzz_roundtrip` | `format_encoder.hpp` | without losses the decoder gives back every input and mask, takes a joined stream apart and refuses every truncation tried |
| `fuzz_loss` | `format_loss.hpp` | with losses nothing wrong is delivered, and mask and vector are delivered exactly when V_t, f_t, r_t and the fates say |
| `fuzz_decode` | `format_decode.hpp` | decode first, on any bits: refusals change no mask or vector, accepted bits are what the equations write, decoded vectors survive compression again; refused starts |
| `fuzz_recovery` | `format_recovery.hpp` | with losses, loss counts near 2^32, short, long and corrupted units: nothing wrong is delivered before a corrupted one, what is delivered is exactly what a fixpoint over all that arrived gives, the library agrees with the core |
| `fuzz_adapters` | `format_adapters.hpp` | the bit streams over memory and the octet layout against code that works one bit at a time |
| `fuzz_tools_roundtrip` | `format_encoder.hpp` | the library gives the bits of the core and takes them back, alone and framed; refusals leave no trace; no octet is written beyond what was asked for |
| `fuzz_tools_decode` | `format_tools_decode.hpp` | decode first, on any octets read as a framed stream: the library agrees with the core decoder, and what is decoded survives compression again |
| `fuzz_extreme` | `format_extreme.hpp` | F from 65280 to 65535: the core against the reference model, buffers of exactly the sizes asked for, and the way back |

For the differential test against the independent reference model, `fuzz/format_vector.hpp` and
`fuzz/format_encoder.hpp` (with `common/fuzz/format_field.hpp`) give the whole input of a
compressor run as F, M0 and, per cycle, R_t, p_t, f_t, r_t, the input vector and whether the cycle
must be refused. They hold vectors as lists of bits indexed by the bit number of the standard and
use nothing of the core.

To build and run the tests: `devtool/bin/dco-run check bin-dev`.

## 9. File layouts and decoder refusals

### File layouts

The layout of the files and the way the parameters of each cycle are chosen are choices of this
implementation, outside the scope of CCSDS 124.0-B-1.

- Compressed stream: each output vector o_t is followed by zero bits up to an octet, one after
  another, without lengths (`src/framing.hpp`). When reading, the fill bits must be zero and every
  output vector must give its input vector.
- Input vector: ceil(F / 8) octets, bit F-1 in the most significant bit of the first octet, zero
  fill after bit 0; set fill bits are refused (`src/raw_vectors.hpp`). The harness input formats
  use the same layout but ignore fill bits (`fuzz/format_vector.hpp`).
- Parameter schedule of the tools (`main/schedule.hpp`): a constant R and a period for each of p,
  f and r. A period N sets its flag at t = N, 2N, ..., never at t = 0; R and the periods are 0 by
  default. M_0 comes from an optional file and is all zeros otherwise.
- f_t or r_t given as 0 when t <= R_t is refused; nothing is changed silently
  (`validate_cycle_params`, `core/params.hpp`).
- F is optional for the decompressor: when absent it is learned from the stream.

### Decoder refusals

The decoder is one template with two instances, which differ in what they refuse.

| Decoder | Used by | Refuses |
|---|---|---|
| `Decoder` | `Decompressor`, `FramedReader`, the decompress tool | N-1 to N-21 |
| `PlainDecoder` | `RecoveringDecoder`, `RecoveringDecompressor` | N-1 to N-10 |

Backward decoding refuses less so that nothing an earlier output vector said can stop a later one
that would resynchronize the decoder.

| Id | Refused |
|---|---|
| N-1 | bits that are no code of COUNT up to 65535 (more than 10 zeros after '111', or a larger value), or '10' where COUNT(F) must be (5.2.2) |
| N-2 | a position of F or above in RLE(X_t) or q_t |
| N-3 | a COUNT(F) other than the F in use |
| N-4 | e_t = '1' with all bits of k_t zero |
| N-5 | d_t = 0 with q_t = '0' and r_t = 0 |
| N-6 | a stream that ends inside what is read (reported as truncated; the other refusals as invalid) |
| N-7 | a sent mask without, at the positions of <X_t>, the values that e_t and k_t give (V_t > 0) |
| N-8 | V_t above both t and 7 |
| N-9 | at t = 0, no full mask, no uncompressed vector, or X_0 not zero |
| N-10 | a sent mask that differs from the one that h_t gives from a mask of age at most V_t |
| N-11 | V_t > t without both f_t = 1 and r_t = 1 |
| N-12 | V_t = t - 1 below 15 |
| N-13 | V_t, or X_t = 0, against what is known to have changed: no change at lag V_t + 1 when V_t < 15; a change at a lag from 8 to V_t; X_t = 0 with a change at a lag from 0 to V_t |
| N-14 | <X_t> without a position of a known change vector of its window |
| N-15 | h_t against the last received h_u: with the window of u inside that of t, <X_u> not within <X_t>, or c_u = 1 and c_t = 0; otherwise a position of <X_u> that no change vector of the window of u can have |
| N-16 | <X_t> with a position that no change vector of its window has |
| N-17 | outside <X_t>, a mask value other than the one y_u of the last h_u gave, with the window of V_t reaching back to u |
| N-18 | a mask that the mask update does not give |
| N-19 | a c_t that no flags p meet |
| N-20 | an input vector that differs from a kept one of age at most V_t where u_t holds no bit |
| N-21 | a position whose input or mask changed within the window of V_t in a way that needs two p, with c_t = 0, or outside <X_t> |

A refused output vector leaves F, the mask and the vector unchanged and only makes them older.
What a lost output vector would have said is unknown, and nothing is held against it. After an
output vector that was changed on the way and accepted, good ones can be refused until what it
said is more than 15 output vectors old.
