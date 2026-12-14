#include "document_ui.h"
#include "document.h"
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

std::future<std::string> showDialog(SDL_Window* window, FileStage stage) {
    static constexpr SDL_DialogFileFilter filter{"Vortex Editor Level", "velevel"};
    static constexpr SDL_DialogFileFilter images{"Material texture", "png;bmp"};
    auto result = std::make_unique<std::promise<std::string>>();
    auto future = result->get_future();
    if (stage != FileStage::SavingAs)
        SDL_ShowOpenFileDialog(chosen, result.release(), window,
                               stage == FileStage::Importing ? &images : &filter, 1, nullptr, false);
    else
        SDL_ShowSaveFileDialog(chosen, result.release(), window, &filter, 1, "Untitled.velevel");
    return future;
}
} // namespace

void DocumentUI::importTexture(std::optional<std::uint16_t> replace) {
    if (stage_ != FileStage::Idle) return;
    replace_ = replace;
    stage_ = FileStage::Importing;
}

void DocumentUI::request(FileAction action, WallTools& tools) {
    if (stage_ != FileStage::Idle || action == FileAction::None) return;
    // An OS close request may arrive during a valid Inspector edit or drag.
    tools.editor.commit();
    tools.drag = WallTools::Part::None;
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
        tools.editor.reset();
        path_.clear();
        break;
    case FileAction::Open: stage_ = FileStage::Opening; break;
    case FileAction::Exit: stage_ = FileStage::Exit; break;
    default: break;
    }
}

void DocumentUI::respond(FileChoice choice, WallTools& tools) {
    if (choice == FileChoice::Cancel) {
        pending_ = FileAction::None;
        stage_ = FileStage::Idle;
    } else if (stage_ == FileStage::Confirm) {
        if (choice == FileChoice::Save) save(path_, tools);
        else proceed(tools);
    } else if (stage_ == FileStage::Overwrite && choice == FileChoice::Save) {
        save(std::move(overwrite_), tools);
    }
}

void DocumentUI::fail(std::string message) {
    pending_ = FileAction::None;
    error_ = std::move(message);
    stage_ = FileStage::Error;
}

void DocumentUI::save(fs::path path, WallTools& tools) {
    if (path.empty()) {
        stage_ = FileStage::SavingAs;
        return;
    }
    try {
        writeDocument(path, tools.editor.document());
    } catch (const std::exception& e) {
        fail(std::string("Save failed. ") + e.what());
        return;
    }
    path_ = std::move(path);
    tools.editor.markSaved();
    proceed(tools);
}

void DocumentUI::fileChosen(fs::path path, WallTools& tools) {
    if (path.empty()) return respond(FileChoice::Cancel, tools);
    try {
        if (stage_ == FileStage::Importing) {
            tools.editor.importTexture(path, replace_);
            stage_ = FileStage::Idle;
        } else if (stage_ == FileStage::Opening) {
            auto level = readDocument(path);
            tools.cancel();
            tools.editor.reset(std::move(level));
            path_ = std::move(path);
            stage_ = FileStage::Idle;
        } else if (stage_ == FileStage::SavingAs) {
            // Adding a suffix can change the target after SDL's overwrite check.
            if (!path.has_extension()) {
                path += ".velevel";
                if (fs::exists(path)) {
                    overwrite_ = std::move(path);
                    stage_ = FileStage::Overwrite;
                    return;
                }
            }
            if (SDL_strcasecmp(path.extension().u8string().c_str(), ".velevel") != 0)
                return fail("Please save with the .velevel extension.");
            save(std::move(path), tools);
        }
    } catch (const std::exception& e) {
        fail(std::string(stage_ == FileStage::Importing ? "Import failed. " :
                         stage_ == FileStage::Opening ? "Open failed. " : "Save failed. ") + e.what());
    }
}

void DocumentUI::draw(SDL_Window* window, WallTools& tools) {
    const std::string name = path_.empty() ? "Untitled" : path_.filename().u8string();
    const auto title = name + (tools.editor.dirty() ? " *" : "") + " - Vortex Editor";
    if (title != title_ && SDL_SetWindowTitle(window, title.c_str())) title_ = title;

    if (stage_ == FileStage::Idle || stage_ == FileStage::Exit) return;

    constexpr char popup[] = "Vortex Editor###Document";
    if (!ImGui::IsPopupOpen(popup)) ImGui::OpenPopup(popup);
    if (!ImGui::BeginPopupModal(popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * 26);
    if (stage_ == FileStage::Opening || stage_ == FileStage::Importing || stage_ == FileStage::SavingAs) {
        ImGui::TextUnformatted("Waiting for the file dialog...");
        try {
            if (!dialog_.valid()) dialog_ = showDialog(window, stage_);
            if (dialog_.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                fileChosen(fs::u8path(dialog_.get()), tools);
        } catch (const std::exception& e) {
            fail(e.what());
        }
    } else {
        const bool error = stage_ == FileStage::Error;
        const bool confirm = stage_ == FileStage::Confirm;
        if (error) ImGui::TextUnformatted(error_.c_str());
        else if (confirm) ImGui::Text("Save changes to %s?", name.c_str());
        else ImGui::Text("Replace %s?", overwrite_.filename().u8string().c_str());
        ImGui::Spacing();
        if (!error) {
            if (ImGui::Button(confirm ? "Save" : "Replace")) respond(FileChoice::Save, tools);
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
    if (stage_ == FileStage::Idle || stage_ == FileStage::Exit) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
