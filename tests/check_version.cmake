# Runs "PolySeg --version" and checks that it prints the CMake project
# version: "PolySeg <version>" or "PolySeg <version> (<git hash>)".
#   cmake -DPOLYSEG_EXE=<path> -DEXPECTED_VERSION=<x.y.z> -P check_version.cmake

execute_process(
    COMMAND ${POLYSEG_EXE} --version
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error_output
    RESULT_VARIABLE result
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR "PolySeg --version exited with ${result}:\n${output}\n${error_output}")
endif()

string(REPLACE "." "\\." version_regex "${EXPECTED_VERSION}")
# Log lines (spdlog writes to stdout) may precede the version line.
if(NOT output MATCHES "(^|\n)PolySeg ${version_regex}( \\([0-9a-f]+\\))?$")
    message(FATAL_ERROR "Expected \"PolySeg ${EXPECTED_VERSION}\", got:\n${output}")
endif()

message(STATUS "OK: ${output}")
