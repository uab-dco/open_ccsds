# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona
#
# Test of the tool verify_tables (main/verify_tables.cpp) without the external tables, on the
# synthetic tables of sample/in/verify_tables_selftest, which main/gen_verify_tables_samples.cpp
# makes with the independent reference model. Run by ctest as
#   cmake -DVERIFY=<tool> -DSAMPLE=<ccsds122x1b1/sample> -P verify_tables_selftest.cmake
#
# Properties checked:
#   - the tables under ok/ pass (with --partial, since they hold a few rows only), and one range
#     that is wider than the reachable one is accepted and counted as such;
#   - without --partial the same tables fail, for being incomplete (the parts weights, lut and pot;
#     the part iwt is left out only because it is the slow one);
#   - every deliberate defect under bad/ is reported as a failure with the message that tells it
#     apart, each run on the part that it affects (a weight of the csv, a weight of the annex
#     table, a sign of the annex table, a range of the POT that excludes a reachable value, a range
#     of the IWT that does the same), and nothing else fails;
#   - an absent folder is skipped (status 77), a wrong command line ends with status 2, a part can
#     be chosen by name.
cmake_minimum_required(VERSION 3.25)

foreach(variable VERIFY SAMPLE)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "verify_tables_selftest.cmake needs -D${variable}=...")
    endif()
endforeach()
set(data "${SAMPLE}/in/verify_tables_selftest")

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

# expect_failures(<text> <number>): the totals line says that exactly that many comparisons failed.
function(expect_failures text number)
    if(NOT "${text}" MATCHES "== verify_tables: passed [0-9]+, failed ${number}, skipped [0-9]+")
        message(FATAL_ERROR "the totals do not say ${number} failures:\n${text}")
    endif()
endfunction()

# The tables that must pass.
run(0 text "${data}/ok" --partial)
expect_failures("${text}" 0)
expect_in("${text}" "check csv column w3_unbalanced: passed 20, failed 0, skipped 0")
expect_in("${text}" "check lut w2: passed 20, failed 0, skipped 0")
expect_in("${text}" "check lut flag (y = C >= 0): passed 20, failed 0, skipped 0")
expect_in("${text}" "check pot range balanced detail: passed 8, failed 0, skipped 0")
expect_in("${text}" "pot range balanced detail: file wider than ours (exhaustive search)")
expect_in("${text}" "check iwt range contains ours: passed 6, failed 0, skipped 0")
expect_in("${text}" "skipped 1: file absent: lut-Omega-<N>.tex for omega 16")
expect_in("${text}" "skipped 2: block without the 16 levels")

# Without --partial the incomplete tables fail, and only for that.
run(1 text "${data}/ok" weights lut pot)
expect_in("${text}" "FAIL csv coverage [omega 9]: rows found 12, expected 512")
expect_in("${text}" "FAIL lut coverage [omega 9]: rows found 5, expected 256")
expect_in("${text}" "FAIL pot coverage [omega 9]: bit depth 2 has 4 levels, expected 16")
expect_in("${text}" "check csv column w1_balanced: passed 20, failed 0, skipped 0")

# The defects: each one is a failure, and the only one.
run(1 text "${data}/bad/csv_weight" weights --partial)
expect_failures("${text}" 1)
expect_in("${text}" "FAIL csv column w3_unbalanced [omega 16]: line 19 (omega 16, B 1, C -1): ours -10, file -9")
run(1 text "${data}/bad/lut_weight" lut --partial)
expect_failures("${text}" 1)
expect_in("${text}" "FAIL lut w2 [omega 9]: omega 9 line 3 C -1: ours -130, file -129")
run(1 text "${data}/bad/lut_sign" lut --partial)
expect_failures("${text}" 1)
expect_in("${text}" "FAIL lut sign s (no flip) [omega 9]: omega 9 line 2 C -127: ours -, file +")
run(1 text "${data}/bad/pot_narrow" pot --partial)
expect_failures("${text}" 1)
expect_in("${text}" "FAIL pot range balanced detail [omega 10]: bit depth 3, omega 10, level 2: the file excludes values that are reachable: file [-8, 7], ours [-8, 8]")
run(1 text "${data}/bad/iwt_narrow" iwt --partial)
expect_failures("${text}" 1)
expect_in("${text}" "FAIL iwt range contains ours [file]: input bit depth 3, input [-4, 3]: the file excludes values that the IWT reaches")

# Parts by name, absent folders and wrong command lines.
run(0 text "${data}/ok" lut --partial)
expect_in("${text}" "check lut w1: passed 20, failed 0, skipped 0")
string(FIND "${text}" "check csv" at)
if(NOT at EQUAL -1)
    message(FATAL_ERROR "the part lut ran the part weights:\n${text}")
endif()
run(77 text "${data}/not_there")
expect_in("${text}" "skipped: ")
run(2 text)
run(2 text "${data}/ok" bogus)

message(STATUS "verify_tables selftest passed")
