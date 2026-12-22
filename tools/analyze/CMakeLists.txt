add_library(pmo_pocketfft INTERFACE)
target_include_directories(pmo_pocketfft SYSTEM INTERFACE ${PROJECT_SOURCE_DIR}/third_party/pocketfft)
target_compile_definitions(pmo_pocketfft INTERFACE POCKETFFT_NO_MULTITHREADING POCKETFFT_CACHE_SIZE=0)

add_library(pmo_analyze STATIC src/wav.cpp src/measure.cpp src/partials.cpp src/spectrogram.cpp src/report.cpp)
target_include_directories(pmo_analyze PUBLIC include)
target_link_libraries(pmo_analyze PUBLIC pmo_build_flags PRIVATE pmo_pocketfft pmo_stb_image_write)

add_executable(pmo-analyze src/main.cpp)
target_link_libraries(pmo-analyze PRIVATE pmo_analyze)
set_target_properties(pmo-analyze PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
