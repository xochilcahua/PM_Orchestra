add_executable(pmo-testhost src/main.cpp)
target_link_libraries(pmo-testhost PRIVATE clap pmo_analyze pmo_notes pmo_build_flags nlohmann_json::nlohmann_json ${CMAKE_DL_LIBS})

target_include_directories(pmo-testhost PRIVATE ${CMAKE_SOURCE_DIR}/tests/support)
