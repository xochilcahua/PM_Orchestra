add_library(pmo_moduleref STATIC src/format.cpp)
target_include_directories(pmo_moduleref PUBLIC include)
target_link_libraries(pmo_moduleref PUBLIC pmo_core)

add_executable(pmo-moduleref src/main.cpp)
target_link_libraries(pmo-moduleref PRIVATE pmo_moduleref)
pmo_link_modules(pmo-moduleref)
set_target_properties(pmo-moduleref PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
