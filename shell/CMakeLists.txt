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

add_library(pmo_shell_impl STATIC
  plugin.cpp
  plugin_audio_ports_process.cpp
  plugin_extensions.cpp
  plugin_live_mcp.cpp
  plugin_notes_midi.cpp
  plugin_params.cpp
  plugin_state.cpp
  plugin_window.cpp
  standalone_audio_midi_host.cpp
)
target_compile_definitions(pmo_shell_impl PRIVATE PMO_VERSION="${PROJECT_VERSION}")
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

if(TARGET pm_orchestra_auv2)
  set(_pmo_au_source "${clap_wrapper_SOURCE_DIR}/src/wrapasauv2.cpp")
  set(_pmo_au_patched "${CMAKE_CURRENT_BINARY_DIR}/clap-wrapper-patched/wrapasauv2.cpp")
  set(_pmo_closes_editor "if (this->_uiIsOpened && !auv2shared_mm_is_main_thread())")
  set(_pmo_opens_editor "_plugin->_ext._gui->create(_plugin->_plugin, CLAP_WINDOW_API_COCOA, false)")
  set(_pmo_tells_dirty "    // reads it gets the same answer as before.\n    PropertyChanged(kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0);")
  set(_pmo_tells_values "    for (auto id : ids)\n    {\n      AudioUnitEvent myEvent;\n      myEvent.mEventType = kAudioUnitEvent_ParameterValueChange;")
  set(_pmo_loads_state "  NewCustomPresetSet(AUPreset{-1, hasName")
  set(_pmo_shares_mutex "  SetMutex(_mainThreadMutex.get());")
  set(_pmo_first_include "#include \"generated_entrypoints.hxx\"")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_pmo_au_source}")
  file(READ "${_pmo_au_source}" _pmo_au_code)
  get_target_property(_pmo_au_sources pm_orchestra_auv2 SOURCES)
  foreach(_pmo_line "${_pmo_closes_editor}" "${_pmo_opens_editor}" "${_pmo_tells_dirty}"
          "${_pmo_tells_values}" "${_pmo_loads_state}" "${_pmo_shares_mutex}" "${_pmo_first_include}")
    string(FIND "${_pmo_au_code}" "${_pmo_line}" _pmo_first)
    string(FIND "${_pmo_au_code}" "${_pmo_line}" _pmo_last REVERSE)
    if(_pmo_first EQUAL -1 OR NOT _pmo_first EQUAL _pmo_last OR NOT _pmo_au_source IN_LIST _pmo_au_sources)
      message(FATAL_ERROR "clap-wrapper changed '${_pmo_line}'; review the editor patch in shell/CMakeLists.txt")
    endif()
  endforeach()
  string(REPLACE "${_pmo_closes_editor}" "if (this->_uiIsOpened)" _pmo_au_code "${_pmo_au_code}")
  string(REPLACE "${_pmo_opens_editor}" "pmo_share_host_lock(_plugin->_plugin, *_mainThreadMutex);\n          ${_pmo_opens_editor}"
    _pmo_au_code "${_pmo_au_code}")
  string(REPLACE "${_pmo_tells_dirty}" "${_pmo_tells_dirty}\n    pmo_add_host_undo_point(GetComponentInstance());"
    _pmo_au_code "${_pmo_au_code}")
  string(REPLACE "${_pmo_tells_values}" "    if (pmo_host_knows_the_values()) ids.clear();\n${_pmo_tells_values}"
    _pmo_au_code "${_pmo_au_code}")
  string(REPLACE "${_pmo_loads_state}" "  const PmoHostLoadsState pmoHostLoadsState;\n${_pmo_loads_state}"
    _pmo_au_code "${_pmo_au_code}")
  string(REPLACE "${_pmo_shares_mutex}" "  _mainThreadMutex = std::make_shared<PmoInstanceMutex>(_plugin->_plugin);\n${_pmo_shares_mutex}"
    _pmo_au_code "${_pmo_au_code}")
  string(REPLACE "${_pmo_first_include}" "#include \"au_host_undo.h\"\n#include \"au_unlocked_latency.h\"\n${_pmo_first_include}" _pmo_au_code "${_pmo_au_code}")
  target_include_directories(pm_orchestra_auv2 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  file(CONFIGURE OUTPUT "${_pmo_au_patched}" CONTENT "${_pmo_au_code}" @ONLY)
  list(REMOVE_ITEM _pmo_au_sources "${_pmo_au_source}")
  set_target_properties(pm_orchestra_auv2 PROPERTIES SOURCES "${_pmo_au_sources};${_pmo_au_patched};${CMAKE_CURRENT_SOURCE_DIR}/au_host_undo.mm")
endif()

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
