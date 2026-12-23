add_subdirectory(tad)
set_property(GLOBAL APPEND PROPERTY PMO_UI_TARGETS pmo_tad)

add_library(pmo_file_write STATIC file_write.cpp)
target_include_directories(pmo_file_write PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_file_write PUBLIC pmo_build_flags)
target_compile_options(pmo_file_write PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

file(GLOB PMO_PATCHBAY_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/patchbay/*.cpp")
add_library(pmo_patchbay STATIC ${PMO_PATCHBAY_SOURCES})
target_include_directories(pmo_patchbay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_patchbay PUBLIC pmo_tad pmo_core pmo_gui_harness pmo_file_write pmo_build_flags)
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

add_library(pmo_meter STATIC meter/meter.cpp)
target_include_directories(pmo_meter PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_meter PUBLIC pmo_gui_harness pmo_build_flags)
target_compile_options(pmo_meter PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

function(pmo_add_future_ui_library unit)
  file(GLOB _sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${unit}/*.cpp")
  if(_sources)
    add_library(pmo_${unit} STATIC ${_sources})
    target_include_directories(pmo_${unit} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(pmo_${unit} PUBLIC
      pmo_tad pmo_imgui pmo_patchbay pmo_controlbay pmo_modetable_editor pmo_wavetable_picker pmo_gui_harness pmo_build_flags)
    target_compile_options(pmo_${unit} PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
    set_property(GLOBAL APPEND PROPERTY PMO_UI_TARGETS pmo_${unit})
  endif()
endfunction()

foreach(_unit chrome inspector settings graphics editors library)
  pmo_add_future_ui_library(${_unit})
endforeach()
