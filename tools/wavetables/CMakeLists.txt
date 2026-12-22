# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(pmo-build-wavetables
  main.cpp
  factory_stub.cpp
  ${CMAKE_SOURCE_DIR}/modules/wavetable/wavetable.cpp)
target_include_directories(pmo-build-wavetables PRIVATE
  ${CMAKE_SOURCE_DIR}/modules
  ${CMAKE_SOURCE_DIR}/third_party/pocketfft)
target_compile_definitions(pmo-build-wavetables PRIVATE
  POCKETFFT_NO_MULTITHREADING POCKETFFT_CACHE_SIZE=0)
target_link_libraries(pmo-build-wavetables PRIVATE pmo_core)
set_target_properties(pmo-build-wavetables PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
