# Compliance

!!! info "Definition"
    A compliant bitstream is any bitstream that a compressor following the standard and its
    recommendations could have produced, in particular one that codes each block with the shortest
    code option.

Compliance is measured against the test vectors published by CCSDS SLS-DC and SLS-MHDC. Every
compressed output that the data give with its input is reproduced bit for bit, and every header
given without an image is reproduced
(see the notes on [122.0-B-2](ccsds122x0b2/architecture.md) and
[123.0-B-2](ccsds123x0b2/architecture.md)). Cases outside the limits of the current issue are not run.

## Files that a decompressor must refuse

| Standard | Refused | Accepted |
|---|---|---|
| 121.0-B-3 | 13707 of 13707 | none |
| 123.0-B-2 | 9471 of 9554 (757 of them in a separate run, over 2^26 samples) | 83 |

The 83 accepted 123.0-B-2 files are reproduced byte for byte by the compressor, and no clause of the
standard was found that they break. For 17 of them the test data themselves show that the header,
which their label blames, is valid.

To match these data, the decompressors also refuse a tie between code options broken in another
order than the recommended one, and padding samples that are not zero after preprocessing.

No test vectors have been used for 122.1-B-1.
