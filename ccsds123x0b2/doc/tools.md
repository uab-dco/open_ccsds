# CCSDS 123.0-B-2 tools

<div class="downloads" id="download" data-standard="ccsds123x0b2"><a href="https://github.com/uab-dco/open_ccsds/releases/latest">Download the latest release</a></div>

CCSDS 123.0-B-2 compresses multispectral and hyperspectral images, lossless or near-lossless. This
page describes how to use this implementation of it: the [library](#library) and the two
command-line [tools](#tools). The [overview](architecture.md) explains how it is built.

## Library

The public interface is `<ccsds123x0b2/ccsds123.hpp>` (C++23, namespace `ccsds123`); its first
comment gives the order of the calls. Images are raw images in memory (`raw_image.hpp`): the
NX x NY x NZ samples and nothing else, in the BSQ, BIP or BIL layout, each sample in 1, 2 or 4
bytes with at least D bits, big or little endian. A signed sample is two's complement over all
the bytes of its container. All memory is the caller's; errors are `std::expected` values.

`decompress()` takes exactly one compressed image: its length must be known, because the hybrid
coder is decoded from its end. It refuses bytes after the end of the compressed image, a size that
is not a multiple of the output word, and fill bits that are not zero.

Information that the compressed image does not carry and that the decompressor's caller supplies:
the tables that the header may omit (weight initialization, weight exponent offsets, damping,
offset, accumulator initialization). Nothing else is needed.

## Tools

`ccsds123x0b2_compress` and `ccsds123x0b2_decompress` work on files: one raw image and one
compressed image. `--help` of each is the complete description of its options; this section gives
the form and examples. Exit status: 0 success, 1 the operation failed, 2 the command line or an
option value is wrong. One line on stderr says why.

```sh
# lossless, every default: reduced mode, P = 0, sample-adaptive coder, BIL encoding order
ccsds123x0b2_compress --nx 512 --ny 680 --nz 224 --depth 16 --signed in.raw out.123
ccsds123x0b2_decompress out.123 back.raw

# near-lossless, hybrid coder, BIP raw file in little endian
ccsds123x0b2_compress --nx 512 --ny 680 --nz 224 --depth 12 --layout bip --endian little \
    --bands 3 --mode full --local-sum wide-neighbor --coder hybrid --absolute-depth 4 \
    --absolute-limits 3 --theta 2 --damping 1 --offset 1 in.raw out.123
ccsds123x0b2_decompress --layout bip --endian little out.123 back.raw
```

Form of the command line:

- Every parameter of the standard is one option with a number or a word. The fidelity control
  method follows from which of `--absolute-depth` and `--relative-depth` are given; periodic
  error limit updating from `--update-period`; custom weight initialization from `--weight-init`.
- Options that give a table take a LIST: numbers separated by commas, or `@FILE` with the numbers
  in a text file, separated by white space or commas.
- A per-band table appears in the header unless it is named in `--omit-table`. The decompressor
  takes the omitted tables with the same option names and the same lists
  (`--weight-init`, `--weight-offsets`, `--damping-per-band`, `--offset-per-band`,
  `--accumulator-per-band`).
- Each supplementary information table is one text file (`--table`, repeatable, in header order):
  `TYPE PURPOSE STRUCTURE USER DEPTHS... ELEMENTS...`.
- Periodic error limit values go in the LIST of `--absolute-limits` or `--relative-limits`: for
  update period 0, 1, ... one value, or NZ values with band-dependent assignment.

Order of the weight lists (the order of the header tables): for each band z, in full prediction
mode the directional values (three for `--weight-init`: N, W, NW; one, the intra-band offset,
for `--weight-offsets`), then the values for bands z - 1 down to z - min(z, P).

The decompressor tool writes only the raw image. It does not print or write the other contents of
the header (image dimensions, supplementary information tables, user-defined data) or the periodic
error limit values; the library gives all of them.

The tools are tested as programs by `main/tools_test.cmake` (ctest `ccsds123x0b2_tools`).
