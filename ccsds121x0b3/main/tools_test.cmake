# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Scripted test of the compressor and decompressor tools, run by ctest as
#   cmake -DCOMPRESS=<tool> -DDECOMPRESS=<tool> -DWORK=<scratch dir> -P tools_test.cmake
# COMPRESS and DECOMPRESS may be lists, so that a tool can be run under another program.
#
# CMake can write text files only, so the samples are printable characters. With --resolution 8 each
# character is one sample; with --resolution 16 two characters are one sample (so, in the order
# 'AB', the little endian value 0x4241 and the big endian value 0x4142).
#
# Properties checked:
#   - the compressed files of a few small runs are the octets worked out by hand from table 7-1 and
#     tables 3-2 and 5-1 (compared as hexadecimal text), which also pins down the header fields;
#   - the decompressed file equals the input, for every set of options;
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
    expect(0 ${COMPRESS} ${ARGN} ${input} ${name}.121)
    expect(0 ${DECOMPRESS} ${name}.121 ${name}.raw)
    expect_same(${input} ${name}.raw)
endfunction()

expect(0 ${COMPRESS} --help)
expect(0 ${DECOMPRESS} --help)

# Worked by hand. The header of table 7-1 for n = 8, J = 8, r = 1, the basic set, unsigned samples,
# the unit-delay predictor, B = 1 and N = 8 is 09 20 07 00 00 00 00 00 00 00 00 07 (see
# vectors-container.md). Eight samples 'A' (65 = 01000001) are one block, all zeros after the
# reference sample: ID 0000, the reference sample 01000001, the codeword 1 of a run of one block:
# 0000 01000001 1 and three fill bits, 04 18.
file(WRITE "${WORK}/eight.raw" "AAAAAAAA")
round_trip(eight eight.raw --resolution 8 --block-size 8 --reference-interval 1)
expect_octets(eight.121 "0920070000000000000000070418")
# Three samples are padded with the last one; N - 1 = 2.
file(WRITE "${WORK}/three.raw" "AAA")
round_trip(three three.raw --resolution 8 --block-size 8 --reference-interval 1)
expect_octets(three.121 "0920070000000000000000020418")
# B = 8: the first octet is 0 111 1 001 = 79, and the file of 14 octets is made 16.
round_trip(wide eight.raw --resolution 8 --block-size 8 --reference-interval 1 --word-size 8)
expect_octets(wide.121 "79200700000000000000000704180000")
# B = 5: 14 octets are made 15.
round_trip(five eight.raw --resolution 8 --block-size 8 --reference-interval 1 --word-size 5)
expect_octets(five.121 "492007000000000000000007041800")
# The two's complement sense changes only the data sense bit: 09 00 07.
round_trip(signed eight.raw --resolution 8 --block-size 8 --reference-interval 1 --sense signed)
expect_octets(signed.121 "0900070000000000000000070418")
# The options spelled with =, and the default byte order, big and little.
round_trip(equals eight.raw --resolution=8 --block-size=8 --reference-interval=1)
expect_same(eight.121 equals.121)
file(WRITE "${WORK}/ab.raw" "AB")
file(WRITE "${WORK}/ba.raw" "BA")
round_trip(little ab.raw --resolution 16 --block-size 8 --reference-interval 1)
expect(0 ${COMPRESS} --resolution 16 --block-size 8 --reference-interval 1 --byte-order big
       ba.raw big.121)
expect_same(little.121 big.121)
expect(0 ${DECOMPRESS} --byte-order big big.121 swapped.raw)
expect_same(ba.raw swapped.raw)
expect(0 ${DECOMPRESS} big.121 little.raw)
expect_same(ab.raw little.raw)

# Longer data, every preprocessor, block size, set, sense and word size.
set(line "ABDGKPVDEFGHHIJJLMNPRUXaabdgkpvzzyxwutsqqqqrrrr0123456789ABCDEF")
string(REPEAT "${line}" 10 repeated)
string(SUBSTRING "${repeated}" 0 512 long) # a whole number of samples for every n below
file(WRITE "${WORK}/long.raw" "${long}")
foreach(block 8 16 32 64)
    foreach(mode absent bypass unit-delay)
        round_trip(long_${block}_${mode} long.raw --resolution 8 --block-size ${block}
                   --preprocessor ${mode} --reference-interval 5)
    endforeach()
endforeach()
foreach(word RANGE 1 8)
    round_trip(word${word} long.raw --resolution 8 --word-size ${word})
endforeach()
round_trip(restricted long.raw --resolution 8 --restricted --reference-interval 300)
round_trip(signed_long long.raw --resolution 8 --sense signed --preprocessor bypass)
round_trip(n7 long.raw --resolution 7)
expect(0 ${COMPRESS} --resolution 16 --block-size 32 --byte-order big long.raw n16.121)
expect(0 ${DECOMPRESS} --byte-order big n16.121 n16.raw)
expect_same(long.raw n16.raw)
string(SUBSTRING "${long}" 0 510 long510) # 170 samples of 3 octets
file(WRITE "${WORK}/long510.raw" "${long510}")
round_trip(n24 long510.raw --resolution 24 --sense signed --reference-interval 4096)
string(SUBSTRING "${long}" 0 500 long500) # 125 samples of 4 octets
file(WRITE "${WORK}/long500.raw" "${long500}")
round_trip(n32 long500.raw --resolution 32 --block-size 64)
round_trip(hexadecimal long.raw --resolution 0x8 --reference-interval 0x40)

# Failed operations: status 1, and no output file.
file(REMOVE "${WORK}/never")
expect(1 ${COMPRESS} --resolution 16 three.raw never)            # not a whole number of samples
expect(1 ${COMPRESS} --resolution 6 eight.raw never)              # 65 is not a 6-bit sample
file(WRITE "${WORK}/empty.raw" "")
expect(1 ${COMPRESS} --resolution 8 empty.raw never)             # no samples: no file (N - 1)
expect(1 ${COMPRESS} --resolution 8 missing never)
expect(1 ${COMPRESS} --resolution 8 . never)                     # a directory
expect(1 ${COMPRESS} --resolution 8 eight.raw no-such-directory/never)
expect(1 ${DECOMPRESS} long.raw never)                            # not a compressed file
expect(1 ${DECOMPRESS} missing never)
expect(1 ${DECOMPRESS} eight.121 no-such-directory/never)
# A file with an octet after its end (cmake -E cat joins files byte for byte).
file(WRITE "${WORK}/extra.txt" "x")
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat eight.121 extra.txt OUTPUT_FILE "${WORK}/after.121"
                WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE joined)
if(NOT joined EQUAL 0)
    message(FATAL_ERROR "cmake -E cat failed")
endif()
expect(1 ${DECOMPRESS} after.121 never)
# Files cut after the header and inside it. Only CMake is needed by the rest of this test; cutting a
# binary file needs head, so these two are skipped where it is missing.
find_program(HEAD head)
if(HEAD)
    foreach(size 12 6 13)
        execute_process(COMMAND "${HEAD}" -c ${size} eight.121 OUTPUT_FILE "${WORK}/cut${size}.121"
                        WORKING_DIRECTORY "${WORK}")
        expect(1 ${DECOMPRESS} cut${size}.121 never)
    endforeach()
endif()
if(EXISTS "${WORK}/never")
    message(FATAL_ERROR "a failed operation left an output file")
endif()

# Wrong command lines and wrong option values: status 2.
expect(2 ${COMPRESS} eight.raw never)                             # no --resolution
expect(2 ${COMPRESS} --resolution 8 eight.raw)
expect(2 ${COMPRESS} --resolution 8 eight.raw never extra)
expect(2 ${COMPRESS} --resolution 0 eight.raw never)
expect(2 ${COMPRESS} --resolution 33 eight.raw never)
expect(2 ${COMPRESS} --resolution eight eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --block-size 12 eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --reference-interval 0 eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --reference-interval 4097 eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --word-size 0 eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --word-size 9 eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --sense negative eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --preprocessor delay eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --byte-order middle eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --preprocessor absent --sense signed eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --restricted=yes eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --resolution 8 eight.raw never)
expect(2 ${COMPRESS} --resolution 8 --no-such-option eight.raw never)
expect(2 ${COMPRESS} --resolution 8 eight.raw never --block-size)
expect(2 ${COMPRESS} --help=yes --resolution 8 eight.raw never)
expect(2 ${DECOMPRESS} eight.121)
expect(2 ${DECOMPRESS} --byte-order middle eight.121 never)
expect(2 ${DECOMPRESS} --resolution 8 eight.121 never)
if(EXISTS "${WORK}/never")
    message(FATAL_ERROR "a wrong command line left an output file")
endif()

message(STATUS "tools test passed")
