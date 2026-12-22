# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Test of the tool verify_samples (main/verify_samples.cpp) without the external vectors, on the
# synthetic vectors of sample/in/verify_samples_selftest, which main/gen_verify_samples.cpp makes
# with the independent reference model. Run by ctest as
#   cmake -DVERIFY=<tool> -DSAMPLE=<ccsds121x0b3/sample> -DWORK=<scratch dir> -P verify_samples_selftest.cmake
#
# Properties checked:
#   - the vectors under ok/ pass, with the counts that the generator makes (and one skipped
#     comparison where the vector says so);
#   - every deliberate defect under bad/ is reported as a failure, with the message that tells it
#     apart (a changed octet, a header text that disagrees, a wrong checksum, an accepted stream
#     that is not valid);
#   - the checksums and sizes of the Test5 info files are right, checked with the MD5 of CMake and
#     not with the tool;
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
run(0 text "${data}/ok" b2)
expect_in("${text}" "== b2: vectors run 7, passed 7, failed 0, skipped 0")
expect_in("${text}" "one stream, r below the number of blocks (r found by search)")
expect_in("${text}" "each interval ending at an octet boundary")
run(0 text "${data}/ok" test4)
expect_in("${text}" "== test4: vectors run 6, passed 6, failed 0, skipped 0")
run(0 text "${data}/ok" test5)
expect_in("${text}" "== test5: vectors run 4, passed 4, failed 0, skipped 0")
expect_in("${text}" "check md5 and size: passed 3, failed 0, skipped 1")
expect_in("${text}" "image absent: missing_c-u16be-1x1x16.raw")
run(0 text "${data}/ok" test6)
expect_in("${text}" "== test6: vectors run 7, passed 6, failed 0, skipped 1")
expect_in("${text}" "may decode ok: a refusal is not required (ours: accepted)")
expect_in("${text}" "has no mapping to our errors")
expect_in("${text}" "note (1): error class differs: code E_NON_ZERO_RESERVED_OR_PADDING, ours the compressed data ends too early")

# The defects: each one is a failure.
run(1 text "${data}/bad" b2)
expect_in("${text}" "== b2: vectors run 1, passed 0, failed 1, skipped 0")
expect_in("${text}" "FAIL test_p256n05.rz: compressed stream: ours 104 octets, expected 104; first difference at octet")
run(1 text "${data}/bad" test4)
expect_in("${text}" "== test4: vectors run 2, passed 0, failed 2, skipped 0")
expect_in("${text}" "FAIL sample-000000: compressed file: ")
expect_in("${text}" "classification: ")
expect_in("${text}" "FAIL sample-000001: header: hdr.txt disagrees with our reading of the header: n (parsed 10, text 11)")
run(1 text "${data}/bad" test5)
expect_in("${text}" "== test5: vectors run 1, passed 0, failed 1, skipped 0")
expect_in("${text}" "FAIL sample-000000: md5 and size: md5 ours ")
run(1 text "${data}/bad" test6)
expect_in("${text}" "== test6: vectors run 1, passed 0, failed 1, skipped 0")
expect_in("${text}" "accepted a stream that is not valid")

# The checksums and sizes of the info files, with the MD5 of CMake.
file(GLOB infos "${data}/ok/Test5/sample-*-info.txt")
list(LENGTH infos info_count)
if(NOT info_count EQUAL 4)
    message(FATAL_ERROR "expected 4 info files, found ${info_count}")
endif()
foreach(info IN LISTS infos)
    get_filename_component(name "${info}" NAME)
    string(REPLACE "-info.txt" ".121" file_name "${name}")
    file(STRINGS "${info}" lines)
    foreach(line IN LISTS lines)
        if(line MATCHES "^MD5 \\(.*\\) = ([0-9a-f]+)$")
            set(md5 "${CMAKE_MATCH_1}")
        elseif(line MATCHES "^SIZE \\(.*\\) = ([0-9]+)$")
            set(size "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    file(MD5 "${data}/ok/Test5/${file_name}" actual_md5)
    file(SIZE "${data}/ok/Test5/${file_name}" actual_size)
    if(NOT md5 STREQUAL actual_md5 OR NOT size EQUAL actual_size)
        message(FATAL_ERROR "${name}: ${md5} ${size} against ${actual_md5} ${actual_size}")
    endif()
endforeach()

# Absent sets, wrong command lines, --list and --filter.
run(77 text "${WORK}/empty" b2)
expect_in("${text}" "skipped: ")
run(2 text)
run(2 text "${data}/ok")
run(2 text "${data}/ok" test9)
run(2 text "${data}/ok" test4 --unknown)
run(2 text "${data}/ok" test4 --filter)
run(0 text "${data}/ok" test4 --list --filter 000002)
expect_in("${text}" "== test4: vectors run 1, passed 1, failed 0, skipped 0")
expect_in("${text}" "CASE sample-000002 n=1 J=8 r=2 B=3 N=77 absent unsigned restricted")

message(STATUS "verify_samples selftest passed")
