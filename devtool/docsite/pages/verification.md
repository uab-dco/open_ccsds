# Fuzzer-based development

A compressor that runs without crashing can still be wrong: its output has to be what the standard
says, so that a decompressor built by someone else can read it. Verifying openCCSDS means gathering
evidence of two things: that the code follows the text of each standard, and that it behaves well on
any input, damaged and hostile inputs included. That evidence is part of the repository, so anyone
can run it again.

## Test cases

The starting point is the text. Hand-made cases come from the tables, equations and worked examples
of the Blue Books and Green Books, and their expected outputs are worked out by hand, never copied
from what the code produced.

Every test is written as a fuzz harness, a small program that takes a file and exercises one part of
the code with it, and a test case is simply one of those files. The same files are therefore the
regression tests, the starting points of the fuzzers and the workloads of the coverage and Valgrind
runs.

## Beyond the hand-made cases

Hand-made cases cover what their author had in mind. To go further, each harness reads a compact
description: a few bytes for the parameters, then the data or a seed for them. A handful of bytes
can ask for long runs, abrupt changes, extreme values or the largest size of a dimension, which lets
a fuzzer reach new behavior quickly. Small building blocks are checked on their own, and whole
compressors and decompressors are checked end to end through their public interface.

## What counts as correct

For an arbitrary input there is no expected output, so the harnesses check what must always hold:
losslessly compressed data decompress to the original, a truncated stream is reported as such, and
whatever a decompressor accepts from arbitrary bytes can be compressed again into an equivalent
result. The code is also compared with reference models written separately from the text, and with
literal transcriptions of the printed tables. Finally, the test vectors published by CCSDS are
compared byte for byte, with the results on the [Compliance](compliance.md) page.

## Tools

The cases run under AddressSanitizer, UndefinedBehaviorSanitizer and Valgrind, and the harnesses are
fuzzed with libFuzzer and AFL++. The code is also checked statically with clang-tidy, cppcheck, GCC
`-fanalyzer` and the Clang static analyzer. Coverage of the library code is measured with llvm-cov,
by lines, branches and modified condition/decision coverage (MC/DC).
