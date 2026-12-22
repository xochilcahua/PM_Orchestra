add_library(pmo_mcp STATIC src/server.cpp)
target_include_directories(pmo_mcp PUBLIC include)
target_link_libraries(pmo_mcp PUBLIC pmo_core pmo_render pmo_analyze nlohmann_json::nlohmann_json)

add_executable(pmo-mcp src/main.cpp)
target_link_libraries(pmo-mcp PRIVATE pmo_mcp)
pmo_link_modules(pmo-mcp)
set_target_properties(pmo-mcp PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
