cmake_minimum_required(VERSION 3.28)
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version")
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
project(PMOrchestra VERSION 0.0.1 LANGUAGES C CXX)
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "")
endif()
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(WIN32)
  add_compile_definitions(NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  set(PMO_FP_FLAGS /clang:-ffp-contract=off /clang:-fno-fast-math)
  set(PMO_HIDE_VISIBILITY /clang:-fvisibility=hidden /clang:-fvisibility-inlines-hidden)
  set(PMO_SILENT_WARNINGS /w)
  set(PMO_CLANG_CL ON)
else()
  set(PMO_FP_FLAGS -ffp-contract=off -fno-fast-math)
  set(PMO_HIDE_VISIBILITY -fvisibility=hidden -fvisibility-inlines-hidden)
  set(PMO_SILENT_WARNINGS -w)
  set(PMO_CLANG_CL OFF)
endif()

add_library(pmo_build_flags INTERFACE)
if(PMO_CLANG_CL)
  target_compile_options(pmo_build_flags INTERFACE
    ${PMO_FP_FLAGS} /clang:-Wall /clang:-Wextra /EHsc /bigobj)
elseif(MSVC)
  target_compile_options(pmo_build_flags INTERFACE
    /fp:precise /EHsc /bigobj)
else()
  target_compile_options(pmo_build_flags INTERFACE
    ${PMO_FP_FLAGS} -Wall -Wextra)
endif()

if(CMAKE_OSX_ARCHITECTURES)
  set(_pmo_archs "${CMAKE_OSX_ARCHITECTURES}")
else()
  set(_pmo_archs "${CMAKE_SYSTEM_PROCESSOR}")
endif()
if(_pmo_archs MATCHES "x86_64|AMD64|x64")
  if(PMO_CLANG_CL)
    target_compile_options(pmo_build_flags INTERFACE
      /clang:-msse4.2 /clang:-mno-fma /clang:-mno-avx /clang:-mno-avx2)
  elseif(NOT MSVC)
    target_compile_options(pmo_build_flags INTERFACE -msse4.2)
  endif()
endif()

add_library(simde INTERFACE)
target_include_directories(simde SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/simde)

add_library(doctest INTERFACE)
add_library(doctest::doctest ALIAS doctest)
target_include_directories(doctest SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/doctest)

add_library(nlohmann_json INTERFACE)
add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
target_include_directories(nlohmann_json SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nlohmann_json)

add_library(pmo_stb_image_write STATIC tools/analyze/src/stb_impl.cpp)
target_include_directories(pmo_stb_image_write SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb_image_write)
target_link_libraries(pmo_stb_image_write PRIVATE pmo_build_flags)
target_compile_options(pmo_stb_image_write PRIVATE -w)

set(_pmo_modetable_ids marimba vibraphone agogo glass singing_bowl bell_simple vowel_a vowel_e
  vowel_i vowel_o vowel_u violin_body tambourine sleigh_bells)
set(_pmo_modetable_cpp "${CMAKE_CURRENT_BINARY_DIR}/modetable_tables.cpp")
file(WRITE "${_pmo_modetable_cpp}"
  "#include <pmo/modetable.h>\nnamespace pmo::modetable {\nnamespace {\nconstexpr ShippedTable kTables[] = {\n")
foreach(_pmo_id IN LISTS _pmo_modetable_ids)
  file(READ "${CMAKE_CURRENT_SOURCE_DIR}/core/modetable/tables/${_pmo_id}.json" _pmo_json)
  file(APPEND "${_pmo_modetable_cpp}"
    "{ \"${_pmo_id}\", R\"PMOTABLE(${_pmo_json})PMOTABLE\" },\n")
endforeach()
file(APPEND "${_pmo_modetable_cpp}"
  "};\n}\nstd::span<const ShippedTable> shipped_tables() { return kTables; }\n}\n")

add_library(pmo_core STATIC core/src/module_instance.cpp core/src/patch.cpp core/src/registry.cpp
  core/src/engine/compile.cpp core/src/engine/engine.cpp core/src/engine/schedule.cpp
  core/src/engine/live_edit.cpp core/src/engine/notes.cpp core/modetable/modetable.cpp
  "${_pmo_modetable_cpp}")
set_target_properties(pmo_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(pmo_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/include)
target_include_directories(pmo_core PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/readerwriterqueue
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sst-voicemanager/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sst-cpputils/include)
target_link_libraries(pmo_core PUBLIC pmo_build_flags simde nlohmann_json::nlohmann_json)

add_library(pmo_testing STATIC core/testing/module_rig.cpp)
target_include_directories(pmo_testing PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/testing/include)
target_include_directories(pmo_testing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(pmo_testing PUBLIC pmo_core)

add_subdirectory(tools/wavetables)
add_subdirectory(modules)

add_subdirectory(shell/gui_harness)

add_subdirectory(shell/ui)

enable_testing()
add_subdirectory(tools/analyze)
add_subdirectory(tools/render)
add_subdirectory(tools/testhost)
add_subdirectory(tools/mcp)
add_subdirectory(tools/moduleref)
add_subdirectory(tools/wavetable_gen)
add_subdirectory(shell)
add_subdirectory(tests)
