// Copyright (c) 2026 Miguel Hernández-Cabronero
// Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
//
// Declaration of the fuzz entry point shared by libFuzzer, AFL++ and the replay
// driver. Every harness includes this header and defines the function.
#ifndef DCO_FUZZ_HPP
#define DCO_FUZZ_HPP

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size);

#endif // DCO_FUZZ_HPP
