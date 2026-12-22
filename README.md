# openCCSDS

**Documentation: https://uab-dco.github.io/open_ccsds/**

Open-source C++ implementations of the CCSDS data compression standards, based on the published Blue
Books. Each standard has a header-only library (a C++17 core meant for hardware synthesis under a
C++23 software layer) and a command-line compressor and decompressor. Made by the
[Data Compression Observatory](https://dco.uab.cat/) (DCO), Universitat Autònoma de Barcelona.

[![121.0-B-3](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds121x0b3.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds121x0b3.yml) [![122.0-B-2](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x0b2.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x0b2.yml) [![122.1-B-1](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x1b1.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x1b1.yml) [![123.0-B-2](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds123x0b2.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds123x0b2.yml) [![124.0-B-1](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds124x0b1.yml/badge.svg)](https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds124x0b1.yml)

## Standards

| Directory | Standard |
|---|---|
| [`ccsds121x0b3/`](ccsds121x0b3/) | CCSDS 121.0-B-3, lossless data compression |
| [`ccsds122x0b2/`](ccsds122x0b2/) | CCSDS 122.0-B-2, image data compression |
| [`ccsds122x1b1/`](ccsds122x1b1/) | CCSDS 122.1-B-1, spectral preprocessing transform |
| [`ccsds123x0b2/`](ccsds123x0b2/) | CCSDS 123.0-B-2, lossless and near-lossless multispectral and hyperspectral image compression |
| [`ccsds124x0b1/`](ccsds124x0b1/) | CCSDS 124.0-B-1, compression of fixed-length housekeeping data |

`common/` holds the code shared by the standards and `devtool/` the build tools.

## Build

In a container (podman or docker): `devtool/bin/dco-run build-base` once, then
`devtool/bin/dco-run check bin-dev`. Without it: CMake 3.25 or later, Ninja and Clang 19 or later.

## License

`Apache-2.0 OR BSD-3-Clause`, at your option: see `LICENSE-APACHE`, `LICENSE-BSD-3-Clause` and `NOTICE`.
