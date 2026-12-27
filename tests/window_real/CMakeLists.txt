# SPDX-License-Identifier: GPL-3.0-or-later
if(NOT APPLE OR NOT TARGET pm_orchestra_auv2)
  return()
endif()

enable_language(OBJCXX)
find_library(PMO_WR_COCOA Cocoa REQUIRED)
find_library(PMO_WR_OPENGL OpenGL REQUIRED)
find_library(PMO_WR_AUDIO AudioToolbox REQUIRED)

add_executable(test_window_real
  main.mm cases.mm rig.mm aim.mm mac_window.mm clap_host.mm vst3_host.mm au_host.mm
  ${VST3_SDK_ROOT}/pluginterfaces/base/coreiids.cpp
  ${VST3_SDK_ROOT}/pluginterfaces/base/funknown.cpp
  ${VST3_SDK_ROOT}/public.sdk/source/vst/vstinitiids.cpp
  ${CMAKE_SOURCE_DIR}/tests/support/settings_isolation.cpp)
target_compile_features(test_window_real PRIVATE cxx_std_20)
target_compile_options(test_window_real PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
target_compile_definitions(test_window_real PRIVATE
  RELEASE=1 GL_SILENCE_DEPRECATION
  PMO_WINDOW_ASSETS="${CMAKE_BINARY_DIR}/pm_orchestra_assets"
  PMO_GALLERY_DIR="${CMAKE_SOURCE_DIR}/gallery"
  PMO_WINDOW_OUT="${CMAKE_CURRENT_BINARY_DIR}/pictures")
target_include_directories(test_window_real PRIVATE ${CMAKE_SOURCE_DIR}/shell/gui ${CMAKE_SOURCE_DIR}/tests/support)
target_include_directories(test_window_real SYSTEM PRIVATE ${VST3_SDK_ROOT})
target_link_libraries(test_window_real PRIVATE
  clap clap-wrapper-extensions doctest::doctest nlohmann_json::nlohmann_json pmo_stb_image_write
  ${PMO_WR_COCOA} ${PMO_WR_OPENGL} ${PMO_WR_AUDIO})
add_dependencies(test_window_real pm_orchestra_clap pm_orchestra_vst3 pmo_auv2_bundle pm_orchestra_standalone)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/pictures)

foreach(_format clap clap_no_timer standalone vst3 vst3_inactive auv2)
  foreach(_group size keys pointer windows files)
    add_test(NAME window_real_${_format}_${_group}
      COMMAND test_window_real --format=${_format} --test-suite=${_group})
    set_tests_properties(window_real_${_format}_${_group} PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE LABELS window_real)
  endforeach()
endforeach()
