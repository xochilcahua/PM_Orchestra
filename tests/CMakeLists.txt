option(PMO_TEST_CONTRACT_ON "Build the two-pole filter test with -ffp-contract=on (must make it fail)" OFF)

add_library(t57_modules OBJECT engine/t57_modules.cpp)
target_link_libraries(t57_modules PRIVATE pmo_core)
target_include_directories(t57_modules PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

function(pmo_add_test name source)
  add_executable(test_${name} ${source})
  target_link_libraries(test_${name} PRIVATE pmo_core doctest::doctest)
  target_include_directories(test_${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  add_test(NAME ${name} COMMAND test_${name})
endfunction()

pmo_add_test(lanes test_lanes.cpp)
pmo_add_test(lanes_filter test_lanes_filter.cpp)
pmo_add_test(rng test_rng.cpp)
pmo_add_test(denormals test_denormals.cpp)
pmo_add_test(bow_solver core/test_bow_solver.cpp)
pmo_add_test(param_map test_param_map.cpp)
pmo_add_test(midi_mpe test_midi_mpe.cpp)

foreach(_dsp math delay svf filters adaa halfband lanes golden lane_reset blep rounding u4)
  pmo_add_test(dsp_kit_${_dsp} test_dsp_kit_${_dsp}.cpp)
  set_tests_properties(dsp_kit_${_dsp} PROPERTIES TIMEOUT 900)
endforeach()

foreach(_t pmo_analyze pmo-analyze)
  if(NOT TARGET ${_t})
    message(FATAL_ERROR "Ticket #8: target '${_t}' is missing. tools/analyze/CMakeLists.txt must "
                        "define pmo_analyze (static lib) and pmo-analyze (CLI) and be added "
                        "before add_subdirectory(tests).")
  endif()
endforeach()

function(pmo_add_analyze_test name source)
  pmo_add_test(${name} ${source})
  target_link_libraries(test_${name} PRIVATE pmo_analyze)
endfunction()

pmo_add_analyze_test(analyze_wav test_analyze_wav.cpp)
pmo_add_analyze_test(analyze_pitch_peaks test_analyze_pitch_peaks.cpp)
pmo_add_analyze_test(analyze_t60 test_analyze_t60.cpp)
pmo_add_analyze_test(analyze_levels_scan test_analyze_levels_scan.cpp)
pmo_add_analyze_test(analyze_alias test_analyze_alias.cpp)
pmo_add_analyze_test(analyze_spectrogram test_analyze_spectrogram.cpp)
pmo_add_analyze_test(analyze_cli test_analyze_cli.cpp)
pmo_add_analyze_test(analyze_module_signals test_analyze_module_signals.cpp)
pmo_add_analyze_test(analyze_module_signals_api test_analyze_module_signals_api.cpp)
target_compile_definitions(test_analyze_cli PRIVATE PMO_ANALYZE_EXE="$<TARGET_FILE:pmo-analyze>")
add_dependencies(test_analyze_cli pmo-analyze)
add_executable(test_stb_image_write_once test_stb_image_write_once.cpp)
target_link_libraries(test_stb_image_write_once PRIVATE pmo_analyze
  "$<LINK_LIBRARY:WHOLE_ARCHIVE,pmo_stb_image_write,pmo_gui_harness>" doctest::doctest)
add_test(NAME stb_image_write_once COMMAND test_stb_image_write_once)

if(PMO_TEST_CONTRACT_ON)
  set_source_files_properties(test_lanes_filter.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=on")
endif()

add_subdirectory(gui)
if(NOT TARGET pmo_shell_impl)
  message(FATAL_ERROR "Ticket #10: target pmo_shell_impl (static library of the CLAP shell) is missing; "
                      "add_subdirectory(shell) must come before add_subdirectory(tests)")
endif()
add_executable(test_shell_entry test_shell_entry.cpp)
target_link_libraries(test_shell_entry PRIVATE pmo_shell_impl doctest::doctest ${CMAKE_DL_LIBS})
pmo_link_modules(test_shell_entry)
add_test(NAME shell_entry COMMAND test_shell_entry)
add_executable(test_standalone_audio_midi_host test_standalone_audio_midi_host.cpp)
target_link_libraries(test_standalone_audio_midi_host PRIVATE pmo_shell_impl doctest::doctest ${CMAKE_DL_LIBS})
target_include_directories(test_standalone_audio_midi_host PRIVATE ${CMAKE_SOURCE_DIR}/shell ${CMAKE_SOURCE_DIR}/shell/ui)
add_test(NAME standalone_audio_midi_host COMMAND test_standalone_audio_midi_host)
find_package(Threads REQUIRED)
add_executable(test_plugin test_plugin.cpp)
target_link_libraries(test_plugin PRIVATE pmo_shell_impl pmo_core pmo_analyze nlohmann_json::nlohmann_json doctest::doctest t57_modules Threads::Threads ${CMAKE_DL_LIBS})
target_include_directories(test_plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_plugin PRIVATE PMO_VERSION="${PROJECT_VERSION}")
pmo_link_modules(test_plugin)
add_test(NAME plugin COMMAND test_plugin)
set_tests_properties(plugin PROPERTIES TIMEOUT 600)
add_executable(test_plugin_edits test_plugin_edits.cpp)
target_link_libraries(test_plugin_edits PRIVATE pmo_shell_impl pmo_core nlohmann_json::nlohmann_json doctest::doctest Threads::Threads ${CMAKE_DL_LIBS})
target_include_directories(test_plugin_edits PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/shell/gui)
pmo_link_modules(test_plugin_edits)
add_test(NAME plugin_edits COMMAND test_plugin_edits)
set_tests_properties(plugin_edits PROPERTIES TIMEOUT 600)
add_executable(test_plugin_random_changes
  plugin_random_changes/main.cpp
  plugin_random_changes/patch_compare.cpp
  plugin_random_changes/patch_generator.cpp
  plugin_random_changes/audio_runner.cpp
  plugin_random_changes/runner.cpp)
target_link_libraries(test_plugin_random_changes PRIVATE pmo_shell_impl pmo_core nlohmann_json::nlohmann_json Threads::Threads ${CMAKE_DL_LIBS})
target_include_directories(test_plugin_random_changes PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/shell/gui)
target_compile_definitions(test_plugin_random_changes PRIVATE
  PMO_GALLERY_DIR="${CMAKE_SOURCE_DIR}/gallery"
  PMO_RANDOM_CHANGES_OUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/plugin_random_changes")
pmo_link_modules(test_plugin_random_changes)
add_test(NAME plugin_random_changes COMMAND test_plugin_random_changes)
set_tests_properties(plugin_random_changes PROPERTIES TIMEOUT 600)
add_executable(test_plugin_alloc test_plugin_alloc.cpp)
target_link_libraries(test_plugin_alloc PRIVATE pmo_shell_impl doctest::doctest t57_modules ${CMAKE_DL_LIBS})
target_include_directories(test_plugin_alloc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
pmo_link_modules(test_plugin_alloc)
add_test(NAME plugin_alloc COMMAND test_plugin_alloc)
set_tests_properties(plugin_alloc PROPERTIES TIMEOUT 600)
if(APPLE)
  add_executable(test_plugin_window
    test_plugin_window.cpp
    window/t16_alloc.cpp
    window/window_host.mm
    window/window_test_modules.cpp
    window/t16_window_cases.cpp
    window/window_input_cases.cpp
    window/patch_identity_cases.cpp
    window/t16_walkthrough.cpp)
  target_link_libraries(test_plugin_window PRIVATE
    pmo_shell_impl pmo_core pmo_patchbay pmo_controlbay pmo_analyze
    nlohmann_json::nlohmann_json doctest::doctest stb_image_write)
  find_library(PMO_COCOA_FRAMEWORK Cocoa REQUIRED)
  find_library(PMO_OPENGL_FRAMEWORK OpenGL REQUIRED)
  target_link_libraries(test_plugin_window PRIVATE ${PMO_COCOA_FRAMEWORK} ${PMO_OPENGL_FRAMEWORK})
  set_source_files_properties(window/window_host.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  pmo_link_modules(test_plugin_window)
  target_include_directories(test_plugin_window PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui ${CMAKE_CURRENT_SOURCE_DIR}/window)
  target_compile_definitions(test_plugin_window PRIVATE
    PMO_WINDOW_OUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/50"
    PMO_WINDOW_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/window/fixtures"
    PMO_WINDOW_EXPECTED="${CMAKE_CURRENT_SOURCE_DIR}/window/expected_edit_patch.json"
    PMO_METER_OUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/59"
    PMO_RENDER_EXE="$<TARGET_FILE:pmo-render>"
    PMO_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  if(PMO_UI_V14_CHROME)
    target_compile_definitions(test_plugin_window PRIVATE PMO_UI_V14_CHROME=1)
  else()
    target_compile_definitions(test_plugin_window PRIVATE PMO_UI_V14_CHROME=0)
  endif()
  add_dependencies(test_plugin_window pmo-render)
  add_test(NAME plugin_window COMMAND test_plugin_window)
  set_tests_properties(plugin_window PROPERTIES TIMEOUT 600)
endif()

add_executable(testhost testhost.cpp)
target_link_libraries(testhost PRIVATE doctest::doctest pmo_core)
target_compile_definitions(testhost PRIVATE
  PMO_RENDER_EXE="$<TARGET_FILE:pmo-render>"
  PMO_TESTHOST_EXE="$<TARGET_FILE:pmo-testhost>"
  PMO_CLAP_ASSET="${CMAKE_BINARY_DIR}/pm_orchestra_assets/PM Orchestra.clap"
  PMO_TESTHOST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/testhost/fixtures"
  PMO_EVIDENCE_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/48")
add_test(NAME testhost COMMAND testhost)
set_tests_properties(testhost PROPERTIES TIMEOUT 600)
if(TARGET pm_orchestra_clap)
  add_dependencies(testhost pm_orchestra_clap)
endif()
if(TARGET pm_orchestra)
  add_dependencies(testhost pm_orchestra)
endif()
foreach(_target pmo_testing nlohmann_json::nlohmann_json)
  if(NOT TARGET ${_target})
    message(FATAL_ERROR "Ticket #9 tests need the CMake target ${_target}, which does not exist")
  endif()
endforeach()

function(pmo_add_t9_test name)
  pmo_add_test(${name} ${ARGN})
  target_link_libraries(test_${name} PRIVATE pmo_testing nlohmann_json::nlohmann_json)
endfunction()

pmo_add_t9_test(module_api module/test_module_api.cpp)
pmo_add_t9_test(module_api_gate module/test_gate.cpp)
pmo_add_t9_test(rig module/test_rig.cpp)
set_tests_properties(rig PROPERTIES RUN_SERIAL TRUE)
pmo_add_t9_test(rig_block_size module/test_rig_block_size.cpp)
pmo_add_t9_test(rig_transport module/test_rig_transport.cpp)
pmo_add_t9_test(module_api_choice_options module/test_choice_options.cpp)
pmo_add_t9_test(module_api_alloc module/test_alloc.cpp)
pmo_add_t9_test(module_api_round2 module/test_round2.cpp)
pmo_add_t9_test(module_api_round2_lanes module/test_round2_lanes.cpp)
pmo_add_t9_test(modetable modules/test_modetable.cpp)
target_compile_definitions(test_modetable PRIVATE PMO_MODETABLE_DIR="${CMAKE_SOURCE_DIR}/core/modetable/tables")
pmo_add_t9_test(patch_json patch/test_patch_json.cpp)
pmo_add_t9_test(patch_json_edge patch/test_patch_edge.cpp)
pmo_add_t9_test(patch_fields patch/test_patch_fields.cpp)
pmo_link_modules(test_patch_fields)
target_compile_definitions(test_patch_json PRIVATE
  PMO_PATCH_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/patch/fixtures")
target_compile_definitions(test_patch_fields PRIVATE
  PMO_PATCH_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/patch/fixtures")
pmo_add_t9_test(module_bypass module/test_bypass.cpp)
pmo_link_modules(test_module_bypass)
pmo_add_t9_test(core_bypass_return core/test_bypass_return.cpp)
pmo_link_modules(test_core_bypass_return)

foreach(_fixture a b dup)
  add_library(t9_fixture_${_fixture} OBJECT module/fixture_${_fixture}.cpp)
  target_link_libraries(t9_fixture_${_fixture} PRIVATE pmo_core nlohmann_json::nlohmann_json)
  target_include_directories(t9_fixture_${_fixture} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endforeach()
pmo_add_t9_test(module_api_registry module/test_registry.cpp)
target_link_libraries(test_module_api_registry PRIVATE t9_fixture_a t9_fixture_b)
pmo_add_t9_test(module_api_registry_dup module/test_registry_dup.cpp)
target_link_libraries(test_module_api_registry_dup PRIVATE t9_fixture_a t9_fixture_dup)

get_property(_t15_modules GLOBAL PROPERTY PMO_MODULE_NAMES)
foreach(_m IN LISTS _t15_modules)
  add_executable(test_module_${_m} modules/test_${_m}.cpp)
  target_link_libraries(test_module_${_m} PRIVATE pmo_core pmo_analyze pmo_testing nlohmann_json::nlohmann_json doctest::doctest)
  target_include_directories(test_module_${_m} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
  add_test(NAME module.${_m} COMMAND test_module_${_m})
  set_tests_properties(module.${_m} PROPERTIES TIMEOUT 600 RUN_SERIAL TRUE)
  add_executable(t15_evidence_${_m} modules/evidence_${_m}.cpp)
  target_link_libraries(t15_evidence_${_m} PRIVATE pmo_core pmo_analyze pmo_testing nlohmann_json::nlohmann_json)
  target_include_directories(t15_evidence_${_m} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
endforeach()
target_link_libraries(test_module_envelope PRIVATE pmo_modules_envelope pmo_modules_note_in)
target_link_libraries(test_module_noise PRIVATE pmo_modules_noise pmo_modules_note_in)
target_compile_definitions(test_module_modal PRIVATE PMO_MODETABLE_DIR="${CMAKE_SOURCE_DIR}/core/modetable/tables")
target_link_libraries(test_module_modal PRIVATE pmo_modules_modal pmo_modules_note_in pmo_modules_strike pmo_modules_voice_mix)
target_compile_definitions(t15_evidence_modal PRIVATE PMO_MODETABLE_DIR="${CMAKE_SOURCE_DIR}/core/modetable/tables")
target_link_libraries(test_module_wavetable PRIVATE pmo_modules_wavetable)
foreach(_m curve sequencer segments expression)
  target_link_libraries(test_module_${_m} PRIVATE pmo_modules_${_m})
  target_link_libraries(t15_evidence_${_m} PRIVATE pmo_modules_${_m})
endforeach()
target_link_libraries(t15_evidence_wavetable PRIVATE pmo_modules_wavetable)
target_link_libraries(test_module_string PRIVATE pmo_modules_string Threads::Threads)
target_link_libraries(t15_evidence_string PRIVATE pmo_modules_string Threads::Threads)
target_sources(test_module_string PRIVATE modules/test_string_extended.cpp
  modules/test_string_audit.cpp modules/test_string_energy.cpp modules/test_string_quality.cpp
  modules/test_string_ticks.cpp modules/test_string_edges.cpp
  modules/test_string_buzz.cpp modules/test_string_bow.cpp)
add_executable(test_module_string_tuning modules/test_string_tuning.cpp)
target_link_libraries(test_module_string_tuning PRIVATE pmo_core pmo_analyze pmo_modules_string pmo_testing nlohmann_json::nlohmann_json doctest::doctest Threads::Threads)
target_include_directories(test_module_string_tuning PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.string_tuning COMMAND test_module_string_tuning)
set_tests_properties(module.string_tuning PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
add_executable(test_string_changes modules/test_string_changes.cpp)
target_link_libraries(test_string_changes PRIVATE pmo_core pmo_analyze pmo_modules_string pmo_testing nlohmann_json::nlohmann_json doctest::doctest Threads::Threads)
target_include_directories(test_string_changes PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.string_changes COMMAND test_string_changes)
set_tests_properties(module.string_changes PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
add_executable(t35_search_string modules/search_string.cpp)
target_link_libraries(t35_search_string PRIVATE pmo_core pmo_testing nlohmann_json::nlohmann_json Threads::Threads)
target_include_directories(t35_search_string PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_executable(t15_evidence_string_part4 modules/evidence_string_part4.cpp)
target_link_libraries(t15_evidence_string_part4 PRIVATE pmo_core pmo_analyze pmo_testing nlohmann_json::nlohmann_json)
target_include_directories(t15_evidence_string_part4 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_executable(t15_evidence_string_bow modules/evidence_string_bow.cpp)
target_link_libraries(t15_evidence_string_bow PRIVATE pmo_core pmo_analyze pmo_modules_string pmo_testing nlohmann_json::nlohmann_json Threads::Threads)
target_include_directories(t15_evidence_string_bow PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
target_compile_definitions(test_module_wavetable PRIVATE PMO_MAKE_WAVETABLES_EXE="$<TARGET_FILE:pmo-make-wavetables>")
add_dependencies(test_module_wavetable pmo-make-wavetables)
add_library(pmo_wavetable_reference STATIC support/wavetable_reference.cpp)
target_link_libraries(pmo_wavetable_reference PRIVATE pmo_core)
target_include_directories(pmo_wavetable_reference PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/support
  ${CMAKE_SOURCE_DIR}/third_party/pocketfft)
target_compile_definitions(pmo_wavetable_reference PRIVATE
  POCKETFFT_NO_MULTITHREADING POCKETFFT_CACHE_SIZE=0)
add_executable(test_wavetable_equivalence modules/test_wavetable_equivalence.cpp)
target_link_libraries(test_wavetable_equivalence PRIVATE
  pmo_core pmo_analyze pmo_testing pmo_modules_wavetable pmo_wavetable_reference
  nlohmann_json::nlohmann_json doctest::doctest)
target_include_directories(test_wavetable_equivalence PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME wavetable_equivalence COMMAND test_wavetable_equivalence)
set_tests_properties(wavetable_equivalence PROPERTIES TIMEOUT 600 RUN_SERIAL TRUE)
string(JOIN "," _t15_expected ${_t15_modules})
add_executable(test_module_registry modules/test_all_modules.cpp)
target_compile_definitions(test_module_registry PRIVATE PMO_EXPECTED_MODULES="${_t15_expected}")
target_link_libraries(test_module_registry PRIVATE pmo_core pmo_analyze pmo_modules pmo_testing nlohmann_json::nlohmann_json doctest::doctest)
pmo_link_modules(test_module_registry)
target_include_directories(test_module_registry PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.registry COMMAND test_module_registry)
set_tests_properties(module.registry PROPERTIES TIMEOUT 120)

add_executable(t9_rig_evidence module/rig_evidence.cpp)
target_link_libraries(t9_rig_evidence PRIVATE pmo_testing nlohmann_json::nlohmann_json)
target_include_directories(t9_rig_evidence PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_subdirectory(engine)
add_subdirectory(voices)

foreach(_t pmo_patchbay pmo_controlbay)
  if(NOT TARGET ${_t})
    message(FATAL_ERROR "Ticket #14: target ${_t} is missing (shell/ui)")
  endif()
endforeach()
function(pmo_add_ui_test name source)
  add_executable(test_${name} ${source} ui/ui_test_modules.cpp)
  target_link_libraries(test_${name} PRIVATE pmo_patchbay pmo_controlbay doctest::doctest)
  target_include_directories(test_${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ui)
  target_compile_definitions(test_${name} PRIVATE
    PMO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/golden"
    PMO_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/fixtures"
    PMO_EVIDENCE_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/${ARGV2}"
    PMO_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
  add_test(NAME ${name} COMMAND test_${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 300)
endfunction()
pmo_add_ui_test(patchbay_ui ui/test_patchbay_ui.cpp 14)
pmo_add_ui_test(controlbay_ui ui/test_controlbay_ui.cpp 41)
add_executable(test_palette_groups ui/test_palette_groups.cpp)
target_link_libraries(test_palette_groups PRIVATE pmo_patchbay doctest::doctest)
pmo_link_modules(test_palette_groups)
add_test(NAME palette_groups COMMAND test_palette_groups)
set_tests_properties(palette_groups PROPERTIES TIMEOUT 120)

add_executable(test_knob_curves ui/test_knob_curves.cpp)
target_link_libraries(test_knob_curves PRIVATE pmo_patchbay pmo_controlbay doctest::doctest)
pmo_link_modules(test_knob_curves)
add_test(NAME knob_curves COMMAND test_knob_curves)
set_tests_properties(knob_curves PROPERTIES TIMEOUT 120)

add_executable(test_live_pictures ui/test_live_pictures.cpp)
target_link_libraries(test_live_pictures PRIVATE pmo_meter doctest::doctest)
add_test(NAME live_pictures COMMAND test_live_pictures)
set_tests_properties(live_pictures PROPERTIES TIMEOUT 120)
add_executable(pmo_make_ui_fixtures ui/make_fixtures.cpp ui/ui_test_modules.cpp)
target_link_libraries(pmo_make_ui_fixtures PRIVATE pmo_patchbay)
add_executable(test_meter ui/test_meter.cpp)
target_link_libraries(test_meter PRIVATE pmo_meter doctest::doctest)
target_compile_definitions(test_meter PRIVATE PMO_EVIDENCE_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/59")
add_test(NAME meter COMMAND test_meter)
set_tests_properties(meter PROPERTIES TIMEOUT 120)

if(NOT TARGET pmo_modetable_editor)
  message(FATAL_ERROR "Part 2: target pmo_modetable_editor is missing")
endif()
add_executable(test_modetable_editor modetable/test_modetable_editor.cpp)
target_link_libraries(test_modetable_editor PRIVATE pmo_modetable_editor pmo_patchbay doctest::doctest)
pmo_link_modules(test_modetable_editor)
target_include_directories(test_modetable_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/modetable)
target_compile_definitions(test_modetable_editor PRIVATE
  PMO_MODETABLE_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/modetable/golden"
  PMO_MODETABLE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/modetable/fixtures"
  PMO_MODETABLE_EXPECTED="${CMAKE_CURRENT_SOURCE_DIR}/modetable/expected_session_patch.json"
  PMO_MODETABLE_OUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/42"
  PMO_MODETABLE_DIR="${CMAKE_SOURCE_DIR}/core/modetable/tables")
add_test(NAME modetable_editor COMMAND test_modetable_editor)
set_tests_properties(modetable_editor PROPERTIES TIMEOUT 300)

if(NOT TARGET pmo_wavetable_picker)
  message(FATAL_ERROR "Part 3: target pmo_wavetable_picker is missing")
endif()
add_executable(test_wavetable_assets wavetable/test_wavetable_assets.cpp)
target_link_libraries(test_wavetable_assets PRIVATE
  pmo_core pmo_analyze pmo_testing pmo_modules_wavetable nlohmann_json::nlohmann_json doctest::doctest)
target_include_directories(test_wavetable_assets PRIVATE ${CMAKE_SOURCE_DIR}/modules)
target_compile_definitions(test_wavetable_assets PRIVATE
  PMO_WAVETABLE_OUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/43"
  PMO_WAVETABLE_EXPECTED_NAMES="${CMAKE_CURRENT_SOURCE_DIR}/wavetable/expected_factory_names.txt"
  PMO_ANALYZE_EXE="$<TARGET_FILE:pmo-analyze>")
add_dependencies(test_wavetable_assets pmo-analyze)
add_test(NAME wavetable_assets COMMAND test_wavetable_assets)
set_tests_properties(wavetable_assets PROPERTIES TIMEOUT 600)

add_executable(test_wavetable_picker wavetable/test_wavetable_picker.cpp)
target_link_libraries(test_wavetable_picker PRIVATE
  pmo_wavetable_picker pmo_patchbay pmo_testing doctest::doctest)
pmo_link_modules(test_wavetable_picker)
target_include_directories(test_wavetable_picker PRIVATE ${CMAKE_SOURCE_DIR}/modules)
target_compile_definitions(test_wavetable_picker PRIVATE
  PMO_WAVETABLE_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/wavetable/golden"
  PMO_WAVETABLE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/wavetable/fixtures"
  PMO_WAVETABLE_EXPECTED="${CMAKE_CURRENT_SOURCE_DIR}/wavetable/expected_picker_patch.json"
  PMO_WAVETABLE_OUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/43")
add_test(NAME wavetable_picker COMMAND test_wavetable_picker)
set_tests_properties(wavetable_picker PROPERTIES TIMEOUT 600)

add_executable(test_curve_edit ui/editors/test_curve_edit.cpp)
target_link_libraries(test_curve_edit PRIVATE pmo_curve_edit pmo_patchbay doctest::doctest)
pmo_link_modules(test_curve_edit)
target_include_directories(test_curve_edit PRIVATE ${CMAKE_SOURCE_DIR}/modules)
add_test(NAME curve_edit COMMAND test_curve_edit)
set_tests_properties(curve_edit PROPERTIES TIMEOUT 300)

add_executable(test_segments_editor ui/editors/test_segments_editor.cpp)
target_link_libraries(test_segments_editor PRIVATE pmo_segments_editor pmo_patchbay doctest::doctest)
pmo_link_modules(test_segments_editor)
target_include_directories(test_segments_editor PRIVATE ${CMAKE_SOURCE_DIR}/modules)
add_test(NAME segments_editor COMMAND test_segments_editor)
set_tests_properties(segments_editor PROPERTIES TIMEOUT 300)

add_executable(test_sequencer_editor
  ui/editors/test_sequencer_editor.cpp
  ${CMAKE_SOURCE_DIR}/shell/ui/sequencer/sequencer_editor.cpp)
target_link_libraries(test_sequencer_editor PRIVATE pmo_patchbay doctest::doctest)
pmo_link_modules(test_sequencer_editor)
target_include_directories(test_sequencer_editor PRIVATE
  ${CMAKE_SOURCE_DIR}/shell/ui
  ${CMAKE_SOURCE_DIR}/modules)
add_test(NAME sequencer_editor COMMAND test_sequencer_editor)
set_tests_properties(sequencer_editor PROPERTIES TIMEOUT 300)

add_executable(test_expression_editor
  ui/editors/test_expression_editor.cpp
  ${CMAKE_SOURCE_DIR}/shell/ui/expression/expression_editor.cpp)
target_link_libraries(test_expression_editor PRIVATE pmo_patchbay doctest::doctest)
pmo_link_modules(test_expression_editor)
target_include_directories(test_expression_editor PRIVATE
  ${CMAKE_SOURCE_DIR}/shell/ui
  ${CMAKE_SOURCE_DIR}/modules)
add_test(NAME expression_editor COMMAND test_expression_editor)
set_tests_properties(expression_editor PROPERTIES TIMEOUT 300)

add_executable(test_module_conformance modules/test_conformance.cpp)
target_link_libraries(test_module_conformance PRIVATE pmo_core pmo_analyze pmo_modules pmo_testing nlohmann_json::nlohmann_json doctest::doctest)
pmo_link_modules(test_module_conformance)
target_include_directories(test_module_conformance PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.conformance COMMAND test_module_conformance)
set_tests_properties(module.conformance PROPERTIES TIMEOUT 600)

add_executable(test_modal_targets modules/test_modal_targets.cpp)
target_link_libraries(test_modal_targets PRIVATE pmo_core nlohmann_json::nlohmann_json doctest::doctest)
pmo_link_modules(test_modal_targets)
target_include_directories(test_modal_targets PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.modal_targets COMMAND test_modal_targets)
set_tests_properties(module.modal_targets PROPERTIES TIMEOUT 600)

add_executable(test_parameter_settle modules/test_parameter_settle.cpp)
target_link_libraries(test_parameter_settle PRIVATE pmo_core pmo_analyze pmo_modules pmo_testing nlohmann_json::nlohmann_json doctest::doctest)
pmo_link_modules(test_parameter_settle)
target_include_directories(test_parameter_settle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.parameter_settle COMMAND test_parameter_settle)
set_tests_properties(module.parameter_settle PROPERTIES TIMEOUT 300)

add_executable(test_module_conformance_faults modules/test_conformance_faults.cpp)
target_link_libraries(test_module_conformance_faults PRIVATE pmo_core pmo_analyze pmo_testing nlohmann_json::nlohmann_json doctest::doctest)
target_include_directories(test_module_conformance_faults PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.conformance_faults COMMAND test_module_conformance_faults)
set_tests_properties(module.conformance_faults PROPERTIES TIMEOUT 120)

add_executable(test_module_scaling modules/test_scaling.cpp)
target_link_libraries(test_module_scaling PRIVATE pmo_core pmo_analyze pmo_modules pmo_testing nlohmann_json::nlohmann_json doctest::doctest)
pmo_link_modules(test_module_scaling)
target_include_directories(test_module_scaling PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../modules)
add_test(NAME module.scaling COMMAND test_module_scaling)
set_tests_properties(module.scaling PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)

if(NOT TARGET pmo_moduleref OR NOT TARGET pmo-moduleref)
  message(FATAL_ERROR "tools/moduleref targets pmo_moduleref and pmo-moduleref are missing")
endif()
add_executable(test_moduleref_format test_moduleref.cpp)
target_link_libraries(test_moduleref_format PRIVATE pmo_moduleref doctest::doctest)
add_test(NAME moduleref_format COMMAND test_moduleref_format)
add_test(NAME moduleref COMMAND ${CMAKE_COMMAND}
  -DMODULEREF=$<TARGET_FILE:pmo-moduleref>
  -DOUT=${CMAKE_CURRENT_BINARY_DIR}/modules.md
  -DEXPECTED=${CMAKE_SOURCE_DIR}/docs/modules.md
  -P ${CMAKE_CURRENT_SOURCE_DIR}/moduleref/check.cmake)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME third_party_audit COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/third-party-audit)
set_tests_properties(third_party_audit PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME third_party_audit_test COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party_audit_test.py ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR})
set_tests_properties(third_party_audit_test PROPERTIES TIMEOUT 120)
add_test(NAME module_icons_check COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_SOURCE_DIR}/scripts/generate_module_icons.py --check)
set_tests_properties(module_icons_check PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

add_subdirectory(mcp)
add_subdirectory(window_real)

find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_executable(test_gallery gallery/test_gallery.cpp)
target_link_libraries(test_gallery PRIVATE pmo_core pmo_analyze pmo_modules nlohmann_json::nlohmann_json)
target_include_directories(test_gallery PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_gallery PRIVATE
  PMO_GALLERY_DIR="${CMAKE_SOURCE_DIR}/gallery"
  PMO_GALLERY_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/gallery"
  PMO_RENDER_EXE="$<TARGET_FILE:pmo-render>"
  PMO_TESTHOST_EXE="$<TARGET_FILE:pmo-testhost>"
  PMO_CLAP_ASSET="${CMAKE_BINARY_DIR}/pm_orchestra_assets/PM Orchestra.clap"
  PMO_PYTHON_EXE="${Python3_EXECUTABLE}")
pmo_link_modules(test_gallery)
add_dependencies(test_gallery pmo-render pmo-testhost)
if(TARGET pm_orchestra_clap)
  add_dependencies(test_gallery pm_orchestra_clap)
endif()
if(TARGET pm_orchestra)
  add_dependencies(test_gallery pm_orchestra)
endif()
file(GLOB _pmo_gallery_patches CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/gallery/*/patch.json")
foreach(_patch IN LISTS _pmo_gallery_patches)
  get_filename_component(_patch_dir "${_patch}" DIRECTORY)
  get_filename_component(_patch_name "${_patch_dir}" NAME)
  add_test(NAME gallery_${_patch_name} COMMAND test_gallery ${_patch_name})
  set_tests_properties(gallery_${_patch_name} PROPERTIES LABELS gallery TIMEOUT 600)
endforeach()

add_executable(test_tad_theme ui/T1/test_tad_theme.cpp ui/T1/specimen.cpp)
target_link_libraries(test_tad_theme PRIVATE pmo_tad pmo_gui_harness doctest::doctest)
target_include_directories(test_tad_theme PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/ui/T1
  ${CMAKE_SOURCE_DIR}/shell/ui
  ${CMAKE_SOURCE_DIR}/third_party/imgui-node-editor)
target_compile_definitions(test_tad_theme PRIVATE
  PMO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/T1/golden"
  PMO_EVIDENCE_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/T1"
  PMO_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  PMO_FONT_DIR="${CMAKE_SOURCE_DIR}/shell/ui/fonts"
  PMO_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME tad_theme COMMAND test_tad_theme)
set_tests_properties(tad_theme PROPERTIES TIMEOUT 600)

get_property(_pmo_ui_targets GLOBAL PROPERTY PMO_UI_TARGETS)
foreach(_ticket IN ITEMS T2a T2b T3 T4a T4b T5 T6a T6b T7 T8 T9a T10 T9b T11 T12 T13 T14a T14b T15 T16 T17 T18 V11canvas)
  file(GLOB _ticket_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/${_ticket}/*.cpp")
  if(_ticket_sources)
    add_executable(test_ui_${_ticket} ${_ticket_sources})
    target_link_libraries(test_ui_${_ticket} PRIVATE
      ${_pmo_ui_targets} pmo_gui_harness pmo_patchbay pmo_controlbay pmo_modetable_editor pmo_wavetable_picker
      pmo_core pmo_testing pmo_analyze doctest::doctest)
    target_include_directories(test_ui_${_ticket} PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/ui/${_ticket}
      ${CMAKE_SOURCE_DIR}/shell/ui)
    target_compile_definitions(test_ui_${_ticket} PRIVATE
      PMO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/${_ticket}/golden"
      PMO_EVIDENCE_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/${_ticket}"
      PMO_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/${_ticket}/fixtures"
      PMO_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
      PMO_VERSION="${PROJECT_VERSION}"
      PMO_MODETABLE_DIR="${CMAKE_SOURCE_DIR}/core/modetable/tables"
      PMO_ANALYZE_EXE="$<TARGET_FILE:pmo-analyze>"
      PMO_RENDER_EXE="$<TARGET_FILE:pmo-render>"
      PMO_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME ui_${_ticket} COMMAND test_ui_${_ticket})
    set_tests_properties(ui_${_ticket} PROPERTIES TIMEOUT 600)
  endif()
endforeach()

foreach(_ticket T4a T4b T5 T6a T6b T7 T8 T9a T9b T10 T11 T12 T13 T14a T14b T15 T16 T17 T18 V11canvas)
  if(TARGET test_ui_${_ticket})
    pmo_link_modules(test_ui_${_ticket})
    target_include_directories(test_ui_${_ticket} PRIVATE ${CMAKE_SOURCE_DIR}/modules)
  endif()
endforeach()

foreach(_ticket T11 T12)
  if(TARGET test_ui_${_ticket})
    target_compile_definitions(test_ui_${_ticket} PRIVATE PMO_GALLERY_DIR="${CMAKE_SOURCE_DIR}/gallery")
  endif()
endforeach()

if(TARGET test_ui_T17)
  target_sources(test_ui_T17 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui/v14_patchbay.cpp)
  target_include_directories(test_ui_T17 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui)
  target_link_libraries(test_ui_T17 PRIVATE pmo_library pmo_file_panel)
endif()

if(TARGET test_ui_T15)
  target_sources(test_ui_T15 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui/v14_patchbay.cpp
    ${CMAKE_SOURCE_DIR}/shell/gui/laptop_keys.cpp)
  target_include_directories(test_ui_T15 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui ${CMAKE_CURRENT_SOURCE_DIR}/ui/T17
                             ${CMAKE_CURRENT_SOURCE_DIR}/ui/T18)
  target_link_libraries(test_ui_T15 PRIVATE pmo_library pmo_file_panel)
endif()

if(TARGET test_ui_T18)
  target_sources(test_ui_T18 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui/v14_patchbay.cpp)
  target_include_directories(test_ui_T18 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui ${CMAKE_CURRENT_SOURCE_DIR}/ui/T17)
  target_link_libraries(test_ui_T18 PRIVATE pmo_library pmo_file_panel)
  target_compile_definitions(test_ui_T18 PRIVATE PMO_T17_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/ui/T17/fixtures"
                             PMO_GALLERY_DIR="${CMAKE_SOURCE_DIR}/gallery")
endif()

foreach(_ticket T13 T14a T14b)
  if(TARGET test_ui_${_ticket})
    target_sources(test_ui_${_ticket} PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui/v14_patchbay.cpp)
    target_include_directories(test_ui_${_ticket} PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui
      ${CMAKE_CURRENT_SOURCE_DIR}/ui/T17 ${CMAKE_CURRENT_SOURCE_DIR}/ui/T18 ${CMAKE_CURRENT_SOURCE_DIR}/ui/T13)
    target_link_libraries(test_ui_${_ticket} PRIVATE pmo_library pmo_file_panel)
  endif()
endforeach()

if(TARGET test_ui_V11canvas)
  target_sources(test_ui_V11canvas PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui/v14_patchbay.cpp)
  target_include_directories(test_ui_V11canvas PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui
                             ${CMAKE_CURRENT_SOURCE_DIR}/ui/T17 ${CMAKE_CURRENT_SOURCE_DIR}/ui/T18)
  target_link_libraries(test_ui_V11canvas PRIVATE pmo_library pmo_file_panel)
  target_compile_definitions(test_ui_V11canvas PRIVATE PMO_GALLERY_DIR="${CMAKE_SOURCE_DIR}/gallery"
    PMO_T5_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/T5/fixtures")
endif()

if(TARGET test_ui_T16)
  target_sources(test_ui_T16 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui/v14_patchbay.cpp)
  target_include_directories(test_ui_T16 PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui)
  target_link_libraries(test_ui_T16 PRIVATE pmo_library pmo_file_panel)
endif()

function(pmo_isolate_settings target)
  if(TARGET ${target})
    target_sources(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support/settings_isolation.cpp)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
  endif()
endfunction()

foreach(_target test_plugin test_plugin_edits test_plugin_alloc test_standalone_audio_midi_host test_shell_entry
                 test_plugin_window testhost test_live_mcp test_cc_in_engine)
  pmo_isolate_settings(${_target})
endforeach()
foreach(_ticket T2a T2b T3 T4a T4b T5 T6a T6b T7 T8 T9a T10 T9b T11 T12 T13 T14a T14b T15 T16 T17 T18 V11canvas)
  pmo_isolate_settings(test_ui_${_ticket})
endforeach()

if(APPLE AND TARGET pm_orchestra_all)
  add_test(NAME bundle_versions COMMAND ${CMAKE_COMMAND}
    -DSOURCE_DIR=${CMAKE_SOURCE_DIR} -DASSETS_DIR=${CMAKE_BINARY_DIR}/pm_orchestra_assets
    -P ${CMAKE_CURRENT_SOURCE_DIR}/check_versions.cmake)
endif()
