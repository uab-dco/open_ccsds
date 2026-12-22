# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Scripted test of the compressor and decompressor tools, run by ctest as
#   cmake -DCOMPRESS=<tool> -DDECOMPRESS=<tool> -DWORK=<scratch dir> -P tools_test.cmake
#
# CMake can write text files only, so the raw images are made of printable characters: every byte
# is a valid sample when D is 8 or 16. The properties checked:
#   - lossless: the decompressed file equals the input;
#   - near-lossless: compressing the decompressed file again gives the same compressed file (the
#     reconstructed samples quantize to the same indices);
#   - a table that the header omits is needed by the decompressor, and with it the result is the
#     same as with the table in the header;
#   - wrong command lines end with status 2, failed operations with status 1.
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

function(expect_different first second)
    expect(1 "${CMAKE_COMMAND}" -E compare_files "${first}" "${second}")
endfunction()

# 8 x 6 x 4 samples: 192 bytes with D = 8, 384 bytes with D = 16.
set(line "ABDGKPVDEFGHHIJJLMNPRUXaabdgkpvzzyxwutsqqqqrrrr0123456789ABCDEF")
string(SUBSTRING "${line}${line}${line}${line}" 0 192 eight)
string(SUBSTRING "${line}${line}${line}${line}${line}${line}${line}" 0 384 sixteen)
file(WRITE "${WORK}/eight.raw" "${eight}")
file(WRITE "${WORK}/sixteen.raw" "${sixteen}")
set(size8 --nx 8 --ny 6 --nz 4 --depth 8)
set(size16 --nx=8 --ny=6 --nz=4 --depth=16)

expect(0 "${COMPRESS}" --help)
expect(0 "${DECOMPRESS}" --help)

# Lossless with every default, then with each coder and a few options.
expect(0 "${COMPRESS}" ${size8} eight.raw a.123)
expect(0 "${DECOMPRESS}" a.123 a.raw)
expect_same(eight.raw a.raw)
foreach(coder sample-adaptive hybrid block-adaptive)
    expect(0 "${COMPRESS}" ${size16} --coder ${coder} --bands 3 --mode full
           --local-sum narrow-neighbor --word-size 4 --layout bil --endian little --signed
           sixteen.raw b.123)
    expect(0 "${DECOMPRESS}" --layout bil --endian little b.123 b.raw)
    expect_same(sixteen.raw b.raw)
    expect(0 "${COMPRESS}" ${size16} --coder ${coder} --order bsq sixteen.raw c.123)
    expect(0 "${DECOMPRESS}" c.123 c.raw)
    expect_same(sixteen.raw c.raw)
endforeach()
# 15-bit samples in the container of 4 bytes would need zero bytes, so the 2-byte container is
# named explicitly here: every ASCII pair is below 2^15.
expect(0 "${COMPRESS}" --nx 8 --ny 6 --nz 4 --depth 15 --coder block-adaptive --block-size 8
       --reference-interval 2 --sample-bytes 2 --layout bip sixteen.raw wide.123)
expect(0 "${DECOMPRESS}" --sample-bytes=2 --layout bip wide.123 wide.raw)
expect_same(sixteen.raw wide.raw)
expect(1 "${DECOMPRESS}" --sample-bytes 3 wide.123 wide.raw)
expect(0 "${COMPRESS}" --nx 2 --ny 3 --nz 2 --depth 4 --coder block-adaptive --restricted
       --signed --layout bip --sample-bytes 1 --interleaving 2 empty.raw never.123 --help)

# Near-lossless: fixed limits per band, relative limits, hybrid initial accumulators from a file.
file(WRITE "${WORK}/accumulators.txt" "0 100\n200 300\n")
set(near ${size8} --bands 2 --mode full --absolute-depth 3 --absolute-limits 1,2,3,4
    --absolute-per-band --relative-depth 4 --relative-limits 9 --theta 3 --damping 2
    --offset-per-band 1,2,3,4 --coder hybrid --initial-accumulators @accumulators.txt)
expect(0 "${COMPRESS}" ${near} eight.raw d.123)
expect(0 "${DECOMPRESS}" d.123 d.raw)
expect_different(eight.raw d.raw)
expect(0 "${COMPRESS}" ${near} d.raw e.123)
expect_same(d.123 e.123)

# Periodic error limit updating: NY = 6 and u = 1 give three periods.
file(WRITE "${WORK}/periodic.txt" "1 1 1 1\n0 0 0 0\n3 2 1 0\n")
set(periodic ${size8} --bands 1 --absolute-depth 2 --absolute-limits @periodic.txt
    --absolute-per-band --relative-depth 3 --relative-limits 7,0,3 --update-period 1)
foreach(coder sample-adaptive hybrid block-adaptive)
    expect(0 "${COMPRESS}" ${periodic} --coder ${coder} eight.raw p.123)
    expect(0 "${DECOMPRESS}" p.123 p.raw)
    expect(0 "${COMPRESS}" ${periodic} --coder ${coder} p.raw q.123)
    expect_same(p.123 q.123)
endforeach()
expect(1 "${COMPRESS}" ${size8} --absolute-depth 2 --absolute-limits 1,1 --update-period 1
       eight.raw x.123)

# Every table that the header may omit, with supplementary tables and user-defined data. In
# reduced mode with P = 1 and NZ = 4, bands 1 to 3 have one weight each; in full mode every band
# has three more.
file(WRITE "${WORK}/init.txt" "1 -2 3\n4 5 -6 7\n-8 9 10 -11\n12 -13 14 -15\n")
file(WRITE "${WORK}/offsets.txt" "1\n-2 3\n-4 5\n-6 0\n")
file(WRITE "${WORK}/table-a.txt" "unsigned 1 1d 3 12 4095 0 0x10 7\n")
file(WRITE "${WORK}/table-b.txt" "signed 10 0d 0 8 -128\n")
file(WRITE "${WORK}/table-c.txt" "float 2 0d 15 10 5 15 0x3C00\n")
set(common ${size8} --bands 1 --mode full --weight-init @init.txt --weight-init-resolution 6
    --weight-offsets @offsets.txt --theta 2 --damping-per-band 1,2,3,0 --offset-per-band 0,0,0,0
    --accumulator-per-band 0,1,2,3 --user-data 200)
set(tables --table table-a.txt --table table-b.txt --table table-c.txt)
set(omit --omit-table weight-init --omit-table weight-offsets --omit-table damping
    --omit-table offset --omit-table accumulator)
set(side --weight-init @init.txt --weight-offsets @offsets.txt --damping-per-band 1,2,3,0
    --offset-per-band 0,0,0,0 --accumulator-per-band 0,1,2,3)
expect(0 "${COMPRESS}" ${common} ${tables} eight.raw f.123)
expect(0 "${DECOMPRESS}" f.123 f.raw)
expect_same(eight.raw f.raw)
expect(0 "${DECOMPRESS}" ${side} f.123 f2.raw)
expect_same(eight.raw f2.raw)
expect(0 "${COMPRESS}" ${common} ${tables} ${omit} eight.raw g.123)
expect_different(f.123 g.123)
expect(1 "${DECOMPRESS}" g.123 g.raw)
expect(1 "${DECOMPRESS}" --weight-init @init.txt --weight-offsets @offsets.txt g.123 g.raw)
expect(0 "${DECOMPRESS}" ${side} g.123 g.raw)
expect_same(eight.raw g.raw)
# the Sample Representative subpart may be left out when every damping and offset is zero
expect(0 "${COMPRESS}" ${size8} --theta 4 --no-representative-subpart eight.raw h.123)
expect(0 "${DECOMPRESS}" h.123 h.raw)
expect_same(eight.raw h.raw)

# Failed operations: status 1.
expect(1 "${COMPRESS}" ${size16} eight.raw x.123)              # raw file of the wrong size
expect(1 "${COMPRESS}" ${size8} missing.raw x.123)
expect(1 "${COMPRESS}" ${size8} . x.123)                       # a directory
expect(1 "${COMPRESS}" --nx 8 --ny 6 --nz 4 --depth 6 eight.raw x.123) # samples out of range
expect(1 "${COMPRESS}" ${size8} --omega 20 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --bands 16 eight.raw x.123)
expect(1 "${DECOMPRESS}" eight.raw x.raw)                      # not a compressed image
expect(1 "${DECOMPRESS}" missing.123 x.raw)
file(WRITE "${WORK}/empty.123" "")
expect(1 "${DECOMPRESS}" empty.123 x.raw)

# Wrong command lines and wrong option values: status 2.
expect(2 "${COMPRESS}" eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} eight.raw)
expect(2 "${COMPRESS}" ${size8} --no-such-option eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --bands 1 --bands 2 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --signed=yes eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} eight.raw x.123 --bands)
expect(2 "${COMPRESS}" ${size8} --bands two eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --coder huffman eight.raw x.123)
expect(2 "${COMPRESS}" --nx 0 --ny 6 --nz 4 --depth 8 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --weight-init 1,2 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --absolute-limits 1 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --absolute-depth 2 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --absolute-depth 2 --absolute-limits 1,2 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --update-period 1 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --theta 1 --damping 1 --damping-per-band 1,1,1,1 eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --omit-table damping eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --omit-table everything eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --table missing.txt eight.raw x.123)
file(WRITE "${WORK}/table-bad.txt" "unsigned 1 1d 3 4 99\n")
expect(2 "${COMPRESS}" ${size8} --table table-bad.txt eight.raw x.123)
expect(2 "${COMPRESS}" ${size8} --coder hybrid --initial-accumulators 1,2 eight.raw x.123)
expect(2 "${DECOMPRESS}" --layout diagonal a.123 x.raw)
expect(2 "${DECOMPRESS}" a.123)
expect(1 "${DECOMPRESS}" --damping-per-band 1,2 a.123 x.raw)

message(STATUS "tools test passed")
