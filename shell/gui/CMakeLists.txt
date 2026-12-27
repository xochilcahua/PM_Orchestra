set(PMO_PUGL_PREFIX "PMO_pmorchestra_")

add_library(pmo_pugl STATIC
  ${PROJECT_SOURCE_DIR}/third_party/pugl/src/common.c
  ${PROJECT_SOURCE_DIR}/third_party/pugl/src/internal.c)
target_include_directories(pmo_pugl PUBLIC ${PROJECT_SOURCE_DIR}/third_party/pugl/include)
target_compile_definitions(pmo_pugl PRIVATE
  PUGL_STATIC
  PUGL_API=
  GL_SILENCE_DEPRECATION
  PuglWrapperView=${PMO_PUGL_PREFIX}PuglWrapperView
  PuglWindow=${PMO_PUGL_PREFIX}PuglWindow
  PuglOpenGLView=${PMO_PUGL_PREFIX}PuglOpenGLView
  PuglApplicationDelegate=${PMO_PUGL_PREFIX}PuglApplicationDelegate
  PuglWindowDelegate=${PMO_PUGL_PREFIX}PuglWindowDelegate)
target_compile_options(pmo_pugl PRIVATE -fvisibility=hidden)
if(APPLE)
  target_sources(pmo_pugl PRIVATE
    ${PROJECT_SOURCE_DIR}/third_party/pugl/src/mac.m
    ${PROJECT_SOURCE_DIR}/third_party/pugl/src/mac_gl.m)
  find_library(PMO_FRAMEWORK_COCOA Cocoa REQUIRED)
  find_library(PMO_FRAMEWORK_OPENGL OpenGL REQUIRED)
  find_library(PMO_FRAMEWORK_COREVIDEO CoreVideo REQUIRED)
  target_link_libraries(pmo_pugl PUBLIC ${PMO_FRAMEWORK_COCOA} ${PMO_FRAMEWORK_OPENGL} ${PMO_FRAMEWORK_COREVIDEO})
elseif(WIN32)
  target_sources(pmo_pugl PRIVATE
    ${PROJECT_SOURCE_DIR}/third_party/pugl/src/win.c
    ${PROJECT_SOURCE_DIR}/third_party/pugl/src/win_gl.c)
  target_link_libraries(pmo_pugl PUBLIC dwmapi gdi32 shell32 shlwapi user32 opengl32)
else()
  target_sources(pmo_pugl PRIVATE
    ${PROJECT_SOURCE_DIR}/third_party/pugl/src/x11.c
    ${PROJECT_SOURCE_DIR}/third_party/pugl/src/x11_gl.c)
  find_package(X11 REQUIRED)
  find_package(OpenGL REQUIRED)
  target_link_libraries(pmo_pugl PUBLIC X11::X11 X11::Xext X11::Xrandr X11::Xcursor OpenGL::GL)
endif()

add_library(pmo_imgui_opengl3 STATIC
  ${PROJECT_SOURCE_DIR}/third_party/imgui/backends/imgui_impl_opengl3.cpp)
target_include_directories(pmo_imgui_opengl3 SYSTEM PUBLIC
  ${PROJECT_SOURCE_DIR}/third_party/imgui/backends
  ${PROJECT_SOURCE_DIR}/third_party/imgui)
target_link_libraries(pmo_imgui_opengl3 PUBLIC pmo_imgui)
target_compile_definitions(pmo_imgui_opengl3 PRIVATE GL_SILENCE_DEPRECATION)
target_compile_options(pmo_imgui_opengl3 PRIVATE
  -ffp-contract=off -fno-fast-math -w -fvisibility=hidden -fvisibility-inlines-hidden)

add_library(pmo_file_panel STATIC)
target_include_directories(pmo_file_panel PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_file_panel PUBLIC pmo_file_write pmo_build_flags)
target_compile_options(pmo_file_panel PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
if(APPLE)
  target_sources(pmo_file_panel PRIVATE file_panel_mac.mm)
  target_compile_options(pmo_file_panel PRIVATE -fobjc-arc)
  find_library(PMO_FRAMEWORK_UTTYPE UniformTypeIdentifiers REQUIRED)
  target_link_libraries(pmo_file_panel PUBLIC ${PMO_FRAMEWORK_COCOA} ${PMO_FRAMEWORK_UTTYPE})
else()
  target_sources(pmo_file_panel PRIVATE file_panel_none.cpp)
endif()

option(PMO_UI_V14_CHROME "Use the UI v14 app chrome in the plugin window" ON)
add_library(pmo_plugin_gui STATIC
  plugin_gui.cpp laptop_keys.cpp window_size.cpp session.cpp pmo_imgui_pugl.cpp pmo_gl_tracker.cpp)
target_include_directories(pmo_plugin_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pmo_plugin_gui PUBLIC
  clap pmo_pugl pmo_imgui_opengl3 pmo_tad pmo_chrome pmo_patchbay pmo_controlbay pmo_modetable_editor pmo_wavetable_picker
  pmo_curve_edit pmo_sequencer_editor pmo_segments_editor pmo_expression_editor pmo_meter pmo_gui_harness pmo_build_flags)
target_link_libraries(pmo_plugin_gui PUBLIC pmo_settings)
if(PMO_UI_V14_CHROME)
  target_sources(pmo_plugin_gui PRIVATE v14_patchbay.cpp)
  target_link_libraries(pmo_plugin_gui PUBLIC pmo_editors pmo_inspector pmo_library pmo_file_panel)
  target_compile_definitions(pmo_plugin_gui PRIVATE PMO_UI_V14_CHROME=1)
endif()
if(APPLE)
  target_sources(pmo_plugin_gui PRIVATE pmo_mac_view.mm)
  target_compile_definitions(pmo_plugin_gui PRIVATE PMO_HOST_VIEW_CLASS=${PMO_PUGL_PREFIX}HostView)
endif()
target_compile_definitions(pmo_plugin_gui PRIVATE PMO_PUGL_CLASS_NAME="PMO_pmorchestra" PUGL_API= GL_SILENCE_DEPRECATION)
target_compile_options(pmo_plugin_gui PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
