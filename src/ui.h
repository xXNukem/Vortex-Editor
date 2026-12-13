#pragma once

struct SDL_Window;
struct SDL_Renderer;
struct Workspace;

bool createEditorWindow(SDL_Window** window, SDL_Renderer** renderer);
void pollEvents(SDL_Window* window, Workspace& workspace);

// The workspace and ini path must remain valid until shutdownUI().
bool initUI(SDL_Window* window, SDL_Renderer* renderer, Workspace& workspace, const char* iniPath);
void beginFrame(SDL_Window* window, const Workspace& workspace);
void renderFrame(SDL_Renderer* renderer);
void shutdownUI(Workspace& workspace);
