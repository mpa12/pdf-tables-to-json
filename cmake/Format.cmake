cmake_minimum_required(VERSION 3.16)

# Standalone script: no build or native PDF dependencies are needed.
find_program(CLANG_FORMAT NAMES clang-format-14 clang-format)
if(NOT CLANG_FORMAT)
    message(FATAL_ERROR "clang-format 14 is required. Install it or pass -DCLANG_FORMAT=/path/to/clang-format-14.")
endif()
execute_process(COMMAND "${CLANG_FORMAT}" --version
    OUTPUT_VARIABLE version RESULT_VARIABLE status)
if(NOT status EQUAL 0 OR NOT version MATCHES "version 14\\.")
    message(FATAL_ERROR "Use clang-format 14 for reproducible formatting; found: ${version}")
endif()

get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
file(GLOB_RECURSE sources
    "${root}/apps/*.cpp" "${root}/apps/*.h"
    "${root}/src/*.cpp" "${root}/src/*.h"
    "${root}/tests/*.cpp" "${root}/tests/*.h")
if(FIX)
    set(options -i)
else()
    set(options --dry-run --Werror)
endif()
execute_process(COMMAND "${CLANG_FORMAT}" --style=file ${options} ${sources}
    WORKING_DIRECTORY "${root}" RESULT_VARIABLE status)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "C++ formatting failed. Run cmake -DFIX=ON -P cmake/Format.cmake to format the code.")
endif()
