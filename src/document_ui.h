#pragma once

#include <cstdint>
#include <filesystem>
#include <future>
#include <optional>
#include <map>
#include <memory>
#include <string>

struct SDL_Window;
struct WallTools;
struct LevelDocument;
struct GameBrowser;

enum class FileAction { None, New, Open, Game, Save, SaveAs, Migrate, Exit };
enum class FileStage { Idle, Confirm, Game, Opening, Importing, SavingAs, Overwrite, Migration, Upgrade, Error, Exit };
enum class FileChoice { Save, Discard, Cancel };

class DocumentUI {
public:
    FileStage stage() const { return stage_; }
    const auto& path() const { return path_; }
    void importSprite(std::optional<std::uint16_t> replace = {});
    void importTexture(std::optional<std::uint16_t> replace = {});
    std::map<std::string,std::string> gamePaths;
    void openGame(const std::string& provider, const std::string& path, std::size_t index, WallTools&);
    void request(FileAction action, WallTools& tools);
    void respond(FileChoice choice, WallTools& tools);
    void fileChosen(std::filesystem::path path, WallTools& tools);
    void draw(SDL_Window* window, WallTools& tools);

private:
    std::shared_ptr<GameBrowser> browser_;
    void drawBrowser(SDL_Window*, WallTools&);
    void acceptGame(LevelDocument, WallTools&);
    void proceed(WallTools& tools);
    void save(std::filesystem::path path, WallTools& tools);
    void fail(std::string message);

    std::shared_ptr<const LevelDocument> migration_;
    bool sprite_ = false;
    std::optional<std::uint16_t> replace_;
    std::filesystem::path path_, overwrite_;
    FileAction pending_ = FileAction::None;
    FileStage stage_ = FileStage::Idle;
    std::string error_, title_;
    std::future<std::string> dialog_;
};
