# CCSDS 124.0-B-1 tools

<div class="downloads" id="download" data-standard="ccsds124x0b1"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 124.0-B-1, Robust Compression of Fixed-Length Housekeeping Data, compresses a sequence of
binary vectors without loss. Two command-line tools apply it to files: `ccsds124x0b1_compress` and
`ccsds124x0b1_decompress`, one source file each in `../main/`. Both are thin layers over the
library (`../src/ccsds124.hpp`, `../src/framing.hpp`), and `--help` of each lists its options.

This page describes the [files](#files), the [parameters](#parameters-of-each-cycle-compressor) of
the compressor and the [decompressor](#decompressor), and gives [examples](#examples). The
[overview](architecture.md) explains how the implementation is built.

## Files

| File | Layout |
|---|---|
| input vectors (read by `compress`, written by `decompress`) | one vector after another, each in ceil(F / 8) octets: bit F-1 first, in the most significant bit of the first octet, zero fill after bit 0; nothing else. A fill bit at 1 is refused |
| initial mask (`--initial-mask`) | one vector in the same layout |
| compressed stream | the output vectors one after another, each followed by zero bits up to a whole octet. No lengths, markers, counts or check data |

The layout of the files and the way the parameters of each cycle are chosen are choices of these
tools ([overview, section 9](architecture.md)), outside the scope of CCSDS 124.0-B-1.

The compressed stream does not carry the parameters: decompression does not need them from
elsewhere (3.1; note of 3.3.2). It carries F in
every output vector with r_t = 1, so also in the first one.

### What the compressed stream cannot do

- Only the decompressor finds where an output vector ends. So only a whole stream can be taken
  apart: from the first output vector on, with nothing lost. The tool stops, with status 1, at the
  first output vector that does not give its input vector, at a fill bit that is not zero, at
  invalid data and at a stream that ends inside an output vector. It then writes no output file.
- The loss tolerance of the standard cannot be used through these files. The library takes the
  number of lost output vectors with each one (`Decompressor::decompress`); a mission has to
  delimit its output vectors itself (2.2).
- A stream cut between two output vectors is a valid shorter stream. Nothing can detect it.
- There is no check data: damaged data may be reported, or may give wrong vectors without notice.

## Parameters of each cycle (compressor)

t counts the input vectors from 0.

| Option | Parameter | Default |
|---|---|---|
| `--length F` | input vector length in bits, 1 to 65535 | required |
| `--robustness R` | R_t = R for every t, 0 to 7 | 0 |
| `--new-mask-period N` | p_t = 1 at t = N, 2N, ...; never at t = 0 | 0: p_t = 0 always |
| `--send-mask-period N` | f_t = 1 at t = N, 2N, ... and for t <= R | 0: only for t <= R |
| `--uncompressed-period N` | r_t = 1 at t = N, 2N, ... and for t <= R | 0: only for t <= R |
| `--initial-mask FILE` | M_0 | all zeros |

3.3.2 requires f_t = r_t = 1 for t <= R_t, and the schedule gives that whatever the periods are.
The library does not change what it is given: it refuses other values.

p_0 is 0 with this schedule. It would have no effect on the mask, but equation 20 counts it.

## Decompressor

| Option | Meaning | Default |
|---|---|---|
| `--length F` | F; a stream of another length is refused | read from the first output vector |

## Exit status

0 on success. 1 when the operation fails; no output file is written. 2 for a wrong command line.
An error is one line on stderr that starts with `error: `; a failed decompression says the number
of the output vector, from 0, and the octet where it starts.

Both tools keep the whole input and the whole output in memory.

## Examples

```sh
ccsds124x0b1_compress --length 720 --robustness 2 --new-mask-period 32 \
    --send-mask-period 64 --uncompressed-period 64 telemetry.raw telemetry.124
ccsds124x0b1_decompress telemetry.124 telemetry.out
```

The numbers of the example are only an illustration.

## Tests

`../main/tools_test.cmake`, run by ctest as `ccsds124x0b1_tools`: compressed files of small runs
compared with octets worked out by hand, round trips of longer ones, refusals and exit statuses.
