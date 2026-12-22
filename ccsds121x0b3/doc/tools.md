# CCSDS 121.0-B-3 tools

<div class="downloads" id="download" data-standard="ccsds121x0b3"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 121.0-B-3, Lossless Data Compression, compresses a sequence of samples without loss. Two
command-line tools apply it to files: `ccsds121x0b3_compress` and `ccsds121x0b3_decompress`, one
source file each in `../main/`. Both are thin layers over the library (`../src/ccsds121.hpp`,
`../src/sample_layout.hpp`), and `--help` of each lists its options.

This page describes the [files](#files), the options of the [compressor](#compressor) and the
[decompressor](#decompressor), and gives [examples](#examples). The
[overview](architecture.md) explains how the implementation is built.

## Files

| File | Layout |
|---|---|
| samples (read by `compress`, written by `decompress`) | one sample after another, each in ceil(n / 8) octets, in the byte order of `--byte-order`. An unsigned sample is its value, with zero bits above bit n - 1; a signed sample is its two's complement in the whole octets, so the bits above bit n - 1 repeat the sign. A value outside the range of n bits is refused. Nothing else |
| compressed file | the 12-byte header of table 7-1, the coded data sets, and zero fill bits up to a multiple of B octets of the whole file (7.2.3.2; the file size, header included, is a multiple of B) |

The layout of the sample files and the defaults of the options are choices of these tools, outside
the scope of CCSDS 121.0-B-3. The compressed file is the file format of section 7 of the standard.
The tools handle that format; the packets of 5.3 and the CIP of section 6 are available through the
library (`compress_packet`, `decompress_packet`, `write_cip`, `read_cip`).

The header carries everything that the decompressor needs (7.2.2 note): n, J, r, the set of code
options, the data sense, the preprocessor, the number of samples N and B. `decompress` has no
option for them. The number of samples is N - 1 in 48 bits, so a file of no samples does not exist:
`compress` refuses an empty input. When N is not a multiple of J the last block is padded with
samples that preprocess to zero (2.2), which the decompressor drops.

## Compressor

| Option | Meaning | Default |
|---|---|---|
| `--resolution N` | bits per sample, 1 to 32 | required |
| `--block-size J` | 8, 16, 32 or 64 | 16 |
| `--reference-interval R` | blocks per reference sample interval, 1 to 4096 | 64 |
| `--sense S` | `unsigned` or `signed` | `unsigned` |
| `--preprocessor P` | `absent`, `bypass` or `unit-delay`; `absent` needs unsigned samples | `unit-delay` |
| `--restricted` | the Restricted set of code options | the Basic set |
| `--word-size B` | Output Word Size in octets, 1 to 8 | 1 |
| `--byte-order O` | `big` or `little` | `little` |

How often to insert reference samples (R) is for the user to choose (G120 3.3.2).

## Decompressor

| Option | Meaning | Default |
|---|---|---|
| `--byte-order O` | `big` or `little`, for the output | `little` |

The input must be exactly one file. Octets after its end are refused: the library (`decompress_file`)
returns the size of the file and leaves the rest to the caller, so files that follow one another
(G120 5.4) can be taken apart by a program that uses it. A header that asks for more samples than a
file of that size can hold (`max_decodable_samples`) is refused before memory is asked for them.
The format has no check data: damaged data may be reported, or may give wrong samples without notice.

## Exit status

0 on success. 1 when the operation fails; no output file is written. 2 for a wrong command line
(also an option value that is not allowed, and an absent preprocessor with signed samples). An error
is one line on stderr that starts with `error: `.

Both tools keep the whole input and the whole output in memory (8 octets per sample inside the
tool).

## Examples

```sh
ccsds121x0b3_compress --resolution 12 --block-size 32 --reference-interval 200 --word-size 4 \
    --byte-order big image.raw image.121
ccsds121x0b3_decompress --byte-order big image.121 image.out
```

The numbers of the example are only an illustration.

## Tests

`../main/tools_test.cmake`, run by ctest as `ccsds121x0b3_tools`: compressed files of small runs
compared with octets worked out by hand from table 7-1 and the tables of coded data sets, round
trips of longer inputs for every preprocessor, block size, word size and sense, refusals and exit
statuses. The library path that the tools use is also checked by the harness `fuzz_tools_roundtrip`.
