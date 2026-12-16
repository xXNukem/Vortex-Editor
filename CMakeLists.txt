cmake_minimum_required(VERSION 3.21)
project(VortexEditor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(VORTEX_EDITOR_GPU "Use the optional Vortex SDL GPU presenter" OFF)
if(VORTEX_EDITOR_GPU)
    find_package(SDL3 3.4 CONFIG REQUIRED)
    find_package(Vortex CONFIG REQUIRED COMPONENTS CPU Core GPU)
else()
    find_package(SDL3 3.2 CONFIG REQUIRED)
    find_package(Vortex CONFIG REQUIRED COMPONENTS CPU Core)
endif()
set(VORTEX_EDITOR_EXPECT_FINGERPRINT "" CACHE STRING "Optional installed Vortex source SHA-256")
if(VORTEX_EDITOR_EXPECT_FINGERPRINT AND NOT Vortex_SOURCE_FINGERPRINT STREQUAL VORTEX_EDITOR_EXPECT_FINGERPRINT)
    message(FATAL_ERROR "Vortex package fingerprint mismatch at ${Vortex_DIR}: ${Vortex_SOURCE_FINGERPRINT}")
endif()
find_package(PNG 1.6 REQUIRED)
message(STATUS "Vortex CPU package ${Vortex_DIR} (${Vortex_SOURCE_FINGERPRINT})")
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
    ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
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

find_package(Vortex CONFIG REQUIRED COMPONENTS Audio AudioSDL)
add_library(editor_ui STATIC src/spatial_scene.cpp src/author_view.cpp src/author_overlay.cpp src/spatial_edit.cpp src/spatial_region.cpp src/play.cpp src/trial.cpp src/door_ui.cpp src/door_preview.cpp src/doors.cpp src/grid.cpp src/grid_document.cpp src/snapping.cpp src/grid_ui.cpp
    src/game.cpp src/game_drawing.cpp src/game_document.cpp src/game_ui.cpp src/ui.cpp src/appearance.cpp src/workspace.cpp src/viewport.cpp src/navigation.cpp src/picking.cpp
    src/preview.cpp src/elevations.cpp src/preview_navigation.cpp src/materials.cpp src/walls.cpp src/authoring.cpp src/finishes.cpp src/region_inspector.cpp src/regions.cpp src/document.cpp src/document_ui.cpp)
target_include_directories(editor_ui PUBLIC src)
target_link_libraries(editor_ui PUBLIC SDL3::SDL3 imgui Vortex::CPU Vortex::Core Vortex::AudioSDL PRIVATE PNG::PNG nlohmann_json::nlohmann_json)

if(VORTEX_EDITOR_GPU)
    target_compile_definitions(editor_ui PUBLIC VORTEX_EDITOR_GPU)
    target_link_libraries(editor_ui PUBLIC Vortex::GPU)
endif()

set(VORTEX_EDITOR_PROVIDER_CONFIG "" CACHE STRING "Trusted external CMake level provider bindings")
if(VORTEX_EDITOR_PROVIDER_CONFIG)
    find_package(Vortex CONFIG REQUIRED COMPONENTS Core CPU Audio)
    foreach(binding IN LISTS VORTEX_EDITOR_PROVIDER_CONFIG)
        include("${binding}")
    endforeach()
    vortex_bind_level_providers(editor_ui ${VORTEX_LEVEL_PROVIDERS})
    target_compile_definitions(editor_ui PRIVATE VORTEX_EDITOR_PROVIDERS)
endif()

add_executable(VortexEditor src/main.cpp)
target_link_libraries(VortexEditor PRIVATE editor_ui)

include(CTest)
if(BUILD_TESTING)
    add_executable(GamePreviewTests tests/game_preview.cpp)
    target_link_libraries(GamePreviewTests PRIVATE editor_ui)
    add_executable(TrialTests tests/trial.cpp)
    target_link_libraries(TrialTests PRIVATE editor_ui)
    add_executable(GameTests tests/game.cpp)
    target_link_libraries(GameTests PRIVATE editor_ui)
    add_test(NAME GameImport COMMAND GameTests)

    add_executable(GridTests tests/grid.cpp)
    target_link_libraries(GridTests PRIVATE editor_ui nlohmann_json::nlohmann_json)
    add_test(NAME GridPrecision COMMAND GridTests)

    add_executable(EditorTests tests/editor.cpp)
    target_link_libraries(EditorTests PRIVATE editor_ui)
    add_test(NAME EditorUI COMMAND EditorTests)

    add_executable(DocumentTests tests/documents.cpp)
    target_link_libraries(DocumentTests PRIVATE editor_ui nlohmann_json::nlohmann_json)
    add_test(NAME Documents COMMAND DocumentTests)

    add_executable(PreviewTests tests/preview.cpp)
    target_link_libraries(PreviewTests PRIVATE editor_ui)
    add_test(NAME Preview3D COMMAND PreviewTests)
    if(VORTEX_EDITOR_GPU)
        add_test(NAME PreviewGPU COMMAND PreviewTests --gpu)
        set_tests_properties(PreviewGPU PROPERTIES SKIP_RETURN_CODE 77)
    endif()

    set(doors_example "${CMAKE_CURRENT_SOURCE_DIR}/examples/VE-018/DoorShowcase.velevel")
    add_executable(DoorTests tests/doors.cpp)
    target_link_libraries(DoorTests PRIVATE editor_ui)
    add_test(NAME DoorEditing COMMAND DoorTests "${doors_example}")
    set_tests_properties(DoorEditing PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")

    set(author_example "${CMAKE_CURRENT_SOURCE_DIR}/examples/VE-019/AuthoringShowcase.velevel")
    add_executable(AuthorTests tests/author_view.cpp)
    target_link_libraries(AuthorTests PRIVATE editor_ui)
    add_test(NAME AuthorCPU COMMAND AuthorTests "${author_example}")
    if(VORTEX_EDITOR_GPU)
        add_test(NAME AuthorGPU COMMAND AuthorTests "${author_example}" --gpu)
    endif()
    add_executable(DoorPreviewTests tests/door_preview.cpp)
    target_link_libraries(DoorPreviewTests PRIVATE editor_ui)
    add_test(NAME DoorCPU COMMAND DoorPreviewTests "${doors_example}")
    if(VORTEX_EDITOR_GPU)
        add_test(NAME DoorGPU COMMAND DoorPreviewTests "${doors_example}" --gpu)
    endif()

    set(showcase "${CMAKE_CURRENT_SOURCE_DIR}/examples/VE-016/VerticalShowcase.velevel")
    add_executable(ShowcaseTests tests/showcase.cpp)
    target_link_libraries(ShowcaseTests PRIVATE editor_ui)
    add_test(NAME ShowcaseCPU COMMAND ShowcaseTests "${showcase}")
    if(VORTEX_EDITOR_GPU)
        add_test(NAME ShowcaseGPU COMMAND ShowcaseTests "${showcase}" --gpu)
        set_tests_properties(ShowcaseGPU PROPERTIES SKIP_RETURN_CODE 77)
    endif()

    add_executable(MaterialTests tests/materials.cpp)
    target_link_libraries(MaterialTests PRIVATE editor_ui PNG::PNG)
    add_test(NAME Materials COMMAND MaterialTests)

    add_executable(SpriteTests tests/sprites.cpp)
    target_link_libraries(SpriteTests PRIVATE editor_ui PNG::PNG nlohmann_json::nlohmann_json)
    add_test(NAME Sprites COMMAND SpriteTests)

    add_executable(RegionTests tests/regions.cpp tests/authoring.cpp)
    target_link_libraries(RegionTests PRIVATE editor_ui PNG::PNG nlohmann_json::nlohmann_json)
    add_test(NAME Regions COMMAND RegionTests)
endif()
