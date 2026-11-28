# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Scripted test of the compressor and decompressor tools, run by ctest as
#   cmake -DCOMPRESS=<tool> -DDECOMPRESS=<tool> -DWORK=<scratch dir> -P tools_test.cmake
# COMPRESS and DECOMPRESS may be lists, so that a tool can be run under another program.
#
# CMake can write text files only, so the input vectors are made of printable characters. With
# F = 8, 16, ... every octet is a valid part of a vector; with F = 12 the second octet of each
# vector must have its four low bits at zero, as those of '0', '@', 'P', '`' and 'p' do.
#
# Properties checked:
#   - the compressed files of a few small runs are the octets worked out by hand from equations 6
#     to 22 (compared as hexadecimal text), which also pins down what each option does;
#   - the decompressed file equals the input;
#   - wrong command lines end with status 2, failed operations with status 1 and no output file.
cmake_minimum_required(VERSION 3.25)

foreach(variable COMPRESS DECOMPRESS WORK)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "tools_test.cmake needs -D${variable}=...")
    endif()
endforeach()
file(MAKE_DIRECTORY "${WORK}")

# expect(<status> <command...>): runs a command and requires its exit status.
function(expect status)
    execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE result
                    OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if(NOT result STREQUAL "${status}")
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "status ${result} instead of ${status}: ${command}\n${output}${errors}")
    endif()
endfunction()

function(expect_same first second)
    expect(0 "${CMAKE_COMMAND}" -E compare_files "${first}" "${second}")
endfunction()

# expect_octets(<file> <hexadecimal digits>): the content of a file.
function(expect_octets path expected)
    file(READ "${WORK}/${path}" octets HEX)
    if(NOT octets STREQUAL expected)
        message(FATAL_ERROR "${path} holds ${octets} instead of ${expected}")
    endif()
endfunction()

# round_trip(<name> <input> <options of the compressor...>)
function(round_trip name input)
    expect(0 ${COMPRESS} ${ARGN} ${input} ${name}.124)
    expect(0 ${DECOMPRESS} ${name}.124 ${name}.raw)
    expect_same(${input} ${name}.raw)
endfunction()

expect(0 ${COMPRESS} --help)
expect(0 ${DECOMPRESS} --help)

# Worked by hand (main/gen_library_samples.cpp shows the bits of the same output vectors).
file(WRITE "${WORK}/aa.raw" "AA")
round_trip(aa aa.raw --length 8)
expect_octets(aa.124 "81b8c82086")

# One bit changes at t = 1; with a new mask period of 2, p is 1 at t = 2 and 4, and not at t = 0.
file(WRITE "${WORK}/acccc.raw" "ACCCC")
round_trip(plain acccc.raw --length 8)
expect_octets(plain.124 "81b8c820c0858083878b")
round_trip(renewed acccc.raw --length=8 --new-mask-period=2)
expect_octets(renewed.124 "81b8c820c085808387c08be0")

# R = 1: f and r are 1 at t = 0 and 1 without any period.
file(WRITE "${WORK}/aaa.raw" "AAA")
round_trip(robust aaa.raw --length 8 --robustness 1)
expect_octets(robust.124 "85b8c82085b8c8208a")

# The send mask and uncompressed periods: at t = 2 and not at t = 1.
round_trip(mask aaa.raw --length 8 --send-mask-period 2)
expect_octets(mask.124 "81b8c820868980")
round_trip(vector aaa.raw --length 8 --uncompressed-period 2)
expect_octets(vector.124 "81b8c8208688e32080")

# F = 12: two octets for each vector, in both files fill bits.
file(WRITE "${WORK}/twelve.raw" "A@A@")
round_trip(twelve twelve.raw --length 12)
expect_octets(twelve.124 "81b9482886")

# The initial mask: its default is all zeros. With M0 = 'A' the mask is sent as another q_0.
file(WRITE "${WORK}/mask-a.raw" "A")
expect(0 ${COMPRESS} --length 8 --initial-mask mask-a.raw aa.raw masked.124)
expect(0 ${DECOMPRESS} masked.124 masked.raw)
expect_same(aa.raw masked.raw)
# q_0: 1, RLE(<M0 XOR (M0<<)>) with M0 = 01000001: M0 XOR (M0<<) = 11000011, ones at 0, 1, 6
# and 7, so the counts are 1, 1, 5, 1. o_0: 10 0000 0, q: 1 0 0 11000011 0 10,
# u: 1 11000110 01000001 (38 bits). o_1: 10 0001 1, u = BE(I, M0) = bits 0 and 6 of 'A' = 11.
expect_octets(masked.124 "8130d719048780")

# Longer streams of several lengths, with every option, and --length given to the decompressor.
set(line "ABDGKPVDEFGHHIJJLMNPRUXaabdgkpvzzyxwutsqqqqrrrr0123456789ABCDEF")
string(REPEAT "${line}" 10 repeated)
string(SUBSTRING "${repeated}" 0 512 long) # a whole number of vectors for every F below
file(WRITE "${WORK}/long.raw" "${long}")
foreach(length 8 16 32 64 128 256)
    round_trip(long${length} long.raw --length ${length} --robustness 2 --new-mask-period 5
               --send-mask-period 7 --uncompressed-period 11)
    expect(0 ${DECOMPRESS} --length ${length} long${length}.124 given${length}.raw)
    expect_same(long.raw given${length}.raw)
endforeach()
round_trip(hexadecimal long.raw --length 0x20 --robustness 7)

# An empty input gives an empty stream, which gives an empty file.
file(WRITE "${WORK}/empty.raw" "")
round_trip(empty empty.raw --length 8)
expect_octets(empty.124 "")

# Failed operations: status 1, and no output file.
file(REMOVE "${WORK}/never")
expect(1 ${COMPRESS} --length 16 aaa.raw never)          # not a whole number of vectors
file(WRITE "${WORK}/filled.raw" "A@AA")
expect(1 ${COMPRESS} --length 12 filled.raw never)       # fill bits at 1 in the second vector
file(WRITE "${WORK}/bad-mask.raw" "AA")
expect(1 ${COMPRESS} --length 12 --initial-mask bad-mask.raw twelve.raw never)
expect(1 ${COMPRESS} --length 8 --initial-mask bad-mask.raw aa.raw never) # two octets for one
expect(1 ${COMPRESS} --length 8 --initial-mask missing aa.raw never)
expect(1 ${COMPRESS} --length 8 missing never)
expect(1 ${COMPRESS} --length 8 . never)                 # a directory
expect(1 ${COMPRESS} --length 8 aa.raw no-such-directory/never)
expect(1 ${DECOMPRESS} --length 16 aa.124 never)         # another F
expect(1 ${DECOMPRESS} long.raw never)                   # not a compressed stream
expect(1 ${DECOMPRESS} missing never)
expect(1 ${DECOMPRESS} aa.124 no-such-directory/never)
if(EXISTS "${WORK}/never")
    message(FATAL_ERROR "a failed operation left an output file")
endif()

# Wrong command lines and wrong option values: status 2.
expect(2 ${COMPRESS} aa.raw never)                       # no --length
expect(2 ${COMPRESS} --length 8 aa.raw)
expect(2 ${COMPRESS} --length 8 aa.raw never extra)
expect(2 ${COMPRESS} --length 0 aa.raw never)
expect(2 ${COMPRESS} --length 65536 aa.raw never)
expect(2 ${COMPRESS} --length eight aa.raw never)
expect(2 ${COMPRESS} --length 8 --robustness 8 aa.raw never)
expect(2 ${COMPRESS} --length 8 --new-mask-period -1 aa.raw never)
expect(2 ${COMPRESS} --length 8 --send-mask-period x aa.raw never)
expect(2 ${COMPRESS} --length 8 --uncompressed-period= aa.raw never)
expect(2 ${COMPRESS} --length 8 --length 8 aa.raw never)
expect(2 ${COMPRESS} --length 8 --no-such-option aa.raw never)
expect(2 ${COMPRESS} --length 8 aa.raw never --robustness)
expect(2 ${COMPRESS} --help=yes --length 8 aa.raw never)
expect(2 ${DECOMPRESS} aa.124)
expect(2 ${DECOMPRESS} --length 0 aa.124 never)
expect(2 ${DECOMPRESS} --robustness 1 aa.124 never)
if(EXISTS "${WORK}/never")
    message(FATAL_ERROR "a wrong command line left an output file")
endif()

message(STATUS "tools test passed")
