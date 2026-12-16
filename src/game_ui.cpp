#include "game_ui.h"
#include "document_ui.h"
#include "game.h"
#include "viewport.h"

#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <chrono>
#include <stdexcept>

std::future<std::string> browseGamePath(SDL_Window*, bool directory);

namespace {
struct Catalog {
    std::vector<std::string> names;
    LevelDocument selected;
    std::string error;
};

void miniature(const LevelDocument& doc, ImVec2 size) {
    const auto& net = *doc.automatic->network;
    auto* list = ImGui::GetWindowDrawList();
    const auto p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    list->AddRectFilled(p,{p.x+size.x,p.y+size.y},IM_COL32(18,24,33,255),5);
    Viewport2D view;
    view.setCanvas({p.x+size.x*.5,p.y+size.y*.5},1);
    view.fit(doc,size.x,size.y);
    for (const auto& e : net.edges) {
        const auto a = view.worldToScreen(net.vertices.at(e.a));
        const auto b = view.worldToScreen(net.vertices.at(e.b));
        const auto panel = doc.automatic->vertical->panels.find(e.id);
        list->AddLine({float(a.x),float(a.y)},{float(b.x),float(b.y)},
            panel != doc.automatic->vertical->panels.end() ? IM_COL32(179,210,226,240) : IM_COL32(71,133,187,115));
    }
    const auto start = doc.game->source.presentation.start;
    if (start != vortex::world::none) {
        const auto at = view.worldToScreen(doc.sprites.at(start+1).position);
        list->AddCircleFilled({float(at.x),float(at.y)},4,IM_COL32(104,244,179,255));
    }
}
}

struct GameBrowser {
    std::size_t provider{}, index{};
    std::string filter, error;
    std::future<Catalog> loading;
    Catalog catalog;
    std::string path;

    void load(bool enumerate) {
        const auto key = std::string(gameProviders().at(provider).name);
        if (enumerate) {
            index = 0;
            catalog = {};
        }
        error.clear();
        catalog.selected = {};
        // Each job owns a serial provider, including construction and destruction.
        loading = std::async(std::launch::async,[key,location=path,ordinal=index,enumerate] {
            auto source = openGameSource(key,std::filesystem::u8path(location));
            Catalog result;
            if (enumerate)
                for (std::size_t i = 0; i < source->count(); ++i)
                    result.names.push_back(std::to_string(i+1) + "   " + source->title(i));
            try {
                if (ordinal >= source->count()) throw std::runtime_error("No level available.");
                result.selected = importGameLevel(key,ordinal,source->read(ordinal));
            } catch (const std::exception& e) { result.error = e.what(); }
            return result;
        });
    }
};

void DocumentUI::acceptGame(LevelDocument doc, WallTools& tools) {
    tools.cancel();
    tools.editor.reset(std::move(doc));
    tools.setTool(WallTools::Tool::Select);
    path_.clear();
    stage_ = FileStage::Idle;
}

void DocumentUI::openGame(const std::string& provider, const std::string& path, std::size_t index, WallTools& tools) {
    try {
        auto source = openGameSource(provider,std::filesystem::u8path(path));
        acceptGame(importGameLevel(provider,index,source->read(index)),tools);
        gamePaths[provider] = path;
    } catch (const std::exception& e) { fail(e.what()); }
}

void DocumentUI::drawBrowser(SDL_Window* window, WallTools& tools) {
    const auto& providers = gameProviders();
    if (providers.empty()) return fail("No game providers are linked. Configure VORTEX_EDITOR_PROVIDER_CONFIG.");
    if (!browser_) {
        browser_ = std::make_shared<GameBrowser>();
        const auto& game = tools.editor.document().game;
        for (std::size_t i = 0; i < providers.size(); ++i)
            if (game && providers[i].name == game->provider) browser_->provider = i;
        browser_->path = gamePaths[std::string(providers[browser_->provider].name)];
        if (!browser_->path.empty()) browser_->load(true);
    }
    auto& browser = *browser_;
    auto& catalog = browser.catalog;
    constexpr char title[] = "Open Game Level";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    const auto screen = ImGui::GetMainViewport()->WorkSize;
    const auto unit = ImGui::GetFontSize();
    ImGui::SetNextWindowSize({std::min(screen.x*.95f,55*unit),std::min(screen.y*.94f,37*unit)},ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_NoSavedSettings)) return;
    try {
        using namespace std::chrono_literals;
        if (dialog_.valid() && dialog_.wait_for(0s) == std::future_status::ready) {
            const auto path = dialog_.get();
            if (!path.empty()) {
                browser.path = path;
                browser.load(true);
            }
        }
        if (browser.loading.valid() && browser.loading.wait_for(0s) == std::future_status::ready) {
            auto result = browser.loading.get();
            if (!result.names.empty()) catalog.names = std::move(result.names);
            browser.error = std::move(result.error);
            catalog.selected = std::move(result.selected);
            gamePaths[std::string(providers.at(browser.provider).name)] = browser.path;
            ImGui::MarkIniSettingsDirty();
        }
    } catch (const std::exception& e) { browser.error = e.what(); }

    const bool waiting = dialog_.valid() || browser.loading.valid();
    ImGui::BeginDisabled(waiting);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##game",providers[browser.provider].label.data())) {
        for (std::size_t i = 0; i < providers.size(); ++i) {
            if (ImGui::Selectable(providers[i].label.data(),i == browser.provider)) {
                browser.provider = i;
                browser.path = gamePaths[std::string(providers[i].name)];
                browser.filter.clear();
                browser.error.clear();
                catalog = {};
                if (!browser.path.empty()) browser.load(true);
            }
        }
        ImGui::EndCombo();
    }
    const auto folder = providers[browser.provider].directory;
    ImGui::SetNextItemWidth(-13*unit);
    if (ImGui::InputTextWithHint("##original",folder ? "Original resource folder" : "Original resource file",&browser.path))
        catalog = {};
    ImGui::SameLine();
    if (ImGui::Button("Browse...")) dialog_ = browseGamePath(window,folder);
    ImGui::SameLine();
    if (ImGui::Button("Load")) browser.load(true);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search","Search levels",&browser.filter);
    const float h = std::max(5*unit,ImGui::GetContentRegionAvail().y - 3*unit);
    if (ImGui::BeginChild("Levels",{ImGui::GetContentRegionAvail().x*.37f,h},ImGuiChildFlags_Borders)) {
        for (std::size_t i = 0; i < catalog.names.size(); ++i) {
            const auto* name = catalog.names[i].c_str();
            if ((browser.filter.empty() || ImStristr(name,nullptr,browser.filter.c_str(),nullptr)) && ImGui::Selectable(name,browser.index == i)) {
                browser.index = i;
                browser.load(false);
            }
        }
    }
    ImGui::EndChild();
    ImGui::EndDisabled();
    ImGui::SameLine();
    const auto& doc = catalog.selected;
    if (ImGui::BeginChild("Plan",{0,h},ImGuiChildFlags_Borders)) {
        if (browser.loading.valid()) ImGui::TextDisabled("Preparing level...");
        else if (!browser.error.empty()) ImGui::TextWrapped("%s",browser.error.c_str());
        else if (doc.game) {
            const auto& level = doc.game->source;
            ImGui::SeparatorText(level.name.c_str());
            miniature(doc,{ImGui::GetContentRegionAvail().x,h*.59f});
            ImGui::Text("%zu walls     %zu regions",doc.supports().size(),doc.automatic->faces.size());
            ImGui::Text("%zu entities     %zu dynamics",level.entities.size(),level.dynamics.size());
            ImGui::Text("%zu resources",level.materials.size());
            if (doc.game->conflicts || doc.game->degenerate)
                ImGui::TextWrapped("%zu coincident finishes and %zu collapsed lines retained in source data.",
                                   doc.game->conflicts,doc.game->degenerate);
        } else ImGui::TextWrapped("Choose the original resources, then load the level list. The editor opens an independent copy.");
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(!doc.game || waiting);
    if (ImGui::Button("Open Level",{9*unit,0})) acceptGame(std::move(catalog.selected),tools);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(dialog_.valid());
    if (ImGui::Button("Cancel") || (!dialog_.valid() && ImGui::IsKeyPressed(ImGuiKey_Escape)))
        stage_ = FileStage::Idle;
    ImGui::EndDisabled();
    if (stage_ != FileStage::Game) {
        browser_.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

namespace {
void properties(WallEditor& editor, const char* group, std::size_t index) {
    const auto& doc = editor.document();
    const auto list = gameFields(*doc.game,group,index);
    const auto title = std::string(group) + " #" + std::to_string(index+1);
    if (!ImGui::TreeNode(title.c_str())) return;
    if (list.empty()) ImGui::TextDisabled("No custom fields");
    for (std::size_t i = 0; i < list.size(); ++i) {
        ImGui::PushID(int(i));
        const FieldKey key{group,index,i};
        const auto old = doc.edits.find(key);
        auto value = old == doc.edits.end() ? list[i].value : old->second;
        ImGui::TextUnformatted(list[i].name.c_str());
        ImGui::SetNextItemWidth(-1);
        constexpr auto flags = ImGuiInputTextFlags_EnterReturnsTrue;
        bool apply;
        if (auto* text = std::get_if<std::string>(&value))
            apply = ImGui::InputText("##value",text,flags);
        else if (auto* real = std::get_if<double>(&value))
            apply = ImGui::InputScalar("##value",ImGuiDataType_Double,real,nullptr,nullptr,"%.17g",flags);
        else apply = ImGui::InputScalar("##value",ImGuiDataType_S64,&std::get<std::int64_t>(value),
                                        nullptr,nullptr,nullptr,flags);
        if (apply || ImGui::IsItemDeactivatedAfterEdit()) editor.setGameField(key,value);
        ImGui::PopID();
    }
    ImGui::TreePop();
}
}

void gameInspector(WallTools& tools) {
    auto& editor = tools.editor;
    const auto& doc = editor.document();
    if (!doc.game) return;
    const auto& data = *doc.game;
    const auto& src = data.source;
    if (editor.selection().kind == authoring::Kind::Door) return;
    ImGui::SeparatorText("Game level");
    std::string name = data.provider;
    for (const auto& provider : gameProviders())
        if (provider.name == data.provider) name = provider.label;
    ImGui::TextWrapped("%s  /  %s",name.c_str(),src.name.c_str());
    if (data.conflicts || data.degenerate)
        ImGui::TextWrapped("%zu coincident finishes, %zu collapsed lines. Source records retained.",
                           data.conflicts,data.degenerate);
    const auto& links = tools.dynamics.get(doc);
    const auto dynamic = [&](std::size_t index) {
        const auto& item = src.dynamics[index];
        const auto& link = links[index];
        ImGui::PushID(int(index));
        ImGui::TextWrapped("%s #%zu",item.kind.c_str(),index+1);
        if (!link.edges.empty() && ImGui::SmallButton("Select boundary")) {
            tools.cancel();
            editor.pick({authoring::Kind::Edge,link.edges.front()});
        }
        if (item.entity != vortex::world::none && doc.sprites.count(item.entity+1) &&
            ImGui::SmallButton("Select entity")) {
            tools.cancel();
            editor.selectSprite(item.entity+1);
        }
        std::vector<EdgeId> panels;
        bool active = false;
        for (auto id : link.edges) {
            const auto& all = doc.automatic->vertical->panels;
            const auto panel = all.find(id);
            if (panel == all.end()) continue;
            panels.push_back(id);
            active |= panel->second.active;
        }
        if (item.door) {
            for (const auto& [id,door] : doc.automatic->doors)
                if (door.source == index && ImGui::SmallButton("Select door")) editor.pick({authoring::Kind::Door,id});
        } else if (!panels.empty() && ImGui::Button(active ? "Open linked panels" : "Close linked panels"))
            tools.apply(authoring::SetPanels{std::move(panels),!active});
        properties(editor,"Dynamic",index);
        ImGui::PopID();
    };
    if (tools.mechanism && tools.mechanism<=src.dynamics.size()) dynamic(tools.mechanism-1);
    if (const auto* sprite = editor.selectedSprite()) {
        if (sprite->id <= src.entities.size()) {
            const auto index = sprite->id-1;
            const auto& item = src.entities[index];
            ImGui::TextUnformatted(item.kind.c_str());
            properties(editor,"Entity",index);
            for (std::size_t i = 0; i < src.dynamics.size(); ++i)
                if (src.dynamics[i].entity == index) dynamic(i);
        }
    }
    if (editor.selection().kind == authoring::Kind::Face) {
        auto sector = data.sectors.find(editor.selection().id);
        if (sector != data.sectors.end()) properties(editor,"Sector",sector->second);
    }
    if (const auto id = tools.selectedEdge()) {
        for (auto e : doc.automatic->network->edges) {
            if (e.id != id) continue;
            const auto bind = data.boundaries.find(e.origin);
            if (bind != data.boundaries.end())
                for (auto index : bind->second) properties(editor,"Boundary",index);
            for (std::size_t i = 0; i < links.size(); ++i) {
                const auto& edges = links[i].edges;
                if (std::find(edges.begin(),edges.end(),id) != edges.end()) dynamic(i);
            }
            const auto cells = data.cells.find(e.origin);
            if (cells != data.cells.end())
                for (auto index : cells->second) properties(editor,"Cell",index);
            break;
        }
    }
    properties(editor,"Level",0);
    if (ImGui::TreeNode("Source records")) {
        ImGui::TextWrapped("Fields describe the source snapshot. Edit walls and objects on the map.");
        const auto browse = [&](const char* group,std::size_t count) {
            if (!count || !ImGui::TreeNode(group)) return;
            ImGui::PushID(group);
            auto* state = ImGui::GetStateStorage();
            const auto key = ImGui::GetID("record");
            int value = std::clamp(state->GetInt(key,1),1,int(count));
            if (ImGui::SliderInt("Record",&value,1,int(count))) state->SetInt(key,value);
            if (std::string_view(group) == "Dynamic") dynamic(value-1);
            if (std::string_view(group) == "Entity") {
                ImGui::TextUnformatted(src.entities.at(value-1).kind.c_str());
                if (doc.sprites.count(value) && ImGui::Button("Select on map")) {
                    tools.cancel();
                    editor.selectSprite(value);
                }
            }
            if (std::string_view(group) == "Resource")
                ImGui::TextWrapped("%s",src.materials.at(value-1).name.c_str());
            if (std::string_view(group) != "Dynamic") properties(editor,group,value-1);
            ImGui::PopID();
            ImGui::TreePop();
        };
        browse("Dynamic",src.dynamics.size());
        browse("Entity",src.entities.size());
        browse("Resource",src.materials.size());
        browse("Sector",src.regions.size());
        browse("Boundary",src.boundaries.size());
        browse("Cell",src.grid.cells.size());
        ImGui::TreePop();
    }
}

void doorSourceProperties(WallEditor& editor,std::size_t index) {
    properties(editor,"Dynamic",index);
}
