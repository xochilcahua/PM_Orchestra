function(pmo_add_voices_test name source)
  add_executable(test_${name} ${source})
  target_link_libraries(test_${name} PRIVATE pmo_core pmo_analyze pmo_modules t13_modules t37_modules
    nlohmann_json::nlohmann_json doctest::doctest)
  target_include_directories(test_${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
  target_compile_definitions(test_${name} PRIVATE
    PMO_RENDER_EXE="$<TARGET_FILE:pmo-render>"
    PMO_RENDER_TEST_EXE="$<TARGET_FILE:pmo-render-test>"
    PMO_ANALYZE_EXE="$<TARGET_FILE:pmo-analyze>"
    PMO_VOICES_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
  pmo_link_modules(test_${name})
  add_dependencies(test_${name} pmo-render pmo-render-test pmo-analyze)
  add_test(NAME ${name} COMMAND test_${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 900)
endfunction()

foreach(_t inference lifetime guard lanes note_in voice_mix script determinism cpu cpu_sound cpu_audit alloc glide end_of_block mpe controllers cut_click waiting_events)
  pmo_add_voices_test(voices_${_t} voices_${_t}.cpp)
endforeach()

target_link_libraries(test_voices_note_in PRIVATE pmo_notes)
target_link_libraries(test_voices_controllers PRIVATE pmo_notes)
target_compile_definitions(test_voices_controllers PRIVATE
  PMO_TESTHOST_EXE="$<TARGET_FILE:pmo-testhost>"
  PMO_CLAP_ASSET="${CMAKE_BINARY_DIR}/pm_orchestra_assets/PM Orchestra.clap")
add_dependencies(test_voices_controllers pmo-testhost)
if(TARGET pm_orchestra_clap)
  add_dependencies(test_voices_controllers pm_orchestra_clap)
endif()
if(TARGET pm_orchestra)
  add_dependencies(test_voices_controllers pm_orchestra)
endif()

target_link_libraries(test_voices_mpe PRIVATE pmo_notes)
target_compile_definitions(test_voices_mpe PRIVATE
  PMO_MPE_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data/mpe"
  PMO_MPE_EVIDENCE_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/53/mpe"
  PMO_MPE_TRACKED_EVIDENCE="${CMAKE_SOURCE_DIR}/evidence/53/mpe"
  PMO_TESTHOST_EXE="$<TARGET_FILE:pmo-testhost>"
  PMO_CLAP_ASSET="${CMAKE_BINARY_DIR}/pm_orchestra_assets/PM Orchestra.clap")
add_dependencies(test_voices_mpe pmo-testhost)
if(TARGET pm_orchestra_clap)
  add_dependencies(test_voices_mpe pm_orchestra_clap)
endif()
if(TARGET pm_orchestra)
  add_dependencies(test_voices_mpe pm_orchestra)
endif()

set_tests_properties(voices_cpu voices_end_of_block PROPERTIES RUN_SERIAL TRUE)

add_executable(test_voices_rules voices_rules.cpp)
target_link_libraries(test_voices_rules PRIVATE pmo_core pmo_analyze pmo_modules t13_modules t37_modules
  nlohmann_json::nlohmann_json doctest::doctest)
target_include_directories(test_voices_rules PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
pmo_link_modules(test_voices_rules)
add_test(NAME voices_rules COMMAND test_voices_rules "--test-case-exclude=rules: tails random,rules: large pedal drain above 256 notes,rules: large random chokes wildcards priorities")
set_tests_properties(voices_rules PROPERTIES TIMEOUT 900)
add_test(NAME voices_rules_large_pedal COMMAND test_voices_rules "--test-case=rules: large pedal drain above 256 notes")
set_tests_properties(voices_rules_large_pedal PROPERTIES TIMEOUT 900)
add_test(NAME voices_rules_large_random COMMAND test_voices_rules "--test-case=rules: large random chokes wildcards priorities")
set_tests_properties(voices_rules_large_random PROPERTIES TIMEOUT 900)
foreach(_i RANGE 0 19)
  add_test(NAME voices_rules_tails_${_i} COMMAND test_voices_rules "--test-case=rules: tails random")
  set_tests_properties(voices_rules_tails_${_i} PROPERTIES TIMEOUT 900
    ENVIRONMENT "PMO_TAILS_CHUNK=${_i}")
endforeach()
