#include "document_ui.h"
#include "document.h"
#include "game.h"
#include "viewport.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <chrono>
#include <memory>
#include <stdexcept>
#include <utility>

namespace fs = std::filesystem;

namespace {
// SDL can call this on another thread. Only the promise crosses the boundary.
void SDLCALL chosen(void* data, const char* const* files, int) {
    std::unique_ptr<std::promise<std::string>> result(static_cast<std::promise<std::string>*>(data));
    try {
        if (!files) throw std::runtime_error(std::string("File dialog failed. ") + SDL_GetError());
        result->set_value(files[0] ? files[0] : "");
    } catch (...) {
        result->set_exception(std::current_exception());
    }
}

std::future<std::string> showDialog(SDL_Window* window, FileStage stage, bool sprite) {
    static constexpr SDL_DialogFileFilter filter{"Vortex Editor Level", "velevel"};
    static constexpr SDL_DialogFileFilter png{"Sprite", "png"};
    static constexpr SDL_DialogFileFilter images{"Material texture", "png;bmp"};
    auto result = std::make_unique<std::promise<std::string>>();
    auto future = result->get_future();
    if (stage != FileStage::SavingAs)
        SDL_ShowOpenFileDialog(chosen, result.release(), window,
                               stage == FileStage::Importing ? (sprite ? &png : &images) : &filter, 1, nullptr, false);
    else
        SDL_ShowSaveFileDialog(chosen, result.release(), window, &filter, 1, "Untitled.velevel");
    return future;
}
} // namespace

void DocumentUI::importSprite(std::optional<std::uint16_t> replace) {
    if (stage_ != FileStage::Idle) return;
    sprite_ = true;
    replace_ = replace;
    stage_ = FileStage::Importing;
}

void DocumentUI::importTexture(std::optional<std::uint16_t> replace) {
    if (stage_ != FileStage::Idle) return;
    sprite_ = false;
    replace_ = replace;
    stage_ = FileStage::Importing;
}

void DocumentUI::request(FileAction action, WallTools& tools) {
    if (stage_ != FileStage::Idle || action == FileAction::None) return;
    // An OS close request may arrive during a valid Inspector edit or drag.
    if (tools.drag != WallTools::Part::None) tools.cancel();
    else tools.editor.commit();
    if (action == FileAction::Migrate) {
        try {
            migration_ = std::make_shared<LevelDocument>(migrateDocument(tools.editor.document()));
            stage_ = FileStage::Migration;
        } catch (const std::exception& e) { fail(e.what()); }
        return;
    }
    if (action == FileAction::Save || action == FileAction::SaveAs) {
        save(action == FileAction::Save ? path_ : fs::path{}, tools);
        return;
    }
    pending_ = action;
    if (tools.editor.dirty()) stage_ = FileStage::Confirm;
    else proceed(tools);
}

void DocumentUI::proceed(WallTools& tools) {
    stage_ = FileStage::Idle;
    switch (std::exchange(pending_, FileAction::None)) {
    case FileAction::New:
        tools.cancel();
        tools.editor.startAutomatic();
        tools.setTool(WallTools::Tool::Wall);
        path_.clear();
        break;
    case FileAction::Game: stage_ = FileStage::Game; break;
    case FileAction::Open: stage_ = FileStage::Opening; break;
    case FileAction::Exit: stage_ = FileStage::Exit; break;
    default: break;
    }
}

void DocumentUI::respond(FileChoice choice, WallTools& tools) {
    if (choice == FileChoice::Cancel) {
        migration_.reset();
        pending_ = FileAction::None;
        stage_ = FileStage::Idle;
    } else if (stage_ == FileStage::Migration) {
        if (choice == FileChoice::Save) stage_ = FileStage::SavingAs;
    } else if (stage_ == FileStage::Confirm) {
        if (choice == FileChoice::Save) save(path_, tools);
        else proceed(tools);
    } else if ((stage_ == FileStage::Overwrite || stage_ == FileStage::Upgrade) && choice == FileChoice::Save) {
        save(std::move(overwrite_), tools);
    }
}

void DocumentUI::fail(std::string message) {
    pending_ = FileAction::None;
    migration_.reset();
    error_ = std::move(message);
    stage_ = FileStage::Error;
}

void DocumentUI::save(fs::path path, WallTools& tools) {
    if (path.empty()) {
        stage_ = FileStage::SavingAs;
        return;
    }
    try {
        const auto& level = tools.editor.document();
        if (!level.automatic && contentVersion(level) != level.legacyVersion && stage_ != FileStage::Upgrade) {
            overwrite_ = std::move(path);
            stage_ = FileStage::Upgrade;
            return;
        }
        saveDocument(path, tools.editor);
    } catch (const std::exception& e) {
        fail(std::string("Save failed. ") + e.what());
        return;
    }
    path_ = std::move(path);
    tools.editor.markSaved(contentVersion(tools.editor.document()));
    proceed(tools);
}

void DocumentUI::fileChosen(fs::path path, WallTools& tools) {
    if (path.empty()) return respond(FileChoice::Cancel, tools);
    try {
        if (stage_ == FileStage::Importing) {
            if (sprite_) tools.editor.importSprite(path, replace_);
            else tools.editor.importTexture(path, replace_);
            stage_ = FileStage::Idle;
        } else if (stage_ == FileStage::Opening) {
            openDocument(path, tools.editor);
            tools.setTool(WallTools::Tool::Select);
            tools.cancel();
            path_ = std::move(path);
            stage_ = FileStage::Idle;
        } else if (stage_ == FileStage::SavingAs) {
            // Adding a suffix can change the target after SDL's overwrite check.
            if (!path.has_extension()) {
                path += ".velevel";
                if (!migration_ && fs::exists(path)) {
                    overwrite_ = std::move(path);
                    stage_ = FileStage::Overwrite;
                    return;
                }
            }
            if (SDL_strcasecmp(path.extension().u8string().c_str(), ".velevel") != 0)
                return fail("Please save with the .velevel extension.");
            if (migration_) {
                writeMigrationCopy(path, *migration_);
                tools.editor.reset(*migration_);
                migration_.reset();
                tools.cancel();
                tools.setTool(WallTools::Tool::Select);
                path_ = std::move(path);
                stage_ = FileStage::Idle;
            } else save(std::move(path), tools);
        }
    } catch (const std::exception& e) {
        fail(std::string(stage_ == FileStage::Importing ? "Import failed. " :
                         stage_ == FileStage::Opening ? "Open failed. " : "Save failed. ") + e.what());
    }
}

void DocumentUI::draw(SDL_Window* window, WallTools& tools) {
    const auto& game = tools.editor.document().game;
    const auto name = path_.empty() ? (game ? game->source.name + " (copy)" : std::string("Untitled"))
                                    : path_.filename().u8string();
    const auto title = name + (tools.editor.dirty() ? " *" : "") + " - Vortex Editor";
    if (title != title_ && SDL_SetWindowTitle(window, title.c_str())) title_ = title;

    if (stage_ == FileStage::Idle || stage_ == FileStage::Exit) return;

    if (stage_ == FileStage::Game) return drawBrowser(window,tools);
    constexpr char popup[] = "Vortex Editor###Document";
    if (!ImGui::IsPopupOpen(popup)) ImGui::OpenPopup(popup);
    if (!ImGui::BeginPopupModal(popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * 26);
    if (stage_ == FileStage::Opening || stage_ == FileStage::Importing || stage_ == FileStage::SavingAs) {
        ImGui::TextUnformatted("Waiting for the file dialog...");
        try {
            if (!dialog_.valid()) dialog_ = showDialog(window, stage_, sprite_);
            if (dialog_.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                fileChosen(fs::u8path(dialog_.get()), tools);
        } catch (const std::exception& e) {
            fail(e.what());
        }
    } else {
        const bool error = stage_ == FileStage::Error;
        const bool confirm = stage_ == FileStage::Confirm;
        const bool migrate = stage_ == FileStage::Migration;
        const bool upgrade = stage_ == FileStage::Upgrade;
        if (error) ImGui::TextUnformatted(error_.c_str());
        else if (migrate) {
            const auto& level = tools.editor.document();
            ImGui::TextWrapped("Create and open a new v%u copy of %s?", saveVersion(*migration_),name.c_str());
            ImGui::Text("%zu walls and %zu contours become %zu edges and %zu bounded faces.",
                        level.walls.size(), level.regions.size(), migration_->automatic->network->edges.size(),
                        migration_->automatic->faces.size());
            ImGui::TextWrapped("Closed loops gain surfaces. Existing contours supply finishes and may split walls. "
                               "The exterior loses global planes. The original stays unchanged.");
        } else if (upgrade) ImGui::TextWrapped("These edits require v5 content. Save the historical geometry in a v%u file?",
                                             saveVersion(tools.editor.document()));
        else if (confirm) ImGui::Text("Save changes to %s?", name.c_str());
        else ImGui::Text("Replace %s?", overwrite_.filename().u8string().c_str());
        ImGui::Spacing();
        if (!error) {
            if (ImGui::Button(migrate ? "Choose new file..." : upgrade ? "Save changes" : confirm ? "Save" : "Replace")) respond(FileChoice::Save, tools);
            ImGui::SameLine();
            if (confirm) {
                if (ImGui::Button("Don't Save")) respond(FileChoice::Discard, tools);
                ImGui::SameLine();
            }
        }
        if (ImGui::Button(error ? "OK" : "Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
            respond(FileChoice::Cancel, tools);
        ImGui::SetItemDefaultFocus();
    }
    ImGui::PopTextWrapPos();
    if (stage_ == FileStage::Idle || stage_ == FileStage::Exit || stage_ == FileStage::Game) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

std::future<std::string> browseGamePath(SDL_Window* window, bool directory) {
    auto result = std::make_unique<std::promise<std::string>>();
    auto future = result->get_future();
    if (directory) SDL_ShowOpenFolderDialog(chosen,result.release(),window,nullptr,false);
    else SDL_ShowOpenFileDialog(chosen,result.release(),window,nullptr,0,nullptr,false);
    return future;
}
