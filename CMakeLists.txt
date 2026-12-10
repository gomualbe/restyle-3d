cmake_minimum_required(VERSION 3.25)
project(fabstyle C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# doctest v2.4.11 declares cmake_minimum_required < 3.5, rejected by CMake 4
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
include(FetchContent)
FetchContent_Declare(doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG v2.4.11)
FetchContent_MakeAvailable(doctest)

enable_testing()

file(GLOB FABSTYLE_RUNTIME_SOURCES CONFIGURE_DEPENDS src/runtime/*.cpp)
add_library(fabstyle_runtime STATIC ${FABSTYLE_RUNTIME_SOURCES})
target_include_directories(fabstyle_runtime PUBLIC include src)

add_executable(fabstyle_tests
  tests/cpp/test_main.cpp
  tests/cpp/smoke_test.cpp
  tests/cpp/memory_test.cpp
  tests/cpp/arm_int_test.cpp
  tests/cpp/arm_v6_vfp_test.cpp
  tests/cpp/interpreter_test.cpp
  tests/cpp/arm_exec_c_check.c)
target_include_directories(fabstyle_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(fabstyle_tests PRIVATE fabstyle_runtime)
add_test(NAME fabstyle_tests COMMAND fabstyle_tests)

# Test-only DLL for the unicorn differential oracle (tests/tools/test_arm_oracle.py).
add_library(fabstyle_armtest SHARED tests/cpp/armtest_dll.cpp)
target_include_directories(fabstyle_armtest PRIVATE include src)
target_link_libraries(fabstyle_armtest PRIVATE fabstyle_runtime)

# Recompiler differential test: generate C for the synthetic fixture image at build time
# (tests/recomp_fixtures) and run it against the interpreter.
set(FABSTYLE_PYTHON "${CMAKE_SOURCE_DIR}/.venv/Scripts/python.exe" CACHE FILEPATH
    "Python with fabstyle_tools installed (code generation)")
set(FIX_GEN_DIR "${CMAKE_BINARY_DIR}/recomp_fixtures")
file(GLOB FABSTYLE_RECOMP_PY CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/tools/fabstyle_tools/recomp/*.py"
  "${CMAKE_SOURCE_DIR}/tests/recomp_fixtures/*.py")
add_custom_command(
  OUTPUT ${FIX_GEN_DIR}/funcs_000.c ${FIX_GEN_DIR}/func_table.c ${FIX_GEN_DIR}/funcs.h
         ${FIX_GEN_DIR}/fixture_image.c ${FIX_GEN_DIR}/manifest.json
  COMMAND ${FABSTYLE_PYTHON} -I ${CMAKE_SOURCE_DIR}/tests/recomp_fixtures/fixtures.py ${FIX_GEN_DIR}
  DEPENDS ${FABSTYLE_RECOMP_PY}
  COMMENT "Generating recompiler fixture C"
  VERBATIM)
add_executable(recomp_diff_tests
  tests/cpp/test_main.cpp
  tests/cpp/recomp_diff_test.cpp
  ${FIX_GEN_DIR}/funcs_000.c
  ${FIX_GEN_DIR}/func_table.c
  ${FIX_GEN_DIR}/fixture_image.c)
target_include_directories(recomp_diff_tests PRIVATE include src ${doctest_SOURCE_DIR} ${FIX_GEN_DIR})
target_link_libraries(recomp_diff_tests PRIVATE fabstyle_runtime)
add_test(NAME recomp_diff_tests COMMAND recomp_diff_tests)
