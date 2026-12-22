# CCSDS 122.0-B-2 tools

<div class="downloads" id="download" data-standard="ccsds122x0b2"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 122.0-B-2, Image Data Compression, compresses images with a wavelet transform and a
bit-plane coder. Two command-line tools apply it to raw image files: `ccsds122x0b2_compress` and
`ccsds122x0b2_decompress`, one source file each in `../main/`. Both are thin layers over the
library (`../src/ccsds122.hpp`, `../src/raw_image.hpp`), and `--help` of each lists its options.

This page describes the [files](#files), the [parameters](#parameters-compressor) of the
compressor and the [decompressor](#decompressor), and gives [examples](#examples). The
[overview](architecture.md) explains how the implementation is built.

## Files

| File | Layout |
|---|---|
| raw image (read by `compress`, written by `decompress`) | width * height samples, row by row, each in 1, 2 or 4 bytes (little or big endian), unsigned or, with `--signed`, two's complement; nothing else. A sample that is not a pixel of the image (bit depth, sign) is refused |
| compressed stream | the coded segments one after another: no header, no lengths, no markers, no check data |

CCSDS 122.0-B-2 goes from the pixels of an image to the segments. The layout of the raw file, the
way the coding parameters are chosen and how the segments are kept one after another are choices of
these tools. The decompressor is derived from the standard; the reconstruction of coefficients of
which only some bits are known is informative (CCSDS 120.1-G-3 4.4) and is selected with
`--reconstruction`.

The compressed stream does not carry the height of the image, so the decompressor is given
the same `--width`, `--height` and `--bit-depth` (and `--signed`, `--float`) as the compressor. It
checks what a header says (the width, the depth, the sign, the kind of DWT) and the number of
blocks against them and refuses a contradiction. Everything else comes from the headers (S, the
byte limit, the stops, the word length, the weights): the compressor writes Parts 2 to 4 in the
first segment at least, so the stream is self-describing for those.

The defaults are those of the published vectors: optimum selection of the code options, Parts 2 to
4 in the first segment only, the rows' share for the last segment of a rate (below). With the
image, S, the word length, the rate, `--float` and the weights of its configuration, `compress`
alone gives the published vectors with header parts byte for byte. Two cases differ: three
two-octet float streams, where its output is the corrected one of the one-octet version, and the
16-row image, which is below the minimum height of 3.2.5.

`--width` and `--height` are those of the coded image. A stream whose headers say TransposeImg 1
(4.2.5.2.7; `compress` never writes it) is decompressed to the transpose of that image: the output
file has `--width` rows of `--height` samples, and the decompressor says
`transposed: the output is H columns by W rows` on stderr. A stream that carries no Part 4 at all
is taken as not transposed.

### Segments and damaged streams

- Segments are found one after the other from the consumed bytes of each: with `--rate` a segment
  takes exactly its limit (the last one of an image with padded rows, its rows' share, see below),
  otherwise whole code words after the last coded bit.
- A stream that ends early, or a segment cut by a byte limit, gives a degraded image: the
  decompressor says `incomplete` or `not exact` on stderr and writes the file with status 0. Only
  a header that is not whole at the very start, a header or data that no compressor writes, or a
  contradiction with the image makes it fail (status 1, no output file).
- The segments are independent (a lost segment loses only its blocks, G120.1 2.1), but a file of
  these tools cannot say where a damaged stream resynchronizes: the transport has to.

## Parameters (compressor)

| Option | Parameter | Default |
|---|---|---|
| `--width W`, `--height H`, `--bit-depth R` | the image: 17 to 2^20 columns, 17 or more rows, 1 to 25 bits (27 or 28 with `--float`) | required |
| `--signed`, `--float` | signed pixels; the float 9/7 DWT | unsigned, integer DWT |
| `--sample-bytes N`, `--byte-order little\|big` | layout of the raw file | 1 up to 8 bits, 2 up to 16, else 4; little |
| `--segment-blocks S` | S, 16 to 2^20 (4.1) | 128 |
| `--word-bytes N` | CodeWordLength, 1 to 8 bytes (4.2.5.2.8) | 1 |
| `--heuristic-dc`, `--heuristic-ac` | the heuristic selection of the code options instead of the optimum one: OptDCSelect, OptACSelect 0 (4.2.4.2) | optimum selection |
| `--weights E0,...,E9` | custom weights 2^E of HH1 HL1 LH1 HH2 HL2 LH2 HH3 HL3 LH3 LL3 (3.9.4) | the standard weights |
| `--repeat-header-parts` | Parts 2 to 4 in every segment (4.2.1.3) | in the first segment; later ones only Part 3, when they hold fewer than S blocks |
| `--rate BYTES` | every segment is cut or filled to BYTES (SegByteLimit with UseFill, 4.2.3.2.1, 4.2.3.2.5); a multiple of the word, at least 24. The last segment of an image whose height is not a multiple of 8 gets its rows' share of BYTES | lossless: no limit |
| `--full-last-limit` | with `--rate`: the last segment gets the whole of BYTES too | off |
| `--bit-plane-stop P`, `--stage-stop K` | stop after stage K of bit plane P in every segment (4.2.3.2.3, 4.2.3.2.4) | no stop |

With `--rate` and padded rows the last segment is cut at BYTES times the fraction of its rows that
are image rows (500 x 500, strips of 63 blocks, 3000 bytes: the last one has 4 rows of 8 and takes
1500), rounded down to whole words, and it carries no Part 2. This is what the published vector
`test_hdr234_oddsize` and G120.1 3.8 Example 6 do. A segment of fewer blocks than S but without
padded rows keeps the whole limit. The decompressor takes such a last segment as whole.

`--rate` and the stops cannot be given together. The library takes any policy per segment
(`PolicyFunction`); the tool offers these uniform ones.

## Decompressor

`--reconstruction informative|truncated` (default informative: the baseline of G120.1 4.4, which is
informative); the image options as above. A transposed stream gives a transposed output (see
above).

## Exit status

0 on success. 1 when the operation fails; no output file is written. 2 for a wrong command line. An
error is one line on stderr that starts with `error: `. Both tools keep the whole input and output
in memory.

## Examples

```sh
ccsds122x0b2_compress --width 1024 --height 1024 --bit-depth 12 --sample-bytes 2 scene.raw scene.122
ccsds122x0b2_compress --width 1024 --height 1024 --bit-depth 12 --sample-bytes 2 --rate 4096 scene.raw rate.122
ccsds122x0b2_decompress --width 1024 --height 1024 --bit-depth 12 --sample-bytes 2 rate.122 rate.raw
```

The numbers of the example are only an illustration.

## Tests

`../main/tools_test.cmake`, run by ctest as `ccsds122x0b2_tools`: the compressed file of a constant
image worked out by hand from the standard (23 octets), round trips of every raw layout and header
layout, lossy runs, refusals and exit statuses. `fuzz_adapters` covers the raw files
(`../fuzz/output_adapters.hpp`).
