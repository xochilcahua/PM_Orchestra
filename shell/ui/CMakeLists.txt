add_library(pmo_patchbay STATIC patchbay/patch_editor.cpp patchbay/patchbay.cpp patchbay/palette_groups.cpp)
target_include_directories(pmo_patchbay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_patchbay PUBLIC pmo_core pmo_gui_harness pmo_build_flags)
target_compile_options(pmo_patchbay PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

add_library(pmo_controlbay STATIC controlbay/controlbay.cpp)
target_link_libraries(pmo_controlbay PUBLIC pmo_patchbay)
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
