add_library(pmo_notes STATIC src/notes.cpp)
target_include_directories(pmo_notes PUBLIC include)
target_link_libraries(pmo_notes PUBLIC pmo_core)

add_library(pmo_render STATIC src/run.cpp)
target_include_directories(pmo_render PUBLIC include)
target_link_libraries(pmo_render PUBLIC pmo_core PRIVATE pmo_analyze pmo_notes)

add_executable(pmo-render src/main.cpp)
target_link_libraries(pmo-render PRIVATE pmo_render)
pmo_link_modules(pmo-render)
set_target_properties(pmo-render PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
