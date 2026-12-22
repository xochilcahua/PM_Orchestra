# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(pmo-make-wavetables main.cpp)
target_link_libraries(pmo-make-wavetables PRIVATE pmo_core pmo_modules_wavetable)
target_include_directories(pmo-make-wavetables PRIVATE ${CMAKE_SOURCE_DIR}/modules)
set_target_properties(pmo-make-wavetables PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
