# SPDX-License-Identifier: GPL-3.0-only
include_guard(GLOBAL)
# Attach one separately built native companion to an existing AyPlug bundle.
# Does not seek, load, approve or install Qt, processors or editor modules.
function(ayaori_add_editor plugin)
  cmake_parse_arguments(PARSE_ARGV 1 E "" "TARGET;ASSET" "")
  if(E_UNPARSED_ARGUMENTS OR E_KEYWORDS_MISSING_VALUES OR NOT E_TARGET OR
     NOT TARGET "${plugin}" OR NOT TARGET "${plugin}_bundle" OR NOT TARGET "${E_TARGET}")
    message(FATAL_ERROR "Use ayaori_add_editor(plugin TARGET companion [ASSET path.glb]) after both targets")
  endif()
  get_target_property(package "${plugin}" AYAORI_PACKAGE)
  get_target_property(used "${plugin}" AYAORI_EDITOR)
  get_target_property(type "${E_TARGET}" TYPE)
  if(NOT package OR used OR NOT type STREQUAL "MODULE_LIBRARY" OR plugin STREQUAL E_TARGET)
    message(FATAL_ERROR "One distinct MODULE companion per AyPlug processor is required")
  endif()
  set(asset "")
  if(DEFINED E_ASSET)
    get_filename_component(asset "${E_ASSET}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
  endif()
  set_property(TARGET "${plugin}" PROPERTY AYAORI_EDITOR "${E_TARGET}")
  set_target_properties("${E_TARGET}" PROPERTIES PREFIX "" DEBUG_POSTFIX "")
  target_link_libraries("${E_TARGET}" PRIVATE Ayaori::SDK)
  target_compile_definitions("${E_TARGET}" PRIVATE AY_BUILD_EDITOR=1)
  add_dependencies("${plugin}_bundle" "${E_TARGET}")
  add_custom_command(TARGET "${plugin}_bundle" POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-Dpackage=${package}"
      "-Dcompanion=$<TARGET_FILE:${E_TARGET}>" "-Dasset=${asset}"
      -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/PackEditor.cmake"
    VERBATIM)
endfunction()
