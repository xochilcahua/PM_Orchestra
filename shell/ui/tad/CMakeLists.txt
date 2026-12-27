# SPDX-License-Identifier: GPL-3.0-or-later
set(_font_dir "${CMAKE_CURRENT_SOURCE_DIR}/../fonts")
set(_font_data "${CMAKE_CURRENT_BINARY_DIR}/tad_fonts_data.cpp")

set(_content "// SPDX-License-Identifier: GPL-3.0-or-later\nnamespace pmo::ui::tad_embedded {\n")
foreach(_font IN ITEMS
    "SansRegular:IBMPlexSans-Regular.ttf"
    "SansSemiBold:IBMPlexSans-SemiBold.ttf"
    "MonoRegular:IBMPlexMono-Regular.ttf"
    "MonoSemiBold:IBMPlexMono-SemiBold.ttf")
  string(REPLACE ":" ";" _parts "${_font}")
  list(GET _parts 0 _sym)
  list(GET _parts 1 _file)
  set(_path "${_font_dir}/${_file}")
  if(NOT EXISTS "${_path}")
    message(FATAL_ERROR "T1: missing font ${_path}")
  endif()
  file(READ "${_path}" _hex HEX)
  string(LENGTH "${_hex}" _hex_len)
  math(EXPR _bytes "${_hex_len} / 2")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes_hex "${_hex}")
  string(APPEND _content
    "extern const unsigned char k${_sym}[];\nextern const unsigned int k${_sym}Size;\n"
    "const unsigned char k${_sym}[] = {${_bytes_hex}};\n"
    "const unsigned int k${_sym}Size = ${_bytes};\n")
endforeach()
string(APPEND _content "}\n")
file(GENERATE OUTPUT "${_font_data}" CONTENT "${_content}")
set_source_files_properties("${_font_data}" PROPERTIES GENERATED TRUE)

file(GLOB PMO_TAD_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
add_library(pmo_tad STATIC ${PMO_TAD_SOURCES} "${_font_data}")
target_include_directories(pmo_tad PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(pmo_tad PUBLIC
  pmo_core
  pmo_imgui pmo_node_editor pmo_gui_harness pmo_build_flags)
target_compile_options(pmo_tad PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
