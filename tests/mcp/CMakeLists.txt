if(NOT TARGET pmo_mcp OR NOT TARGET pmo-mcp)
  message(FATAL_ERROR "Ticket #56: targets pmo_mcp (static library) and pmo-mcp (executable) are "
                      "missing; add_subdirectory(tools/mcp) must come before add_subdirectory(tests)")
endif()

add_executable(test_mcp test_mcp.cpp)
target_link_libraries(test_mcp PRIVATE pmo_core pmo_analyze pmo_modules nlohmann_json::nlohmann_json doctest::doctest)
pmo_link_modules(test_mcp)
target_include_directories(test_mcp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/.. ${CMAKE_CURRENT_SOURCE_DIR}/../../modules)
target_compile_definitions(test_mcp PRIVATE
  PMO_MCP_EXE="$<TARGET_FILE:pmo-mcp>"
  PMO_RENDER_EXE="$<TARGET_FILE:pmo-render>"
  PMO_ANALYZE_EXE="$<TARGET_FILE:pmo-analyze>")
add_dependencies(test_mcp pmo-mcp pmo-render pmo-analyze)
add_test(NAME mcp COMMAND test_mcp)
set_tests_properties(mcp PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)

add_executable(test_live_host test_live_host.cpp)
target_link_libraries(test_live_host PRIVATE
  pmo_shell_impl pmo_core pmo_analyze t37_modules nlohmann_json::nlohmann_json ${CMAKE_DL_LIBS})
pmo_link_modules(test_live_host)
target_include_directories(test_live_host PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_executable(test_live_mcp test_live_mcp.cpp)
target_link_libraries(test_live_mcp PRIVATE
  pmo_core pmo_analyze pmo_modules t37_modules nlohmann_json::nlohmann_json doctest::doctest)
pmo_link_modules(test_live_mcp)
target_include_directories(test_live_mcp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../modules ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_definitions(test_live_mcp PRIVATE
  PMO_LIVE_HOST_EXE="$<TARGET_FILE:test_live_host>"
  PMO_RENDER_EXE="$<TARGET_FILE:pmo-render>")
add_dependencies(test_live_mcp test_live_host pmo-render)
add_test(NAME mcp_live COMMAND test_live_mcp)
set_tests_properties(mcp_live PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
