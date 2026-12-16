cmake_minimum_required(VERSION 3.25)
project(fabstyle LANGUAGES C CXX VERSION 0.3.2)

# Windows: exe icon (packaging/icon.rc); SDL also uses it for the window.
set(FAB_ICON_RC "")
if(WIN32)
  enable_language(RC)
  set(FAB_ICON_RC "${CMAKE_SOURCE_DIR}/packaging/icon.rc")
endif()

# macOS/Linux: only the launcher (FabStyle.app) is built; the recompiled runtime is Windows-only.
if(WIN32)
  option(FAB_LAUNCHER_ONLY "Build only the launcher and its tests" OFF)
else()
  option(FAB_LAUNCHER_ONLY "Build only the launcher and its tests" ON)
endif()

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

# Input mapping and screen layout (SDL event types only): shared by the game and the launcher.
add_library(fabstyle_input STATIC src/game/screens.cpp src/game/input.cpp)
target_include_directories(fabstyle_input PUBLIC include src)
target_link_libraries(fabstyle_input PUBLIC fabstyle_platform fab_sdl3)

# Settings screens and button glyphs, without the guest (launcher and game).
add_library(fabstyle_ui_core STATIC src/ui/glyphs.cpp src/ui/settings_ui.cpp)
target_include_directories(fabstyle_ui_core PUBLIC include src)
target_link_libraries(fabstyle_ui_core PUBLIC fabstyle_input fabstyle_platform fab_imgui)

# Launcher core: first-run wizard state machine and child process runner (no UI).
add_library(fab_launcher_core STATIC src/launcher/wizard.cpp src/launcher/process.cpp
  src/launcher/commands.cpp src/launcher/game_log.cpp src/launcher/zakuro_settings.cpp)
target_include_directories(fab_launcher_core PUBLIC src)
target_link_libraries(fab_launcher_core PUBLIC fabstyle_platform)

# Launcher window (FabStyle.exe / FabStyle.app): first-run wizard, build progress, game start.
# WIN32: no console window next to the launcher (SDL_main.h provides WinMain).
if(APPLE)
  # icon.icns is made from packaging/icon.png with the system's sips and iconutil.
  set(FAB_ICNS "${CMAKE_BINARY_DIR}/icon.icns")
  set(FAB_ICONSET "${CMAKE_BINARY_DIR}/icon.iconset")
  set(FAB_ICON_CMDS COMMAND ${CMAKE_COMMAND} -E make_directory "${FAB_ICONSET}")
  foreach(sz 16 32 128 256 512)
    math(EXPR sz2 "${sz} * 2")
    list(APPEND FAB_ICON_CMDS
      COMMAND sips -z ${sz} ${sz} "${CMAKE_SOURCE_DIR}/packaging/icon.png" --out "${FAB_ICONSET}/icon_${sz}x${sz}.png"
      COMMAND sips -z ${sz2} ${sz2} "${CMAKE_SOURCE_DIR}/packaging/icon.png" --out "${FAB_ICONSET}/icon_${sz}x${sz}@2x.png")
  endforeach()
  add_custom_command(OUTPUT "${FAB_ICNS}" ${FAB_ICON_CMDS}
    COMMAND iconutil -c icns "${FAB_ICONSET}" -o "${FAB_ICNS}"
    DEPENDS "${CMAKE_SOURCE_DIR}/packaging/icon.png" VERBATIM)
  set_source_files_properties("${FAB_ICNS}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  add_executable(FabStyle MACOSX_BUNDLE src/launcher/main.cpp src/launcher/theme.cpp "${FAB_ICNS}")
  set_target_properties(FabStyle PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.gomualbe.fabstyle"
    MACOSX_BUNDLE_BUNDLE_NAME "FabStyle"
    MACOSX_BUNDLE_ICON_FILE "icon"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
else()
  add_executable(FabStyle WIN32 src/launcher/main.cpp src/launcher/theme.cpp ${FAB_ICON_RC})
endif()
target_include_directories(FabStyle PRIVATE src)
target_link_libraries(FabStyle PRIVATE fab_launcher_core fabstyle_ui_core fabstyle_platform fab_imgui fab_sdl3)

add_executable(launcher_tests tests/cpp/launcher_test.cpp)
target_include_directories(launcher_tests PRIVATE src ${doctest_SOURCE_DIR})
target_link_libraries(launcher_tests PRIVATE fab_launcher_core)
add_test(NAME launcher_tests COMMAND launcher_tests)

if(NOT FAB_LAUNCHER_ONLY)
# Shell logic: guest thread, SVC trap, frame loop.
add_library(fabstyle_game STATIC src/game/guest.cpp src/game/frame_loop.cpp)
target_include_directories(fabstyle_game PUBLIC include src)
target_link_libraries(fabstyle_game PUBLIC fabstyle_input fabstyle_runtime fabstyle_platform fab_sdl3 fabstyle_hle)

# HLE services (IPC core, service registry, srv:). Linked by the game and shipped in the SDK.
file(GLOB FABSTYLE_HLE_SOURCES CONFIGURE_DEPENDS src/hle/*.cpp)
add_library(fabstyle_hle STATIC ${FABSTYLE_HLE_SOURCES})
target_include_directories(fabstyle_hle PUBLIC include src)
target_link_libraries(fabstyle_hle PUBLIC fabstyle_runtime fabstyle_platform)

add_executable(hle_tests
  tests/cpp/test_main.cpp
  tests/cpp/hle_ipc_test.cpp
  tests/cpp/hle_fs_test.cpp
  tests/cpp/hle_misc_test.cpp
  tests/cpp/hle_dsp_test.cpp
  tests/cpp/hle_hid_test.cpp
  tests/cpp/hle_gsp_test.cpp)
target_include_directories(hle_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(hle_tests PRIVATE fabstyle_hle fabstyle_runtime fabstyle_platform)
add_test(NAME hle_tests COMMAND hle_tests)

file(GLOB FABSTYLE_RUNTIME_SOURCES CONFIGURE_DEPENDS src/runtime/*.cpp src/runtime/kernel/*.cpp)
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
  tests/cpp/kernel_sched_test.cpp
  tests/cpp/kernel_objects_test.cpp
  tests/cpp/sha256_test.cpp

  tests/cpp/arm_exec_c_check.c)
target_include_directories(fabstyle_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(fabstyle_tests PRIVATE fabstyle_runtime fabstyle_platform)
add_test(NAME fabstyle_tests COMMAND fabstyle_tests)

# Kernel SVC table tests: separate executable, because interpreter_test.cpp and recomp_diff_test.cpp
# define their own svc_dispatch stubs that would clash with the real one in the runtime library.
add_executable(kernel_svc_tests
  tests/cpp/test_main.cpp
  tests/cpp/kernel_svc_test.cpp)
target_include_directories(kernel_svc_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(kernel_svc_tests PRIVATE fabstyle_runtime fabstyle_platform)
add_test(NAME kernel_svc_tests COMMAND kernel_svc_tests)

add_executable(game_shell_tests
  tests/cpp/test_main.cpp
  tests/cpp/game_shell_test.cpp
  tests/cpp/input_test.cpp)
target_include_directories(game_shell_tests PRIVATE include src ${doctest_SOURCE_DIR})
target_link_libraries(game_shell_tests PRIVATE fabstyle_game)
add_test(NAME game_shell_tests COMMAND game_shell_tests)

# Shared UI (settings overlay, button glyphs): used by the game now and by the launcher later.
add_library(fabstyle_ui STATIC src/ui/overlay_pause.cpp)
target_include_directories(fabstyle_ui PUBLIC src)
target_link_libraries(fabstyle_ui PUBLIC fabstyle_ui_core fabstyle_game fabstyle_platform fab_imgui)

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
    list(APPEND FAB_GEN_SRCS "${G}/variant.c")
    list(REMOVE_DUPLICATES FAB_GEN_SRCS)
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
    add_executable(FabStyleGame_${v} src/game/main.cpp src/game/window.cpp ${FAB_ICON_RC} ${FAB_GEN_SRCS})
    # GUI subsystem: no console window next to the game (--headless still writes to redirected stdout).
    set_target_properties(FabStyleGame_${v} PROPERTIES WIN32_EXECUTABLE TRUE)
    add_dependencies(FabStyleGame_${v} fab_gen_${v})
    target_include_directories(FabStyleGame_${v} PRIVATE include src ${G})
    target_link_libraries(FabStyleGame_${v} PRIVATE fabstyle_ui fabstyle_game fab_imgui fab_sdl3
                          fabstyle_runtime fabstyle_platform)
    if(v STREQUAL "en")
      target_compile_definitions(FabStyleGame_${v} PRIVATE FAB_CODE_FILE="${FAB_VAR_DIR}/code_en.bin")
    endif()
  endforeach()
endif()

# Game entry (main and window) as a library for the SDK: the user links it with the generated C.
add_library(fabstyle_game_main STATIC src/game/main.cpp src/game/window.cpp)
target_include_directories(fabstyle_game_main PUBLIC include src)
target_link_libraries(fabstyle_game_main PUBLIC fabstyle_ui fabstyle_game fabstyle_platform
                      fab_imgui fab_sdl3 fabstyle_runtime)

# SDK tree at <build>/sdk (include/fabstyle, lib, build.json) for every preset. build.json is the
# contract read by fabstyle_tools.build (game command) and installed in Plan 2 Task 9.
set(FAB_SDK "${CMAKE_BINARY_DIR}/sdk")
set(FAB_SDK_LIBS fabstyle_game_main fabstyle_ui fabstyle_ui_core fabstyle_game fabstyle_input
                 fabstyle_hle fabstyle_runtime fabstyle_platform fab_imgui SDL3-static)
set(FAB_SDK_COPY)
set(FAB_LIB_ARGS "--lib=-Wl,--start-group")
foreach(t IN LISTS FAB_SDK_LIBS)
  list(APPEND FAB_SDK_COPY COMMAND ${CMAKE_COMMAND} -E copy_if_different
       "$<TARGET_FILE:${t}>" "${FAB_SDK}/lib/$<TARGET_FILE_NAME:${t}>")
  list(APPEND FAB_LIB_ARGS "--lib=lib/$<TARGET_FILE_NAME:${t}>")
endforeach()
list(APPEND FAB_LIB_ARGS "--lib=-Wl,--end-group")

get_filename_component(FAB_CC_NAME "${CMAKE_C_COMPILER}" NAME_WE)
separate_arguments(FAB_C_FLAGS_LIST NATIVE_COMMAND "${CMAKE_C_FLAGS} -O2")
separate_arguments(FAB_LINK_FLAGS_LIST NATIVE_COMMAND "${CMAKE_EXE_LINKER_FLAGS}")
set(FAB_C_ARGS)
foreach(f IN LISTS FAB_C_FLAGS_LIST)
  list(APPEND FAB_C_ARGS "--c-flag=${f}")
endforeach()
set(FAB_LINK_ARGS)
foreach(f IN LISTS FAB_LINK_FLAGS_LIST)
  list(APPEND FAB_LINK_ARGS "--link-flag=${f}")
endforeach()
if(CMAKE_C_FLAGS MATCHES "windows-gnu")
  list(APPEND FAB_LINK_ARGS "--link-flag=-mwindows")  # GUI subsystem for the SDK-linked game
endif()
if(CMAKE_C_FLAGS MATCHES "windows-gnu")
  # llvm-mingw: C++ runtime and the Windows system libraries SDL3 needs when linked statically
  list(APPEND FAB_LIB_ARGS "--lib=-lc++" "--lib=-lunwind" "--lib=-lsetupapi" "--lib=-lversion"
       "--lib=-limm32" "--lib=-lole32" "--lib=-loleaut32" "--lib=-lwinmm" "--lib=-lgdi32"
       "--lib=-luser32" "--lib=-lkernel32" "--lib=-lshell32" "--lib=-ladvapi32"
       "--lib=-luuid" "--lib=-lmfuuid" "--lib=-ldxguid" "--lib=-lcfgmgr32" "--lib=-lhid")
endif()

add_custom_target(fab_sdk ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${FAB_SDK}/lib" "${FAB_SDK}/include"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/include/fabstyle"
          "${FAB_SDK}/include/fabstyle"
  ${FAB_SDK_COPY}
  COMMAND "${FABSTYLE_PYTHON}" -I -m fabstyle_tools.sdk "${FAB_SDK}"
          "--cc=${FAB_CC_NAME}" "--project-version=${PROJECT_VERSION}"
          "--versions=${CMAKE_SOURCE_DIR}/deps/versions.json" "--include-dir=include"
          ${FAB_C_ARGS} ${FAB_LIB_ARGS} ${FAB_LINK_ARGS}
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/tools"
  COMMENT "Writing SDK tree to ${FAB_SDK}"
  VERBATIM)
add_dependencies(fab_sdk ${FAB_SDK_LIBS})

endif()  # NOT FAB_LAUNCHER_ONLY

# Release package install tree (scripts/package.py reads the build tree directly; these rules let
# `cmake --install` produce the same FabStyle.exe + sdk/ layout for ad-hoc installs).
install(TARGETS FabStyle RUNTIME DESTINATION . BUNDLE DESTINATION .)
if(NOT FAB_LAUNCHER_ONLY)
  install(DIRECTORY "${FAB_SDK}/" DESTINATION sdk)
endif()
