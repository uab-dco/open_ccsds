# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Scripted test of the compressor and decompressor tools, run by ctest as
#   cmake -DCOMPRESS=<tool> -DDECOMPRESS=<tool> -DWORK=<scratch dir> -P tools_test.cmake
# COMPRESS and DECOMPRESS may be lists, so that a tool can be run under another program.
#
# CMake can write text files only, so the images are made of printable characters.
#
# Properties checked:
#   - the compressed file of a constant image of 17 x 17 pixels of 8 bits ('A', 65) is the 23
#     octets worked out by hand from 3.2 to 3.9 and 4.1 to 4.5 (the working is in the comments);
#   - the decompressed file of a lossless run equals the input, for 8, 16 and 32-bit samples in both
#     byte orders, signed and unsigned, with every header layout, word length and segment size;
#   - a lossy run (a byte limit, a stop) decompresses to a file of the right size;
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

# expect_size(<file> <bytes>)
function(expect_size path bytes)
    file(SIZE "${WORK}/${path}" size)
    if(NOT size EQUAL bytes)
        message(FATAL_ERROR "${path} has ${size} bytes instead of ${bytes}")
    endif()
endfunction()

# round_trip(<name> <input> <size options...> -- <options of the compressor...>): compresses and
# decompresses with the same image options and requires the same file.
function(round_trip name input)
    cmake_parse_arguments(RT "" "" "IMAGE;CODING" ${ARGN})
    expect(0 ${COMPRESS} ${RT_IMAGE} ${RT_CODING} ${input} ${name}.122)
    expect(0 ${DECOMPRESS} ${RT_IMAGE} ${name}.122 ${name}.raw)
    expect_same(${input} ${name}.raw)
endfunction()

expect(0 ${COMPRESS} --help)
expect(0 ${DECOMPRESS} --help)

# Worked by hand: a constant image of 17 x 17 pixels of 8 bits, every sample 'A' = 65.
#   Padding to 24 x 24 repeats the last column and row. The integer DWT of a constant c: every
#   high-pass value is c - floor(9/16 2c - 1/16 2c + 1/2) = 0 and every low-pass value is c, so
#   after three levels the nine coefficients of LL3 are 65 and the other 567 are 0; the weight of
#   LL3 is 2^3, so the DC coefficients are 520 and the segment is one of nine blocks.
#   BitDepthDC = 11 (1 + ceil(log2 521)), BitDepthAC = 0 (no AC coefficient is not zero).
#   Header, every part present (the default): Part 1A: StartImgFlag 1, EndImgFlag 1, SegmentCount
#   0, BitDepthDC 01011, BitDepthAC 00000, reserved 0, flags 111: 11 00000000 01011 00000 0 111 =
#   c0 16 07. Part 1B: PadRows 7 (24 - 17), reserved 0: 111 00000 = e0. Part 2: SegByteLimit 2^27
#   (the field is 0), DCStop 0, BitPlaneStop 0, StageStop 11, UseFill 0, reserved 0: 27 zeros, 0,
#   00000, 11, 0, 0000 = 00 00 00 00 60. Part 3: S = 9 (20 bits), OptDCSelect 1, OptACSelect 1
#   (the default, optimum selection), reserved 00: 00 00 9c. Part 4: DWTtype 1, reserved 0, ExtendedPixelBitDepthFlag 0, SignedPixels
#   0, PixelBitDepth 1000, ImageWidth 17 (20 bits), TransposeImg 0, CodeWordLength 000 (one byte),
#   CustomWtFlag 0, ten weights of 00 and 11 reserved zeros: 88 00 01 10 00 00 00 00.
#   Data: table 4-8 gives q' = 1 for BitDepthDC 11 and BitDepthAC 0, q = max(q', BitShift(LL3) = 3)
#   = 3, N = 11 - 3 = 8, and the quantized DC are floor(520 / 8) = 65. One gaggle of eight
#   differences (the first value is the reference sample), all 0: the optimum code option (each value
#   costs 1 bit with k = 0, more with any other) is k = 0, identifier 000 (N = 8); the reference sample 01000001; eight first parts of
#   a value 0, each a single 1; there are no second parts. No additional DC bit plane (q = 3 is not
#   above max(BitDepthAC, BitShift(LL3)) = 3) and no AC data. 19 bits: 000 01000001 11111111 padded
#   with zeros to 3 bytes: 08 3f e0.
string(REPEAT "A" 289 constant)
file(WRITE "${WORK}/constant.raw" "${constant}")
round_trip(constant constant.raw IMAGE --width 17 --height 17 --bit-depth 8)
expect_octets(constant.122 "c01607e0000000006000009c8800011000000000083fe0")
# Two segments: a constant image of 32 x 64 is 8 rows of 4 blocks, 32 blocks, so two segments of 16.
# The first has the header above (EndImgFlag 0, so no Part 1B: 80 16 07; S = 16: 00 01 0c;
# ImageWidth 32: 88 00 02 00 ...). The second holds S blocks, so it has Part 1A and 1B only: no part
# is repeated and there is no Part 3 (StartImgFlag 0, EndImgFlag 1, SegmentCount 1, flags 000:
# 40 56 00, PadRows 0: 00). Each body is one gaggle of 16: 000, the reference 01000001 and fifteen
# ones, 26 bits padded to 4 bytes: 08 3f ff c0.
string(REPEAT "A" 2048 constant)
file(WRITE "${WORK}/two.raw" "${constant}")
round_trip(two two.raw IMAGE --width 32 --height 64 --bit-depth 8 CODING --segment-blocks 16)
expect_octets(two.122 "801607000000006000010c8800020000000000083fffc040560000083fffc0")

# Longer images, every layout, both byte orders. The text is the same characters whatever the
# sample size, so that the samples are printable; the values of a 16-bit sample are 0x4141 and so on.
set(line "ABDGKPVDEFGHHIJJLMNPRUXaabdgkpvzzyxwutsqqqqrrrr0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ")
string(REPEAT "${line}" 100 repeated)
string(SUBSTRING "${repeated}" 0 4160 text)          # 40 x 52 = 2080 samples of 2 bytes
file(WRITE "${WORK}/wide.raw" "${text}")
string(SUBSTRING "${repeated}" 0 2080 bytes8)         # 2080 samples of 1 byte
file(WRITE "${WORK}/eight.raw" "${bytes8}")
# Samples of 4 bytes: three printable characters and a byte of value 1 (the bit depth is 25, so the
# top byte is 0 or 1): the last byte of a little endian sample and the first of a big endian one.
string(ASCII 1 one)
set(little32 "")
set(big32 "")
foreach(i RANGE 0 2079)
    math(EXPR at "${i} * 3")
    string(SUBSTRING "${repeated}" ${at} 3 chars)
    string(APPEND little32 "${chars}${one}")
    string(APPEND big32 "${one}${chars}")
endforeach()
file(WRITE "${WORK}/thirty-two-little.raw" "${little32}")
file(WRITE "${WORK}/thirty-two-big.raw" "${big32}")
round_trip(eight eight.raw IMAGE --width 40 --height 52 --bit-depth 8)
round_trip(eight-signed eight.raw IMAGE --width 40 --height 52 --bit-depth 8 --signed)
round_trip(sixteen-little wide.raw IMAGE --width 40 --height 52 --bit-depth 15)
round_trip(sixteen-big wide.raw IMAGE --width 40 --height 52 --bit-depth 15 --byte-order big)
round_trip(thirty-two-little thirty-two-little.raw IMAGE --width 40 --height 52 --bit-depth 25)
round_trip(thirty-two-big thirty-two-big.raw IMAGE --width 40 --height 52 --bit-depth 25
           --byte-order big)
round_trip(sixteen-explicit wide.raw IMAGE --width 40 --height 52 --bit-depth 15 --sample-bytes 2)
# Header layouts, word lengths, segment sizes, custom weights, optimum selection.
set(small_options --width 40 --height 52 --bit-depth 8)
set(small IMAGE ${small_options})
round_trip(segments eight.raw ${small} CODING --segment-blocks 16)
round_trip(every-part eight.raw ${small} CODING --segment-blocks 16 --repeat-header-parts)
round_trip(words eight.raw ${small} CODING --segment-blocks 17 --word-bytes 8 --heuristic-dc
           --heuristic-ac)
round_trip(weights eight.raw ${small} CODING --weights 3,2,1,0,3,2,1,0,3,0)

# Different byte orders of the same bytes are different images: swapping the file swaps the result.
expect(0 ${COMPRESS} --width 40 --height 52 --bit-depth 15 wide.raw wide-little.122)
expect(0 ${DECOMPRESS} --width 40 --height 52 --bit-depth 15 --byte-order big wide-little.122 swapped.raw)
file(READ "${WORK}/wide.raw" wide_hex HEX)
file(READ "${WORK}/swapped.raw" swapped_hex HEX)
string(LENGTH "${wide_hex}" wide_length)
if(wide_hex STREQUAL swapped_hex OR NOT wide_length EQUAL 8320)
    message(FATAL_ERROR "the byte order is not honored")
endif()

# Lossy: a byte limit and a stop give a file of the right size; fewer bytes than lossless.
expect(0 ${COMPRESS} ${small_options} --segment-blocks 16 --rate 64 eight.raw rate.122)
expect(0 ${DECOMPRESS} ${small_options} rate.122 rate.raw)
expect_size(rate.raw 2080)
# 52 rows are 7 rows of 5 blocks with 4 padded rows, so segments of 16, 16 and 3 blocks, the last
# one in the bottom row: its share of 64 octets is half, 64 + 64 + 32 = 160 octets; with
# --full-last-limit 3 * 64 = 192. Both decompress whole (no "incomplete").
expect_size(rate.122 160)
expect(0 ${COMPRESS} ${small_options} --segment-blocks 16 --rate 64 --full-last-limit eight.raw full.122)
expect_size(full.122 192)
foreach(name rate full)
    execute_process(COMMAND ${DECOMPRESS} ${small_options} ${name}.122 ${name}.raw
                    WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE result ERROR_VARIABLE errors)
    if(NOT result STREQUAL "0" OR errors MATCHES "incomplete")
        message(FATAL_ERROR "${name}.122 does not decompress whole: ${result} ${errors}")
    endif()
endforeach()
expect(0 ${COMPRESS} ${small_options} --segment-blocks 16 --bit-plane-stop 3 --stage-stop 2 eight.raw stop.122)
expect(0 ${DECOMPRESS} ${small_options} --reconstruction truncated stop.122 stop.raw)
expect_size(stop.raw 2080)
# Wrong command lines: status 2.
expect(2 ${COMPRESS} eight.raw never.122)                                    # no image options
expect(2 ${COMPRESS} --width 16 --height 52 --bit-depth 8 eight.raw never.122) # width below 17
expect(2 ${COMPRESS} --width 40 --height 52 --bit-depth 26 eight.raw never.122) # depth above the limit
expect(2 ${COMPRESS} ${small_options} --sample-bytes 3 eight.raw never.122)
expect(2 ${COMPRESS} ${small_options} --byte-order middle eight.raw never.122)
expect(2 ${COMPRESS} ${small_options} --weights 1,2,3 eight.raw never.122)
expect(2 ${COMPRESS} ${small_options} --rate 64 --bit-plane-stop 1 eight.raw never.122)
expect(2 ${COMPRESS} ${small_options} --rate 10 --word-bytes 4 eight.raw never.122)
expect(2 ${COMPRESS} ${small_options} --unknown eight.raw never.122)
expect(2 ${DECOMPRESS} ${small_options} --reconstruction best segments.122 never.raw)
expect(2 ${DECOMPRESS} ${small_options} segments.122)
# Failed operations: status 1, and no output file.
file(REMOVE "${WORK}/never.122" "${WORK}/never.raw")
file(WRITE "${WORK}/short.raw" "AAAA")
expect(1 ${COMPRESS} ${small_options} short.raw never.122)                           # not width * height samples
expect(1 ${COMPRESS} ${small_options} missing.raw never.122)
file(WRITE "${WORK}/high.raw" "${bytes8}")
expect(1 ${COMPRESS} --width 40 --height 52 --bit-depth 4 high.raw never.122) # samples above 15
file(WRITE "${WORK}/garbage.122" "xxxxxxxxxxxxxxxx")  # a reserved bit of Part 1A is set
expect(1 ${DECOMPRESS} ${small_options} garbage.122 never.raw)
expect(1 ${DECOMPRESS} ${small_options} --signed segments.122 never.raw)             # the header says unsigned
expect(1 ${DECOMPRESS} --width 41 --height 52 --bit-depth 8 segments.122 never.raw) # another width
foreach(never IN ITEMS never.122 never.raw)
    if(EXISTS "${WORK}/${never}")
        message(FATAL_ERROR "${never} was written by a failed operation")
    endif()
endforeach()
