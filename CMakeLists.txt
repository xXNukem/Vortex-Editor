cmake_minimum_required(VERSION 3.21)
project(VortexEditor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 3.2 CONFIG REQUIRED)
find_package(PNG 1.6 REQUIRED)
find_package(Vortex CONFIG REQUIRED COMPONENTS CPU Core)
find_package(nlohmann_json 3.12 CONFIG QUIET)
if(NOT nlohmann_json_FOUND)
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    )
    FetchContent_MakeAvailable(nlohmann_json)
endif()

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

add_library(editor_ui STATIC src/ui.cpp src/appearance.cpp src/workspace.cpp src/viewport.cpp
    src/preview.cpp src/materials.cpp src/walls.cpp src/document.cpp src/document_ui.cpp)
target_include_directories(editor_ui PUBLIC src)
target_link_libraries(editor_ui PUBLIC SDL3::SDL3 imgui Vortex::CPU Vortex::Core PRIVATE PNG::PNG nlohmann_json::nlohmann_json)

add_executable(VortexEditor src/main.cpp)
target_link_libraries(VortexEditor PRIVATE editor_ui)

include(CTest)
if(BUILD_TESTING)
    add_executable(EditorTests tests/editor.cpp)
    target_link_libraries(EditorTests PRIVATE editor_ui)
    add_test(NAME EditorUI COMMAND EditorTests)

    add_executable(DocumentTests tests/documents.cpp)
    target_link_libraries(DocumentTests PRIVATE editor_ui)
    add_test(NAME Documents COMMAND DocumentTests)

    add_executable(PreviewTests tests/preview.cpp)
    target_link_libraries(PreviewTests PRIVATE editor_ui)
    add_test(NAME Preview3D COMMAND PreviewTests)

    add_executable(MaterialTests tests/materials.cpp)
    target_link_libraries(MaterialTests PRIVATE editor_ui PNG::PNG)
    add_test(NAME Materials COMMAND MaterialTests)
endif()
