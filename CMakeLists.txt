cmake_minimum_required(VERSION 3.21)
project(VortexEditor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 CONFIG REQUIRED)

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui")
if(NOT EXISTS "${IMGUI_DIR}/imgui.h")
    message(FATAL_ERROR "Dear ImGui submodule missing. Run git submodule update --init")
endif()

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp
)

target_include_directories(imgui PUBLIC
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)
target_link_libraries(imgui PUBLIC SDL3::SDL3)

add_library(editor_ui STATIC src/ui.cpp src/appearance.cpp src/workspace.cpp src/viewport.cpp src/walls.cpp)
target_include_directories(editor_ui PUBLIC src)
target_link_libraries(editor_ui PUBLIC SDL3::SDL3 imgui)

add_executable(VortexEditor src/main.cpp)
target_link_libraries(VortexEditor PRIVATE editor_ui)

include(CTest)
if(BUILD_TESTING)
    add_executable(EditorTests tests/editor.cpp)
    target_link_libraries(EditorTests PRIVATE editor_ui)
    add_test(NAME EditorUI COMMAND EditorTests)
endif()
