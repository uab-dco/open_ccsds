# CCSDS 122.1-B-1 tools

<div class="downloads" id="download" data-standard="ccsds122x1b1"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 122.1-B-1, Spectral Preprocessing Transform for Multispectral and Hyperspectral Image
Compression, applies a transform along the bands of a cube before each band is coded by the 2D
coder of CCSDS 122.0-B-2. Two command-line tools apply both to raw cube files:
`ccsds122x1b1_compress` and `ccsds122x1b1_decompress`, one source file each in `../main/`. Both are
thin layers over the library (`../src/ccsds122x1.hpp`, `../src/raw_cube.hpp`); what they do besides
reading and writing files is in `../main/tool_cube.hpp`, which the harness `fuzz_tools_roundtrip`
calls too. `--help` of each tool lists its options.

This page describes the [files](#files) and the [parameters](#parameters), and gives
[examples](#examples). The [overview](architecture.md) explains how the implementation is built.

## Files

| File | Layout |
|---|---|
| raw cube (read by `compress`, written by `decompress`) | NX * NY * NZ samples and nothing else, each in 1, 2 or 4 bytes (little or big endian), unsigned or, with `--signed`, two's complement over all the bytes, in the order of `--layout`: `bsq` (x, then y, then z), `bip` (z, then x, then y), `bil` (x, then z, then y). A sample outside the n bits is refused |
| compressed image | the collections of 5.2.1 one after another, as the library makes them |
| `--aat-q`, `--aat-v` (compress, AAT) | text files of integers (32 bits, separated by white space): for each group of regions, the NTZ rows of NZ elements of Q, and the NZ elements of V |
| `--side-info` (decompress, AAT) | text: for each region `region R psi P`, a line `v` with the NZ elements, and NTZ lines `q` of NZ elements |

CCSDS 122.1-B-1 goes from the samples of a cube to the compressed image. The layout of the raw
file, the way the coding parameters are chosen and how the AAT matrices reach the compressor are
choices of these tools. The decompressor is derived from the standard.

The compressed image does not carry NY, NZ, S', R or F, so the decompressor is given the same cube
and coding options as the compressor, except what the headers carry (Omega, the flip mode, Psi, Q
and V, the sharing of Q and V, the Setup Metadata policy and the User-Defined Data): it checks what
a header says against them and refuses a contradiction. For the AAT the decompressor writes T-down,
signed, in the pixel depth of the 2D coder, so with 4-byte samples (the default for it), and the
side information in the file `--side-info`.

An image that is cut gives a degraded cube: the decompressor says `incomplete` or `not exact` on
stderr and writes the file with status 0. Only a header that is not whole at the very start, a
header or segment that no compressor writes, or a contradiction with the parameters makes it fail.

## Parameters

| Option | Parameter | Default |
|---|---|---|
| `--width`, `--height`, `--bands`, `--bit-depth` | NX 17 to 65536, NY 17 or more, NZ 1 to 65536, n 1 to 16 | required |
| `--signed` | signed samples | unsigned |
| `--layout`, `--sample-bytes`, `--byte-order` | the raw file | `bsq`; 1 up to 8 bits, 2 up to 16; little endian |
| `--transform identity\|iwt\|pot\|aat` | the spectral transform (4.2.2) | required |
| `--upshift U`, `--downshift D` | 0 to 15, U - D at most 5 (3.2.1) | 0, 0 |
| `--transformed-bands NTZ` | AAT output bands, 1 to NZ (4.6.2) | NZ |
| `--region-height F` | 1, 2, 4, 8, 16 or 32 (4.5.6.2, 4.6.4.1) | required for the POT and the AAT |
| `--omega`, `--flip-mode bypass\|stable` | POT: 9 to 16; flips of 4.5.7 | 9; bypass |
| `--psi`, `--aat-q`, `--aat-v`, `--aat-share` | AAT: Psi 0 to 31, Q and V, regions 2^S in a row share a pair | 0; required; required; 0 |
| `--blocks-per-segment S` | S', 16 to 2^20 (5.2.2.1) | the smallest multiple of ceil(NX / 8) that is at least 16 |
| `--segments-per-collection R` | R, 1 to 65536 | the smallest R from the segments of a band on that satisfies 5.2.2.3 and K <= 65535 |
| `--word-bytes W` | output word size, 1 to 8 | 1 |
| `--float` | the 9/7 float DWT in the 2D coder (not bit exact) | the integer DWT |
| `--setup never\|first\|always`, `--user-data N` | which collections carry the Setup Metadata; the User-Defined Data field | always; 0 |

Every segment is coded without loss (no byte limit, no stop, no fill). The other options of the 2D
coder (`opt_dc_select`, custom weights, the policy of the header parts) and a per-band policy are
available through the library (`BandCoding`). Lossy coding with the tools is done with the
downshift D.

## Exit status

0 on success. 1 when the operation fails; no output file is written. 2 for a wrong command line,
including parameters that the standard does not allow. An error is one line on stderr that starts
with `error: `. Both tools keep the whole input, the cube as 32-bit samples, T-down and the
compressed image in memory (about 4 + 4 + 8 bytes per sample for the compressor:
`max_compressed_bytes`).

## Examples

```sh
ccsds122x1b1_compress --width 680 --height 512 --bands 224 --bit-depth 16 --sample-bytes 2 --layout bip \
    --transform iwt scene.raw scene.122
ccsds122x1b1_decompress --width 680 --height 512 --bands 224 --bit-depth 16 --sample-bytes 2 --layout bip \
    --transform iwt scene.122 back.raw
ccsds122x1b1_compress ... --transform pot --region-height 16 --omega 12 --flip-mode stable ...
```

The numbers are only an illustration.

## Tests

`../main/tools_test.cmake`, run by ctest as `ccsds122x1b1_tools`: the compressed image of a constant
cube worked out by hand from the standard (32 octets: a 9-octet header from tables 5-1 and 5-2 and
the 23-octet segment of the 2D coder), round trips of every transform, layout, byte order, signed
and unsigned samples, collections, code words of 3 bytes and the Setup Metadata policies, the AAT
with Q and V from files and its side information, lossy runs, and refusals with their exit
statuses. `fuzz_adapters` compares the library layer with the cube coder, `fuzz_tools_roundtrip`
runs the code of the tools without files (cases in `vectors-library.md`).
