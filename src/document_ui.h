#pragma once

#include <filesystem>
#include <future>
#include <string>

struct SDL_Window;
struct WallTools;

enum class FileAction { None, New, Open, Save, SaveAs, Exit };
enum class FileStage { Idle, Confirm, Opening, SavingAs, Overwrite, Error, Exit };
enum class FileChoice { Save, Discard, Cancel };

class DocumentUI {
public:
    FileStage stage() const { return stage_; }
    const auto& path() const { return path_; }
    void request(FileAction action, WallTools& tools);
    void respond(FileChoice choice, WallTools& tools);
    void fileChosen(std::filesystem::path path, WallTools& tools);
    void draw(SDL_Window* window, WallTools& tools);

private:
    void proceed(WallTools& tools);
    void save(std::filesystem::path path, WallTools& tools);
    void fail(std::string message);

    std::filesystem::path path_, overwrite_;
    FileAction pending_ = FileAction::None;
    FileStage stage_ = FileStage::Idle;
    std::string error_, title_;
    std::future<std::string> dialog_;
};
