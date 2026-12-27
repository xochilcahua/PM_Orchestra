add_library(pmo_imgui STATIC
  ${PROJECT_SOURCE_DIR}/third_party/imgui/imgui.cpp
  ${PROJECT_SOURCE_DIR}/third_party/imgui/imgui_draw.cpp
  ${PROJECT_SOURCE_DIR}/third_party/imgui/imgui_tables.cpp
  ${PROJECT_SOURCE_DIR}/third_party/imgui/imgui_widgets.cpp)
target_include_directories(pmo_imgui SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party/imgui)
target_compile_definitions(pmo_imgui PUBLIC IMGUI_DISABLE_SSE)
target_compile_options(pmo_imgui PRIVATE -ffp-contract=off -fno-fast-math -w -fvisibility=hidden -fvisibility-inlines-hidden)

add_library(pmo_node_editor STATIC
  ${PROJECT_SOURCE_DIR}/third_party/imgui-node-editor/imgui_node_editor.cpp
  ${PROJECT_SOURCE_DIR}/third_party/imgui-node-editor/imgui_node_editor_api.cpp
  ${PROJECT_SOURCE_DIR}/third_party/imgui-node-editor/imgui_canvas.cpp
  ${PROJECT_SOURCE_DIR}/third_party/imgui-node-editor/crude_json.cpp)
target_include_directories(pmo_node_editor SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party/imgui-node-editor)
target_link_libraries(pmo_node_editor PUBLIC pmo_imgui)
target_compile_options(pmo_node_editor PRIVATE -ffp-contract=off -fno-fast-math -w -fvisibility=hidden -fvisibility-inlines-hidden)

add_library(stb_image_write INTERFACE)
target_link_libraries(stb_image_write INTERFACE pmo_stb_image_write)
add_library(stb_image INTERFACE)
target_include_directories(stb_image SYSTEM INTERFACE ${PROJECT_SOURCE_DIR}/third_party/stb_image)

add_library(pmo_gui_harness STATIC
  src/ui.cpp src/rasterizer.cpp src/golden.cpp src/png_io.cpp src/patchbay_canvas.cpp src/stb_image_impl.cpp)
target_include_directories(pmo_gui_harness PUBLIC include)
target_link_libraries(pmo_gui_harness PUBLIC pmo_imgui pmo_build_flags stb_image_write
                      PRIVATE pmo_node_editor stb_image)
target_compile_options(pmo_gui_harness PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
set_source_files_properties(src/stb_image_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")
