#include "document.h"
#include "preview.h"
#include "ui.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/presenter.h>
#endif

#include <cstdio>
#include <filesystem>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr,"Showcase line %d failed: %s (%s)\n",__LINE__,#condition,SDL_GetError()); \
    return 1; \
} } while (false)

static int exercise(const std::filesystem::path& path, SDL_Renderer* renderer, bool gpu) {
    WallEditor editor;
    openDocument(path,editor);
    const auto& level = editor.document();
    CHECK(level.automatic && level.automatic->faces.size() == 16 && level.sprites.size() == 8);
    CHECK(level.materials.size() == 11 && level.spriteResources.size() == 2);
    Preview3D preview;
    preview.syncGeometry(editor);
    CHECK(preview.place({-222,0,0}));
    CHECK(preview.spaceAt({0,0}).floor == 24);
    CHECK(preview.spaceAt({-60,120}).floor == -24);
    CHECK(preview.spaceAt({0,-100}).ceiling == 54);
    CHECK(preview.spaceAt({110,80}).solid);
    // Walk both staircases, the raised platform and the gallery entry.
    for (int i = 0; i < 46; ++i) preview.navigate(editor,1,0,.1);
    CHECK(preview.camera.x > 200 && preview.eyeZ() == 40);
    for (auto pose : {vortex::CameraPose{-222,0,0}, {0,16,0}, {-44,102,.2}, {213,22,3.14}}) {
        CHECK(preview.place(pose));
        for (auto backend : {Backend::CPU,Backend::GPU,Backend::Automatic,Backend::CPU}) {
            if (!gpu && backend != Backend::CPU) continue;
            preview.selectBackend(backend);
            for (auto width : {427,640}) {
                CHECK(preview.update(editor,renderer,width,320));
                CHECK(preview.usingGpu == (backend != Backend::CPU));
                CHECK(preview.texture && !editor.dirty());
            }
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    CHECK(argc >= 2 && SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* window;
    SDL_Renderer* renderer;
    CHECK(createEditorWindow(&window,&renderer));
    int status = 0;
#ifdef VORTEX_EDITOR_GPU
    if (argc > 2 && !vortex::gpu::presenterDevice(renderer)) status = 77;
    else if (argc > 2) std::printf("GPU %s\n",vortex::gpu::presenterApi(renderer));
#endif
    if (!status) status = exercise(std::filesystem::u8path(argv[1]),renderer,argc > 2);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
