# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Test of the tool verify_samples (main/verify_samples.cpp) without the external vectors, on the
# synthetic vectors of sample/in/verify_samples_selftest, which main/gen_verify_samples.cpp makes
# with the independent reference model. Run by ctest as
#   cmake -DVERIFY=<tool> -DSAMPLE=<ccsds122x0b2/sample> -DWORK=<scratch dir> -P verify_samples_selftest.cmake
#
# Properties checked:
#   - the vectors under ok/ pass, with the counts that the generator makes (and one vector skipped
#     because its image is outside the limits of B-2);
#   - every deliberate defect under bad/ is reported as a failure, with the message that tells it
#     apart (a changed octet in the data and in the header, a missing octet, a changed DWT
#     coefficient, a changed bit of the DC stage, a configuration that disagrees with the stream)
#     and with the classification lines;
#   - an absent set is skipped (status 77), a wrong command line ends with status 2, --list and
#     --filter work.
cmake_minimum_required(VERSION 3.25)

foreach(variable VERIFY SAMPLE WORK)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "verify_samples_selftest.cmake needs -D${variable}=...")
    endif()
endforeach()
set(data "${SAMPLE}/in/verify_samples_selftest")
file(MAKE_DIRECTORY "${WORK}/empty")

# run(<status> <variable for the output> <arguments...>)
function(run status output)
    execute_process(COMMAND ${VERIFY} ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE text
                    ERROR_VARIABLE errors)
    if(NOT result STREQUAL "${status}")
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "status ${result} instead of ${status}: ${command}\n${text}${errors}")
    endif()
    set(${output} "${text}" PARENT_SCOPE)
endfunction()

# expect_in(<text> <fragment>)
function(expect_in text fragment)
    string(FIND "${text}" "${fragment}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "'${fragment}' is not in:\n${text}")
    endif()
endfunction()

# The vectors that must pass.
run(0 text "${data}/ok" OutputByte)
expect_in("${text}" "== OutputByte: vectors run 8, passed 7, failed 0, skipped 1")
expect_in("${text}" "check compressed stream: passed 6, failed 0, skipped 0")
expect_in("${text}" "check dwt coefficients .block.coef: passed 6, failed 0")
expect_in("${text}" "check dwt coefficients .block.coef.f0i4: passed 1, failed 0")
expect_in("${text}" "check dwt coefficients .block.coef.f0: passed 1, failed 0")
expect_in("${text}" "check dwt coefficients .block.coef.new: passed 1, failed 0")
expect_in("${text}" "check dwt coefficients .block.coef.shifted: passed 1, failed 0")
expect_in("${text}" "check bits of the dc stage: passed 1, failed 0")
expect_in("${text}" "check bits of the ac stage: passed 1, failed 0")
expect_in("${text}" "check bits of the dcac stage: passed 1, failed 0")
expect_in("${text}" "check decoded coefficients at 6.00 bpp: passed 1, failed 0")
expect_in("${text}" "check decoding the expected stream: passed 3, failed 0")
expect_in("${text}" "image 64x16 depth 8 is outside the limits of B-2")
expect_in("${text}" "S of the file (23) is above the 16 blocks")
run(0 text "${data}/ok" Output2Byte)
expect_in("${text}" "== Output2Byte: vectors run 1, passed 1, failed 0, skipped 0")

# The defects: each one is a failure.
run(1 text "${data}/bad" OutputByte)
expect_in("${text}" "== OutputByte: vectors run 7, passed 0, failed 6, skipped 1")
expect_in("${text}" "check compressed stream: passed 1, failed 4, skipped 0")
expect_in("${text}" "FAIL test_hdr1_byte/flip.dat: compressed stream: ours 432 octets, expected 432; first difference at octet 20 ")
expect_in("${text}" "same size, different content after the header: coded data")
expect_in("${text}" "FAIL test_hdr234_byte/hdrflip.dat: compressed stream: ours 448 octets, expected 448; first difference at octet 6 ")
expect_in("${text}" "the difference is inside the header of segment 0")
expect_in("${text}" "FAIL test_hdr234_byte/short.dat: compressed stream: ours 448 octets, expected 447; first difference at octet 447 ")
expect_in("${text}" "FAIL test_hdr234_byte/dwtbad.dat: dwt coefficients .block.coef: 1 of 1024 coefficients differ; first at file row 0 column 5")
expect_in("${text}" "FAIL test_hdr234_CustW_byte/opt.dat: compressed stream: ")
expect_in("${text}" "the vector equals our stream under the variant 'OptDCSelect = OptACSelect = 0'")
expect_in("${text}" "FAIL test_DCAC/bits.dat: bits of the dc stage: our body agrees with the file for 3 of 85 bits")
expect_in("${text}" "our decoder reproduces the image from the expected stream")
expect_in("${text}" "our DWT coefficients equal the vector's")
expect_in("${text}" "classification: provenance: ")

# Absent sets, wrong command lines, --list and --filter.
run(77 text "${WORK}/empty" OutputByte)
expect_in("${text}" "skipped: ")
run(2 text)
run(2 text "${data}/ok")
run(2 text "${data}/ok" Test9)
run(2 text "${data}/ok" OutputByte --unknown)
run(2 text "${data}/ok" OutputByte --filter)
run(0 text "${data}/ok" OutputByte --list --filter img48x40)
expect_in("${text}" "== OutputByte: vectors run 1, passed 1, failed 0, skipped 0")
expect_in("${text}" "CASE test_hdr234_byte/img48x40.dat 48x40x12 int S=16 word=1 limit=134217728 nofill bps=0 stage=3 first-segment-parts")

message(STATUS "verify_samples selftest passed")
