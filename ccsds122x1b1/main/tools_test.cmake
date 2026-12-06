# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Scripted test of the compressor and decompressor tools, run by ctest as
#   cmake -DCOMPRESS=<tool> -DDECOMPRESS=<tool> -DWORK=<scratch dir> -P tools_test.cmake
# COMPRESS and DECOMPRESS may be lists, so that a tool can be run under another program.
#
# CMake can write text files only, so the cubes are made of printable characters.
#
# Properties checked:
#   - the compressed file of a constant cube of 17 x 17 x 1 samples of 8 bits ('A', 65), with the
#     identity transform and the defaults of the tool, is the 32 octets worked out by hand from
#     the standard (the working is in the comments);
#   - the decompressed file of a lossless run equals the input, for every transform, every layout,
#     both byte orders, signed and unsigned samples, several collections, code words of 3 bytes
#     and the Setup Metadata policies;
#   - the AAT with Q and V from files writes the transformed bands and the side information;
#   - a lossy run (a downshift), the float DWT and a cut image give a file of the right size;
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

# round_trip(<name> <input> CUBE <options of the cube...> CODING <options of the compressor...>):
# compresses and decompresses and requires the same file. The decompressor is given the options of
# the cube and the options of CODING that it takes (DECODING).
function(round_trip name input)
    cmake_parse_arguments(RT "" "" "CUBE;CODING;DECODING" ${ARGN})
    expect(0 ${COMPRESS} ${RT_CUBE} ${RT_CODING} ${input} ${name}.122)
    expect(0 ${DECOMPRESS} ${RT_CUBE} ${RT_DECODING} ${name}.122 ${name}.raw)
    expect_same(${input} ${name}.raw)
endfunction()

expect(0 ${COMPRESS} --help)
expect(0 ${DECOMPRESS} --help)

# Worked by hand: a constant cube of 17 x 17 x 1 samples of 8 bits, every sample 'A' = 65, the
# identity transform, U = D = 0, and the defaults of the tool: W = 1, User-Defined Data 0, Setup
# Metadata in every collection, S' = 18 (the smallest multiple of ceil(17 / 8) = 3 that is at least
# 16, the default of --blocks-per-segment) and R = 1 (the default of --segments-per-collection: the
# segments of a band, so that the cube is one collection).
#   The collection header (tables 5-1 and 5-2). The band has 9 blocks of 8 x 8 (24 x 24 after
#   padding), so with S' = 18 it is one segment and Segments per Band is 1. Table 5-1:
#   User-Defined Data 00; Segments per Band 00 01; First 1, Last 1, Setup Metadata 1 and five
#   reserved zeros: 111 00000 = e0. Table 5-2: NTZ 00 01; U 0 and D 0: 00; unsigned 0, reserved
#   000, bit depth 8 (1000): 08; W 1 (001), reserved 000, identity (00): 20. 9 octets, a multiple
#   of W, so no padding: 00 00 01 e0 00 01 00 08 20.
#   The coded band is a frame of 17 x 17 pixels for the 2D coder of CCSDS 122.0-B-2 with the
#   integer DWT, unsigned pixels of 25 bits (the largest depth that table 3-1 allows, the value
#   that 5.3.2 recommends for R) and the lossless settings: one segment of 9 blocks.
#   Padding to 24 x 24 repeats the last column and row. The integer DWT of a constant c: every
#   high-pass value is c - floor(9/16 2c - 1/16 2c + 1/2) = 0 and every low-pass value is c, so
#   after three levels the nine coefficients of LL3 are 65 and the other 567 are 0; the weight of
#   LL3 is 2^3, so the DC coefficients are 520 and the segment is one of nine blocks.
#   BitDepthDC = 11 (1 + ceil(log2 521)), BitDepthAC = 0 (no AC coefficient is not zero).
#   Header, every part present: Part 1A: StartImgFlag 1, EndImgFlag 1, SegmentCount 0, BitDepthDC
#   01011, BitDepthAC 00000, reserved 0, flags 111: 11 00000000 01011 00000 0 111 = c0 16 07.
#   Part 1B: PadRows 7 (24 - 17), reserved 0: 111 00000 = e0. Part 2: SegByteLimit 2^27 (the
#   field is 0), DCStop 0, BitPlaneStop 0, StageStop 11, UseFill 0, reserved 0: 27 zeros, 0,
#   00000, 11, 0, 0000 = 00 00 00 00 60. Part 3: S = 9 (20 bits), OptDCSelect 0, OptACSelect 0,
#   reserved 00: 00 00 90. Part 4: DWTtype 1, reserved 0, ExtendedPixelBitDepthFlag 1 (25 is above
#   16), SignedPixels 0, PixelBitDepth 1001 (25 - 16 = 9): 1 0 1 0 1001 = a9; ImageWidth 17 (20
#   bits), TransposeImg 0, CodeWordLength 000 (one byte), CustomWtFlag 0, ten weights of 00 and
#   11 reserved zeros: 00 01 10 00 00 00 00.
#   Data: table 4-8 gives q' = 1 for BitDepthDC 11 and BitDepthAC 0, q = max(q', BitShift(LL3) = 3)
#   = 3, N = 11 - 3 = 8, and the quantized DC are floor(520 / 8) = 65. One gaggle of eight
#   differences (the first value is the reference sample), all 0: the heuristic of table 4-10 gives
#   code option k = 0, identifier 000 (N = 8); the reference sample 01000001; eight first parts of
#   a value 0, each a single 1; there are no second parts. No additional DC bit plane (q = 3 is not
#   above max(BitDepthAC, BitShift(LL3)) = 3) and no AC data. 19 bits: 000 01000001 11111111 padded
#   with zeros to 3 bytes: 08 3f e0.
string(REPEAT "A" 289 constant)
file(WRITE "${WORK}/constant.raw" "${constant}")
set(constant_cube --width 17 --height 17 --bands 1 --bit-depth 8 --transform identity)
round_trip(constant constant.raw CUBE ${constant_cube})
expect_octets(constant.122
    "000001e00001000820c01607e00000000060000090a900011000000000083fe0")

# Cubes of printable characters. The text is the same characters whatever the sample size, so that
# the samples are printable: the values of a 16-bit sample are 0x4141 and so on.
set(line "ABDGKPVDEFGHHIJJLMNPRUXaabdgkpvzzyxwutsqqqqrrrr0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ")
string(REPEAT "${line}" 100 repeated)
string(SUBSTRING "${repeated}" 0 867 small8)      # 17 x 17 x 3 samples of 1 byte
string(SUBSTRING "${repeated}" 0 1734 small16)    # the same cube in 2 bytes
string(SUBSTRING "${repeated}" 0 4160 large8)     # 40 x 52 x 2 samples of 1 byte
file(WRITE "${WORK}/small8.raw" "${small8}")
file(WRITE "${WORK}/small16.raw" "${small16}")
file(WRITE "${WORK}/large8.raw" "${large8}")
set(small8_cube --width 17 --height 17 --bands 3 --bit-depth 8)
set(small16_cube --width 17 --height 17 --bands 3 --bit-depth 15)
set(large8_cube --width 40 --height 52 --bands 2 --bit-depth 8)

# Every transform, every layout, both byte orders, signed and unsigned.
round_trip(identity-bsq small8.raw CUBE ${small8_cube} --transform identity)
round_trip(identity-signed small8.raw CUBE ${small8_cube} --transform identity --signed)
round_trip(iwt-bip small8.raw CUBE ${small8_cube} --transform iwt --layout bip)
round_trip(iwt-bil-big small16.raw CUBE ${small16_cube} --transform iwt --layout bil
           --byte-order big)
round_trip(identity-bip-little small16.raw CUBE ${small16_cube} --transform identity
           --layout bip --sample-bytes 2)
round_trip(pot small8.raw CUBE ${small8_cube} --transform pot --region-height 4
           CODING --omega 12)
round_trip(pot-stable-signed small16.raw CUBE --width 17 --height 17 --bands 3 --bit-depth 16
           --transform pot --signed
           --region-height 8 --layout bil --byte-order big CODING --omega 16 --flip-mode stable)
round_trip(pot-upshifted small8.raw CUBE ${small8_cube} --transform pot --region-height 1
           --upshift 3)
# Segments, collections, words and the Setup Metadata policies of 5.4.
set(many --blocks-per-segment 20 --segments-per-collection 1)
round_trip(collections large8.raw CUBE ${large8_cube} --transform iwt ${many}
           CODING --word-bytes 3 --setup first --user-data 90 DECODING --word-bytes 3)
round_trip(never large8.raw CUBE ${large8_cube} --transform identity ${many}
           CODING --setup never)
round_trip(words large8.raw CUBE ${large8_cube} --transform identity --word-bytes 8)
round_trip(pot-collections large8.raw CUBE ${large8_cube} --transform pot --region-height 16
           ${many} CODING --omega 10)

# The AAT: Q and V from files (two regions of F = 16 lines that share the one pair, --aat-share 1),
# the transformed bands out. The two output bands are the first two
# of the input, so the 4-byte signed raw output is those bands with three zero bytes after each
# sample (little endian).
file(WRITE "${WORK}/q.txt" "1 0 0\n0 1 0\n")
file(WRITE "${WORK}/v.txt" "0 0 0\n")
set(aat_options --transform aat --transformed-bands 2 --region-height 16)
expect(0 ${COMPRESS} ${small8_cube} ${aat_options} --aat-share 1 --aat-q q.txt --aat-v v.txt
       small8.raw aat.122)
expect(0 ${DECOMPRESS} ${small8_cube} ${aat_options} --side-info aat.txt aat.122 aat.raw)
expect_size(aat.raw 2312)    # 17 * 17 * 2 samples of 4 bytes
string(SUBSTRING "${small8}" 0 578 two_bands)
file(WRITE "${WORK}/two.raw" "${two_bands}")
file(READ "${WORK}/two.raw" two_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "\\1000000" widened "${two_hex}")
expect_octets(aat.raw "${widened}")
file(READ "${WORK}/aat.txt" side_info)
set(region_0 "region 0 psi 0\nv 0 0 0\nq 1 0 0\nq 0 1 0\n")
set(region_1 "region 1 psi 0\nv 0 0 0\nq 1 0 0\nq 0 1 0\n")
if(NOT side_info STREQUAL "${region_0}${region_1}")
    message(FATAL_ERROR "the side information is: ${side_info}")
endif()
# Psi 2, one pair of Q and V for the 2 regions of the cube (2^3 regions share it), samples of 2
# bytes in big endian order.
expect(0 ${COMPRESS} ${small16_cube} ${aat_options} --psi 2 --aat-share 3 --aat-q q.txt
       --aat-v v.txt --byte-order big small16.raw aat2.122)
expect(0 ${DECOMPRESS} ${small16_cube} ${aat_options} --byte-order big --sample-bytes 4
       --side-info aat2.txt aat2.122 aat2.raw)
expect_size(aat2.raw 2312)
file(READ "${WORK}/aat2.txt" side_info)
string(REPLACE "psi 0" "psi 2" psi_2 "${region_0}${region_1}")
if(NOT side_info STREQUAL "${psi_2}")
    message(FATAL_ERROR "the side information is: ${side_info}")
endif()

# Lossy: a downshift and the float DWT give a file of the right size. (An image that is cut gives
# status 0 and the message "incomplete"; it is covered by fuzz_tools_roundtrip, because a cut
# file has zero bytes, which CMake cannot write.)
expect(0 ${COMPRESS} ${large8_cube} --transform iwt --downshift 3 large8.raw lossy.122)
expect(0 ${DECOMPRESS} ${large8_cube} --transform iwt --downshift 3 lossy.122 lossy.raw)
expect_size(lossy.raw 4160)
expect(0 ${COMPRESS} ${large8_cube} --transform iwt --float large8.raw float.122)
expect(0 ${DECOMPRESS} ${large8_cube} --transform iwt --float float.122 float.raw)
expect_size(float.raw 4160)

# Wrong command lines: status 2.
set(good ${small8_cube} --transform identity)
expect(2 ${COMPRESS} small8.raw never.122)                                        # no cube options
expect(2 ${COMPRESS} --width 16 --height 17 --bands 3 --bit-depth 8 --transform identity small8.raw never.122)
expect(2 ${COMPRESS} --width 17 --height 17 --bands 0 --bit-depth 8 --transform identity small8.raw never.122)
expect(2 ${COMPRESS} --width 17 --height 17 --bands 3 --bit-depth 17 --transform identity small8.raw never.122)
expect(2 ${COMPRESS} ${small8_cube} --transform kl small8.raw never.122)
expect(2 ${COMPRESS} ${good} --layout bip-ish small8.raw never.122)
expect(2 ${COMPRESS} ${good} --byte-order middle small8.raw never.122)
expect(2 ${COMPRESS} ${good} --sample-bytes 3 small8.raw never.122)
expect(2 ${COMPRESS} ${small16_cube} --transform identity --sample-bytes 1 small16.raw never.122)
expect(2 ${COMPRESS} ${good} --upshift 6 small8.raw never.122)                    # U - D above 5
expect(2 ${COMPRESS} ${good} --word-bytes 9 small8.raw never.122)
expect(2 ${COMPRESS} ${small8_cube} --transform pot small8.raw never.122)         # no --region-height
expect(2 ${COMPRESS} ${small8_cube} --transform pot --region-height 3 small8.raw never.122)
expect(2 ${COMPRESS} ${small8_cube} --transform pot --region-height 4 --omega 17 small8.raw never.122)
expect(2 ${COMPRESS} ${small8_cube} --transform pot --region-height 4 --flip-mode no small8.raw never.122)
expect(2 ${COMPRESS} ${good} --setup sometimes small8.raw never.122)
expect(2 ${COMPRESS} ${good} --blocks-per-segment 17 --segments-per-collection 1 small8.raw never.122)  # equation 92
expect(2 ${COMPRESS} ${small8_cube} ${aat_options} small8.raw never.122)           # no Q and V
expect(2 ${COMPRESS} ${small8_cube} ${aat_options} --aat-q q.txt --aat-v missing.txt small8.raw never.122)
file(WRITE "${WORK}/short-q.txt" "1 0 0\n")
expect(2 ${COMPRESS} ${small8_cube} ${aat_options} --aat-q short-q.txt --aat-v v.txt small8.raw never.122)
file(WRITE "${WORK}/bad-q.txt" "1 0 x\n")
expect(2 ${COMPRESS} ${small8_cube} ${aat_options} --aat-q bad-q.txt --aat-v v.txt small8.raw never.122)
file(WRITE "${WORK}/big-q.txt" "1 0 4294967296\n0 1 0\n")
expect(2 ${COMPRESS} ${small8_cube} ${aat_options} --aat-q big-q.txt --aat-v v.txt small8.raw never.122)
expect(2 ${COMPRESS} ${good} --unknown small8.raw never.122)
expect(2 ${COMPRESS} ${good} small8.raw)                                           # no output file
expect(2 ${DECOMPRESS} ${good} --omega 12 identity-bsq.122 never.raw)             # a header option
expect(2 ${DECOMPRESS} ${good} identity-bsq.122)
expect(2 ${DECOMPRESS} --width 17 --height 17 --bit-depth 8 --transform identity identity-bsq.122 never.raw)
# Failed operations: status 1, and no output file.
file(REMOVE "${WORK}/never.122" "${WORK}/never.raw")
file(WRITE "${WORK}/short.raw" "AAAA")
expect(1 ${COMPRESS} ${good} short.raw never.122)                                  # not NX * NY * NZ samples
expect(1 ${COMPRESS} ${good} missing.raw never.122)
expect(1 ${COMPRESS} --width 17 --height 17 --bands 3 --bit-depth 4 --transform identity small8.raw never.122)  # samples above 15
file(WRITE "${WORK}/garbage.122" "xxxxxxxxxxxxxxxx")  # Segments per Band 0x7878
expect(1 ${DECOMPRESS} ${good} garbage.122 never.raw)
file(WRITE "${WORK}/tiny.122" "xx")                    # not even the first header
expect(1 ${DECOMPRESS} ${good} tiny.122 never.raw)
expect(1 ${DECOMPRESS} ${good} missing.122 never.raw)
expect(1 ${DECOMPRESS} ${good} --signed identity-bsq.122 never.raw)                # the header says unsigned
expect(1 ${DECOMPRESS} --width 18 --height 17 --bands 3 --bit-depth 8 --transform identity identity-bsq.122 never.raw)
foreach(never IN ITEMS never.122 never.raw)
    if(EXISTS "${WORK}/${never}")
        message(FATAL_ERROR "${never} was written by a failed operation")
    endif()
endforeach()
