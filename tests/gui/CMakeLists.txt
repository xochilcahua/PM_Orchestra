if(NOT TARGET pmo_gui_harness)
  message(FATAL_ERROR "Ticket #11: target pmo_gui_harness is missing. The implementer must provide it "
                      "(see the expectations at the top of tests/gui/CMakeLists.txt).")
endif()

function(pmo_add_gui_test name source)
  add_executable(test_${name} ${source})
  target_link_libraries(test_${name} PRIVATE pmo_gui_harness doctest::doctest)
  target_compile_definitions(test_${name} PRIVATE
    PMO_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    PMO_EVIDENCE_DIR="${CMAKE_CURRENT_BINARY_DIR}/evidence/11"
    PMO_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
  add_test(NAME ${name} COMMAND test_${name})
endfunction()

pmo_add_gui_test(gui_harness_rasterizer test_rasterizer.cpp)
pmo_add_gui_test(gui_harness_input test_input.cpp)
pmo_add_gui_test(gui_harness_golden test_golden.cpp)
pmo_add_gui_test(gui_harness_patchbay test_patchbay.cpp)
pmo_add_gui_test(gui_harness_followups test_followups.cpp)
