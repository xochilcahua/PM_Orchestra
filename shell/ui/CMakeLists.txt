add_subdirectory(tad)
set_property(GLOBAL APPEND PROPERTY PMO_UI_TARGETS pmo_tad)

add_library(pmo_file_write STATIC file_write.cpp file_read.cpp file_request.cpp file_state.cpp)
target_include_directories(pmo_file_write PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_file_write PUBLIC pmo_build_flags)
target_compile_options(pmo_file_write PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

file(GLOB PMO_GRAPHICS_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/graphics/*.cpp")
add_library(pmo_graphics STATIC ${PMO_GRAPHICS_SOURCES})
target_include_directories(pmo_graphics PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(pmo_graphics PRIVATE ${PROJECT_SOURCE_DIR}/modules)
target_link_libraries(pmo_graphics PUBLIC pmo_tad pmo_core pmo_meter pmo_gui_harness pmo_build_flags)
target_compile_options(pmo_graphics PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

file(GLOB PMO_PATCHBAY_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/patchbay/*.cpp")
add_library(pmo_patchbay STATIC ${PMO_PATCHBAY_SOURCES})
target_include_directories(pmo_patchbay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_patchbay PUBLIC pmo_graphics pmo_tad pmo_core pmo_gui_harness pmo_file_write pmo_build_flags)
target_compile_options(pmo_patchbay PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

file(GLOB PMO_CONTROLBAY_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/controlbay/*.cpp")
add_library(pmo_controlbay STATIC ${PMO_CONTROLBAY_SOURCES})
target_include_directories(pmo_controlbay PRIVATE ${PROJECT_SOURCE_DIR}/modules)
target_link_libraries(pmo_controlbay PUBLIC pmo_patchbay pmo_meter)
target_compile_options(pmo_controlbay PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

add_library(pmo_modetable_editor STATIC modetable/mode_table_editor.cpp)
target_link_libraries(pmo_modetable_editor PUBLIC pmo_patchbay)
target_compile_options(pmo_modetable_editor PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

add_library(pmo_wavetable_picker STATIC wavetable/wavetable_picker.cpp)
target_link_libraries(pmo_wavetable_picker PUBLIC pmo_patchbay)
target_include_directories(pmo_wavetable_picker PRIVATE ${PROJECT_SOURCE_DIR}/modules)
target_compile_options(pmo_wavetable_picker PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

foreach(_editor curve_edit sequencer segments expression)
  file(GLOB _pmo_editor_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${_editor}/*.cpp")
  if(_editor STREQUAL "curve_edit")
    set(_pmo_editor_target pmo_curve_edit)
  else()
    set(_pmo_editor_target pmo_${_editor}_editor)
  endif()
  add_library(${_pmo_editor_target} STATIC ${_pmo_editor_sources})
  target_include_directories(${_pmo_editor_target} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_include_directories(${_pmo_editor_target} PRIVATE ${PROJECT_SOURCE_DIR}/modules)
  target_link_libraries(${_pmo_editor_target} PUBLIC pmo_patchbay)
  target_compile_options(${_pmo_editor_target} PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
endforeach()

add_library(pmo_meter STATIC output_meter/output_meter.cpp)
target_include_directories(pmo_meter PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_meter PUBLIC pmo_tad pmo_gui_harness pmo_build_flags)
target_compile_options(pmo_meter PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

function(pmo_add_future_ui_library unit)
  file(GLOB _sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${unit}/*.cpp")
  if(_sources)
    add_library(pmo_${unit} STATIC ${_sources})
    target_include_directories(pmo_${unit} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(pmo_${unit} PUBLIC
      pmo_tad pmo_imgui pmo_patchbay pmo_controlbay pmo_modetable_editor pmo_wavetable_picker
      pmo_curve_edit pmo_sequencer_editor pmo_segments_editor pmo_expression_editor pmo_gui_harness pmo_build_flags)
    target_compile_options(pmo_${unit} PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
    set_property(GLOBAL APPEND PROPERTY PMO_UI_TARGETS pmo_${unit})
  endif()
endfunction()

foreach(_unit chrome inspector settings editors library)
  pmo_add_future_ui_library(${_unit})
endforeach()
target_link_libraries(pmo_editors PUBLIC pmo_inspector)
set(_factory_presets "${CMAKE_CURRENT_BINARY_DIR}/factory_presets.cpp")
file(GLOB _gallery_patches CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/gallery/*/patch.json")
add_custom_command(OUTPUT "${_factory_presets}"
  COMMAND ${CMAKE_COMMAND} -DGALLERY=${PROJECT_SOURCE_DIR}/gallery -DOUTPUT=${_factory_presets}
    -P "${CMAKE_CURRENT_SOURCE_DIR}/library/factory_presets.cmake"
  DEPENDS ${_gallery_patches} "${CMAKE_CURRENT_SOURCE_DIR}/library/factory_presets.cmake"
  VERBATIM)
target_sources(pmo_library PRIVATE "${_factory_presets}")
target_link_libraries(pmo_library PUBLIC pmo_chrome pmo_inspector)
target_compile_definitions(pmo_settings PRIVATE PMO_VERSION="${PROJECT_VERSION}")
