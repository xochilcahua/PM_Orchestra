# SPDX-License-Identifier: GPL-3.0-or-later
include(FetchContent)

FetchContent_Declare(clap
  GIT_REPOSITORY https://github.com/free-audio/clap.git
  GIT_TAG 195b42a004144fab0b3cf95e9c067187d15365b7
)
FetchContent_Declare(clap_wrapper
  GIT_REPOSITORY https://github.com/free-audio/clap-wrapper.git
  GIT_TAG c3a2531a5e66572b4246fc64271e2103d0de37bb
)
FetchContent_Declare(vst3sdk
  GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
  GIT_TAG 9fad9770f2ae8542ab1a548a68c1ad1ac690abe0
  GIT_SUBMODULES base public.sdk pluginterfaces cmake
  SOURCE_SUBDIR pmo-download-only
)

set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES ON CACHE BOOL "" FORCE)
set(CLAP_WRAPPER_CXX_STANDARD 20 CACHE STRING "" FORCE)
set(CLAP_WRAPPER_COPY_AFTER_BUILD OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(clap vst3sdk)
set(VST3_SDK_ROOT "${vst3sdk_SOURCE_DIR}" CACHE PATH "VST3 SDK (fetched by shell/CMakeLists.txt)" FORCE)
FetchContent_MakeAvailable(clap_wrapper)

file(READ "${clap_wrapper_SOURCE_DIR}/cmake/base_sdks.cmake" _pmo_sdks)
foreach(_pin "AudioUnitSDK-1.1.0" "6.0.1" "6.0.0")
  string(FIND "${_pmo_sdks}" "GIT_TAG \"${_pin}\"" _pmo_at)
  if(_pmo_at EQUAL -1)
    message(FATAL_ERROR "clap-wrapper no longer fetches GIT_TAG ${_pin}; update THIRD_PARTY.md and this check")
  endif()
endforeach()

add_subdirectory(gui)

add_library(pmo_shell_impl STATIC plugin.cpp standalone_audio_midi_host.cpp)
target_include_directories(pmo_shell_impl PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/gui)
target_link_libraries(pmo_shell_impl PUBLIC clap clap-wrapper-extensions pmo_core pmo_plugin_gui PRIVATE pmo_build_flags pmo_mcp pmo_notes)
target_compile_options(pmo_shell_impl PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)

set(PMO_AU_TYPE "aumu")
set(PMO_AU_SUBTYPE "Pmor")
set(PMO_AU_MANUFACTURER_CODE "PmOA")
set(PMO_AU_MANUFACTURER_NAME "PM Orchestra")
set(PMO_CLAP_ID "org.pmorchestra.pm-orchestra")

set(_pmo_formats CLAP VST3)
if(APPLE)
  list(APPEND _pmo_formats AUV2)
endif()

set(_pmo_standalone standalone "PM Orchestra" "${PMO_CLAP_ID}")

make_clapfirst_plugins(
  TARGET_NAME pm_orchestra
  IMPL_TARGET pmo_shell_impl
  OUTPUT_NAME "PM Orchestra"
  ENTRY_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/pmo_clap_entry.cpp
  BUNDLE_IDENTIFIER "org.pmorchestra.pm-orchestra"
  BUNDLE_VERSION ${PROJECT_VERSION}
  COPY_AFTER_BUILD FALSE
  PLUGIN_FORMATS ${_pmo_formats}
  ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/pm_orchestra_assets
  AUV2_MANUFACTURER_NAME "${PMO_AU_MANUFACTURER_NAME}"
  AUV2_MANUFACTURER_CODE "${PMO_AU_MANUFACTURER_CODE}"
  AUV2_SUBTYPE_CODE "${PMO_AU_SUBTYPE}"
  AUV2_INSTRUMENT_TYPE "${PMO_AU_TYPE}"
  STANDALONE_CONFIGURATIONS ${_pmo_standalone}
)

foreach(_pmo_target pm_orchestra_clap pm_orchestra_vst3 pm_orchestra_auv2 pm_orchestra_standalone)
  if(TARGET ${_pmo_target})
    pmo_link_modules(${_pmo_target})
  endif()
endforeach()

if(APPLE)
  foreach(_fmt clap vst3)
    if(TARGET pm_orchestra_${_fmt})
      add_custom_command(TARGET pm_orchestra_${_fmt} POST_BUILD
        COMMAND codesign --force --deep -s - "$<TARGET_BUNDLE_DIR:pm_orchestra_${_fmt}>"
        VERBATIM)
    endif()
  endforeach()
  if(TARGET pm_orchestra_auv2)
    add_custom_target(pmo_auv2_bundle ALL
      COMMAND ${CMAKE_COMMAND} -E copy
        "${CMAKE_CURRENT_BINARY_DIR}/pm_orchestra_auv2-build-helper-output/auv2_Info.plist"
        "$<TARGET_BUNDLE_DIR:pm_orchestra_auv2>/Contents/Info.plist"
      COMMAND codesign --force --deep -s - "$<TARGET_BUNDLE_DIR:pm_orchestra_auv2>"
      DEPENDS pm_orchestra_auv2
      VERBATIM)
  endif()
endif()
