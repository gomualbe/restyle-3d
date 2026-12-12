# Generates the C for one game variant from the ROM assets.
# Inputs (-D): VARIANT (jp|en), PY (python with fabstyle_tools), ASSETS, MODS,
#              VAR_DIR (variant code images), OUT (generated C directory), SRC (repo root).
execute_process(
  COMMAND "${PY}" -I -m fabstyle_tools.variants "${ASSETS}" "${MODS}" "${VAR_DIR}" "${VARIANT}"
  WORKING_DIRECTORY "${SRC}/tools"
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "variants failed (${rc})")
endif()
execute_process(
  COMMAND "${PY}" -I -m fabstyle_tools.recomp "${VAR_DIR}/code_${VARIANT}.bin" "${OUT}"
  WORKING_DIRECTORY "${SRC}/tools"
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "recomp failed (${rc})")
endif()
if(VARIANT STREQUAL "en")
  set(FAB_VARIANT_EN 1)
else()
  set(FAB_VARIANT_EN 0)
endif()
file(WRITE "${OUT}/variant.c" "extern const int fab_game_variant_en = ${FAB_VARIANT_EN};\n")
