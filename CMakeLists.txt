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

# Platform basics: data folder resolution and config.ini (no SDL dependency).
add_library(fabstyle_platform STATIC src/platform/paths.cpp src/platform/config.cpp)
target_include_directories(fabstyle_platform PUBLIC src)

# Third-party SDL3 and Dear ImGui (fetched into third_party/ by scripts/fetch_deps.py).
set(FAB_TP "${CMAKE_SOURCE_DIR}/third_party")
if(NOT EXISTS "${FAB_TP}/sdl3/CMakeLists.txt" OR NOT EXISTS "${FAB_TP}/imgui/imgui.cpp")
  message(FATAL_ERROR "third_party/ is missing SDL3 or ImGui. Run: .venv/Scripts/python -I scripts/fetch_deps.py")
endif()
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${FAB_TP}/sdl3" "${CMAKE_BINARY_DIR}/sdl3")
add_library(fab_sdl3 INTERFACE)
target_link_libraries(fab_sdl3 INTERFACE SDL3-static)

add_library(fab_imgui STATIC
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
  third_party/imgui/backends/imgui_impl_sdl3.cpp
  third_party/imgui/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(fab_imgui PUBLIC third_party/imgui third_party/imgui/backends)
target_link_libraries(fab_imgui PUBLIC fab_sdl3)

# Shell logic: guest thread, screen layout, SVC trap, input mapping (SDL event types only).
add_library(fabstyle_game STATIC src/game/guest.cpp src/game/screens.cpp src/game/svc_trap.cpp src/game/input.cpp)
target_include_directories(fabstyle_game PUBLIC include src)
target_link_libraries(fabstyle_game PUBLIC fabstyle_runtime fabstyle_platform fab_sdl3)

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
  tests/cpp/platform_test.cpp
  tests/cpp/arm_exec_c_check.c)
target_include_directories(fabstyle_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(fabstyle_tests PRIVATE fabstyle_runtime fabstyle_platform)
add_test(NAME fabstyle_tests COMMAND fabstyle_tests)

add_executable(game_shell_tests
  tests/cpp/test_main.cpp
  tests/cpp/game_shell_test.cpp
  tests/cpp/input_test.cpp)
target_include_directories(game_shell_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(game_shell_tests PRIVATE fabstyle_game)
add_test(NAME game_shell_tests COMMAND game_shell_tests)

# Shared UI (settings overlay, button glyphs): used by the game now and by the launcher later.
add_library(fabstyle_ui STATIC src/ui/glyphs.cpp src/ui/settings_ui.cpp)
target_include_directories(fabstyle_ui PUBLIC src)
target_link_libraries(fabstyle_ui PUBLIC fabstyle_game fabstyle_platform fab_imgui)

add_executable(settings_ui_tests
  tests/cpp/test_main.cpp
  tests/cpp/settings_ui_test.cpp)
target_include_directories(settings_ui_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(settings_ui_tests PRIVATE fabstyle_ui)
add_test(NAME settings_ui_tests COMMAND settings_ui_tests)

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

# Boot executables (milestone M1): generated C for each game variant, built only when the ROM
# assets exist. Generation runs at configure time when missing and as a custom target otherwise.
set(FAB_ASSETS "${CMAKE_SOURCE_DIR}/original_assets")
set(FAB_MODS "${CMAKE_SOURCE_DIR}/mods")
set(FAB_VAR_DIR "${CMAKE_BINARY_DIR}/generated/variants")
set(FAB_TOOLS_PY "${CMAKE_SOURCE_DIR}/tools/fabstyle_tools/variants.py"
                 "${CMAKE_SOURCE_DIR}/tools/fabstyle_tools/ips.py"
                 "${CMAKE_SOURCE_DIR}/tools/fabstyle_tools/extract.py")
if(EXISTS "${FAB_ASSETS}/exefs/code.bin" AND EXISTS "${FAB_ASSETS}/exheader.json")
  foreach(v jp en)
    if(v STREQUAL "en" AND NOT EXISTS "${FAB_MODS}/0004000000071D00/exefs/code.ips")
      continue()
    endif()
    set(G "${CMAKE_BINARY_DIR}/generated/${v}")
    set(GEN_ARGS -DVARIANT=${v} -DPY=${FABSTYLE_PYTHON} -DASSETS=${FAB_ASSETS} -DMODS=${FAB_MODS}
        -DVAR_DIR=${FAB_VAR_DIR} -DOUT=${G} -DSRC=${CMAKE_SOURCE_DIR})
    set(GEN_DEPS ${FABSTYLE_RECOMP_PY} ${FAB_TOOLS_PY} ${CMAKE_SOURCE_DIR}/cmake/generate.cmake
                 "${FAB_ASSETS}/exefs/code.bin")
    if(v STREQUAL "en")
      list(APPEND GEN_DEPS "${FAB_MODS}/0004000000071D00/exefs/code.ips")
    endif()
    if(NOT EXISTS "${G}/manifest.json")
      execute_process(COMMAND ${CMAKE_COMMAND} ${GEN_ARGS} -P ${CMAKE_SOURCE_DIR}/cmake/generate.cmake
                      RESULT_VARIABLE gen_rc)
      if(NOT gen_rc EQUAL 0)
        message(FATAL_ERROR "generation for ${v} failed")
      endif()
    endif()
    # chunk list is read at configure time; a changed chunk count needs a second build (README)
    file(GLOB FAB_GEN_SRCS CONFIGURE_DEPENDS "${G}/*.c")
    add_custom_command(
      OUTPUT "${G}/manifest.json"
      BYPRODUCTS "${G}/funcs.h" ${FAB_GEN_SRCS}
      COMMAND ${CMAKE_COMMAND} ${GEN_ARGS} -P ${CMAKE_SOURCE_DIR}/cmake/generate.cmake
      DEPENDS ${GEN_DEPS}
      COMMENT "Generating C for ${v}"
      VERBATIM)
    # every chunk compiles only after the generator has rewritten it in this same build
    set_source_files_properties(${FAB_GEN_SRCS} PROPERTIES OBJECT_DEPENDS "${G}/manifest.json")
    add_custom_target(fab_gen_${v} DEPENDS "${G}/manifest.json")
    add_executable(FabStyleGame_${v} src/game/main.cpp src/game/window.cpp ${FAB_GEN_SRCS})
    add_dependencies(FabStyleGame_${v} fab_gen_${v})
    target_include_directories(FabStyleGame_${v} PRIVATE include src ${G})
    target_link_libraries(FabStyleGame_${v} PRIVATE fabstyle_ui fabstyle_game fab_imgui fab_sdl3
                          fabstyle_runtime fabstyle_platform)
    if(v STREQUAL "en")
      target_compile_definitions(FabStyleGame_${v} PRIVATE FAB_CODE_FILE="${FAB_VAR_DIR}/code_en.bin")
    endif()
  endforeach()
endif()
