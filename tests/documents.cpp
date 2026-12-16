#include "document.h"
#include "document_ui.h"
#include "viewport.h"

#include <nlohmann/json.hpp>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

#define CHECK(test) do { if (!(test)) throw std::runtime_error( \
    "Line " + std::to_string(__LINE__) + " failed: " #test); } while (false)

namespace {
struct TempDirectory {
    fs::path path = fs::temp_directory_path() / ("vortex-" + std::to_string(std::random_device{}()));
    TempDirectory() { CHECK(fs::create_directory(path)); }
    ~TempDirectory() { std::error_code ec; fs::remove_all(path, ec); }
};

template<typename Operation>
void rejects(Operation operation) {
    try { operation(); }
    catch (const std::exception& e) { CHECK(*e.what()); return; }
    throw std::runtime_error("Expected failure");
}

void checkDoorFormat(const fs::path& dir) {
    const auto path = dir/"door.velevel";
    WallEditor editor;
    editor.startAutomatic();
    authoring::Door door;
    door.spec.drive.condition = "Access";
    door.spec.drive.group = 9007199254740993ULL;
    door.spec.drive.maximum = .875;
    door.spec.motion = vortex::world::Motion::sequence;
    door.frames = {1,2,3};
    CHECK(editor.author(authoring::Add{{-3.5,2},{40.25,-2},0,0,0,door}));
    const auto before = editor.document().automatic;
    writeDocument(path,editor.document());
    CHECK(*readDocument(path).automatic == *before);
    const auto root = nlohmann::json::parse(std::ifstream(path));
    CHECK(root.at("version") == 10 && root.at("baseVersion") == 7);
    auto invalid = [&](auto damage) {
        auto copy = root;
        damage(copy["doors"][0][1]);
        std::ofstream(path) << copy;
        rejects([&] { openDocument(path,editor); });
        CHECK(editor.document().automatic == before && editor.dirty());
    };
    invalid([](auto& d) { d[0][2] = 128; }); // inverted height
    invalid([](auto& d) { d[0][5] = 99; }); // unknown motion
    invalid([](auto& d) { d[0][12][0] = 0; }); // stalled clock
    invalid([](auto& d) { d[1] = 9999; }); // missing endpoint
    invalid([](auto& d) { d[3].push_back(d[3][0]); }); // repeated binding
    invalid([](auto& d) { d[4][1] = -1; }); // bad material
    invalid([](auto& d) { d[11][0] = 7; }); // bad cue
    invalid([](auto& d) { d[14] = 0; }); // absent provider
}

void checkFormat(const fs::path& dir) {
    const auto path = dir / fs::u8path(u8"precisi\u00f3n.velevel");
    rejects([&] { readDocument(path); });
    writeDocument(path, {});
    CHECK(readDocument(path).walls.empty());

    LevelDocument level;
    for (WallId id : {WallId{1}, WallId{9007199254740993ULL}, WallId{UINT64_MAX}}) {
        level.walls[id] = {id, {-0.12345678901234567, std::nextafter(1., 2.)},
                          {std::numeric_limits<double>::denorm_min(), -1234567890.1234567}, UINT16_MAX};
    }
    writeDocument(path, level);
    auto loaded = readDocument(path);
    CHECK(loaded.walls == level.walls);
    WallEditor editor;
    editor.reset(loaded);
    CHECK(editor.create({0, 0}, {1, 1}) && editor.selected()->id == 2);
    loaded.walls.at(1).a.x = INFINITY;
    rejects([&] { writeDocument(path, loaded); });
    CHECK(readDocument(path).walls == level.walls);

    // Force replacement to fail after writing the temporary file.
    const auto target = dir / "occupied.velevel";
    CHECK(fs::create_directory(target));
    writeDocument(target / "original", level);
    rejects([&] { writeDocument(target, {}); });
    CHECK(readDocument(target / "original").walls == level.walls);
    for (const auto& entry : fs::directory_iterator(dir)) CHECK(entry.path().extension() != ".tmp");

    const std::string prefix = R"({"format":"Vortex Editor Level","version":1,"walls":[)";
    const std::string wall = R"({"id":"9","a":[-1,2],"b":[0,0],"material":3})";
    auto invalid = [&](const std::string& data) {
        std::ofstream(path, std::ios::binary) << data;
        rejects([&] { readDocument(path); });
    };
    invalid("");
    invalid("{bad json}");
    invalid("{}");
    invalid(prefix + wall);
    invalid(prefix + wall + "," + wall + "]}");
    invalid(prefix + "]}" + std::string(1, '\0') + "extra");
    invalid(R"({"format":"Vortex Editor Level","version":2,"walls":[]})");
    invalid(R"({"format":"Vortex Editor Level","version":2,"version":1,"walls":[]})");
    invalid(R"({"format":"Vortex Editor Level","version":1,"walls":{}})");
    invalid(R"({"format":"other","version":1,"walls":[]})");
    for (const auto* id : {"0", "1.5", "9007199254740993", "\"\"", "\"0\"", "\"09\"",
                           "\"-1\"", "\"9a\"", "\"18446744073709551616\""})
        invalid(prefix + R"({"id":)" + id + R"(,"a":[1,2],"b":[0,0],"material":3}]})");
    for (const auto* a : {"[]", "[1]", "[0,0]", "[null,0]", "[true,1]", "[\"2\",3]",
                          "[1e500,0]", "[NaN,0]", "[-Infinity,1]"})
        invalid(prefix + R"({"id":"9","a":)" + a + R"(,"b":[0,0],"material":3}]})");
    for (const auto* material : {"-1", "65536", "1.5", "null", "\"1\""})
        invalid(prefix + R"({"id":"9","a":[1,2],"b":[0,0],"material":)" + material + "}]}");
    invalid(prefix + R"({"id":"9","a":[1,2],"b":[0,0]}]})");
}

void checkMigration(const fs::path& dir) {
    const auto source = dir / "legacy.velevel", output = dir / "auto.velevel";
    LevelDocument legacy;
    legacy.legacyVersion = 1;
    legacy.planes.mode = SurfaceMode::Global;
    legacy.walls = {{1,{1,{0,0},{10,0},3}}, {2,{2,{10,0},{5,10},4}}, {3,{3,{5,10},{0,0},9}}};
    writeDocument(source,legacy);
    WallTools tools;
    DocumentUI files;
    auto& editor = tools.editor;
    files.request(FileAction::Open,tools);
    files.fileChosen(source,tools);
    CHECK(!editor.document().automatic && editor.document().legacyVersion == 1);
    files.request(FileAction::Save,tools);
    CHECK(readDocument(source).legacyVersion == 1);
    editor.select(3);
    files.request(FileAction::Migrate,tools);
    CHECK(files.stage() == FileStage::Migration);
    files.respond(FileChoice::Cancel,tools);
    CHECK(editor.selected()->id == 3 && !editor.dirty() && files.path() == source);
    files.request(FileAction::Migrate,tools);
    files.respond(FileChoice::Save,tools);
    files.fileChosen(source,tools);
    CHECK(files.stage() == FileStage::Error && files.path() == source && !editor.document().automatic);
    files.respond(FileChoice::Cancel,tools);
    files.request(FileAction::Migrate,tools);
    files.respond(FileChoice::Save,tools);
    files.fileChosen(output,tools);
    CHECK(files.stage() == FileStage::Idle && files.path() == output && !editor.dirty());
    CHECK(editor.document().automatic && editor.regionAt({5,5}) && !editor.regionAt({30,0}));
    CHECK(editor.document().automatic->faces.begin()->second.floor == legacy.planes.floor);
    CHECK(*readDocument(output).automatic == *editor.document().automatic);
    CHECK(readDocument(source).legacyVersion == 1 && readDocument(source).walls == legacy.walls);
}

void checkPlaneFormat(const fs::path& dir) {
    const auto path = dir / "planes.velevel";
    const std::string prefix = R"({"format":"Vortex Editor Level","version":3,"walls":[],"materials":[],)";
    const std::string surface = R"({"material":null,"color":[1,2,3]})";
    auto parse = [&](const std::string& floor, const std::string& repeat) {
        std::ofstream(path) << prefix << R"("planes":{"floor":)" << floor << R"(,"ceiling":)"
                            << surface << R"(,"repeat":)" << repeat << "}}";
        return readDocument(path);
    };
    CHECK(parse(surface, "0.25").planes.repeat == .25);
    for (auto value : {"0", "-1", "null", "true", "1e500", "NaN", "1e-500", "\"64\""})
        rejects([&] { parse(surface, value); });
    for (auto id : {"0", "-1", "65536", "1.5", "false"})
        rejects([&] { parse(std::string(surface).replace(surface.find("null"), 4, id), "64"); });
    for (auto rgb : {"[1,2]", "[1,2,256]", "[1,-1,2]", "[0.5,2,3]", "null"})
        rejects([&] { parse(std::string(surface).replace(surface.find("["), 7, rgb), "64"); });
    std::ofstream(path) << prefix << R"("planes":{"repeat":64}})";
    rejects([&] { readDocument(path); });

    LevelDocument level;
    level.planes.ceiling.color = {255, 0, 3};
    level.planes.repeat = std::nextafter(64., 65.);
    writeDocument(path, level);
    WallEditor editor;
    editor.reset(readDocument(path));
    CHECK(editor.document().planes == level.planes && !editor.dirty());
    for (double period : {0., -1., double(INFINITY), double(NAN)}) {
        auto invalid = level;
        invalid.planes.repeat = period;
        CHECK(!editor.setPlanes(invalid.planes));
        rejects([&] { writeDocument(path, invalid); });
    }
    CHECK(!editor.dirty() && !editor.canUndo() && readDocument(path).planes == level.planes);
    CHECK(editor.setPlanes({}) && editor.dirty());
    CHECK(editor.setPlanes(level.planes) && !editor.dirty());
    editor.undo();
    CHECK(editor.dirty() && editor.document().planes == LevelPlanes{});
    editor.redo();
    CHECK(!editor.dirty());
}

void checkHistory() {
    WallEditor editor;
    CHECK(!editor.dirty() && editor.walls().empty());
    CHECK(editor.create({1, 2}, {3, 4}) && editor.dirty());
    editor.eraseSelected();
    CHECK(!editor.dirty());
    editor.undo();
    editor.markSaved();
    const auto wall = *editor.selected();
    editor.select(0);
    editor.select(wall.id);
    CHECK(!editor.dirty() && editor.canUndo() && editor.canRedo());
    editor.redo();
    CHECK(editor.dirty());
    editor.undo();
    CHECK(!editor.dirty());
    CHECK(editor.preview(wall.a, wall.b, 42));
    editor.commit();
    CHECK(editor.dirty() && !editor.canRedo());
    editor.undo();
    CHECK(!editor.dirty());
    editor.redo();
    CHECK(editor.dirty());
    editor.markSaved();
    editor.undo();
    CHECK(editor.dirty());
    editor.redo();
    CHECK(!editor.dirty());
    for (int i = 0; i < 140; ++i) {
        CHECK(editor.preview({-double(i), 2}, wall.b));
        editor.commit();
        CHECK(editor.dirty());
    }
    CHECK(editor.preview(wall.a, wall.b));
    editor.commit();
    CHECK(!editor.dirty() && editor.selected()->material == 42);
    editor.undo();
    CHECK(editor.dirty());
    CHECK(editor.preview(wall.a, wall.b));
    editor.commit();
    CHECK(!editor.dirty() && !editor.canRedo());
}

void checkWorkflow(const fs::path& dir) {
    WallTools tools;
    auto& editor = tools.editor;
    DocumentUI files;
    const auto path = dir / "first.velevel";
    const auto copy = dir / "copy.velevel";
    const auto missing = dir / "missing" / "level.velevel";
    CHECK(editor.create({-4, 10}, {12, 1}));
    const auto original = *editor.selected();
    for (auto action : {FileAction::New, FileAction::Open, FileAction::Exit}) {
        files.request(action, tools);
        CHECK(files.stage() == FileStage::Confirm);
        files.respond(FileChoice::Cancel, tools);
        CHECK(files.stage() == FileStage::Idle && editor.dirty());
        files.request(action, tools);
        files.respond(FileChoice::Save, tools);
        CHECK(files.stage() == FileStage::SavingAs);
        files.fileChosen({}, tools);
        CHECK(files.stage() == FileStage::Idle && editor.dirty());
        files.request(action, tools);
        files.respond(FileChoice::Save, tools);
        files.fileChosen(missing, tools);
        CHECK(files.stage() == FileStage::Error && files.path().empty() && editor.dirty());
        files.respond(FileChoice::Cancel, tools);
        CHECK(*editor.selected() == original && editor.canUndo());
    }
    files.request(FileAction::Save, tools);
    files.fileChosen(dir / "first", tools);
    CHECK(files.path() == path && !editor.dirty() && editor.canUndo());
    CHECK(editor.preview(original.a, original.b, 123));
    files.request(FileAction::SaveAs, tools);
    files.fileChosen(dir / "first", tools);
    CHECK(files.stage() == FileStage::Overwrite);
    files.respond(FileChoice::Cancel, tools);
    CHECK(editor.dirty() && readDocument(path).walls.at(1) == original);
    files.request(FileAction::SaveAs, tools);
    files.fileChosen(copy, tools);
    CHECK(files.path() == copy && !editor.dirty() && editor.selected()->material == 123);
    CHECK(readDocument(path).walls.at(1) == original && readDocument(copy).walls == editor.walls());
    editor.undo();
    CHECK(editor.dirty());
    editor.redo();
    CHECK(!editor.dirty());
    CHECK(editor.create({1, 2}, {4, 5}));
    const auto active = *editor.selected();
    const auto corrupt = dir / "corrupt.velevel";
    std::ofstream(corrupt) << "{";
    for (const auto& chosen : {fs::path{}, missing, corrupt}) {
        files.request(FileAction::Open, tools);
        files.respond(FileChoice::Discard, tools);
        CHECK(files.stage() == FileStage::Opening);
        files.fileChosen(chosen, tools);
        CHECK(files.stage() == (chosen.empty() ? FileStage::Idle : FileStage::Error));
        CHECK(files.path() == copy && *editor.selected() == active && editor.dirty() && editor.canUndo());
        files.respond(FileChoice::Cancel, tools);
    }
    files.request(FileAction::Open, tools);
    files.respond(FileChoice::Save, tools);
    CHECK(readDocument(copy).walls == editor.walls() && !editor.dirty());
    tools.first = Point2D{2, 1};
    files.fileChosen(path, tools);
    CHECK(!tools.first && files.path() == path && editor.walls().at(1) == original);
    CHECK(!editor.selected() && !editor.canUndo() && !editor.canRedo() && !editor.dirty());
    CHECK(editor.create({0, 1}, {1, 2}) && editor.selected()->id == 2);
    // The active destination becomes unavailable before Save on Exit.
    const auto backup = dir / "moved.velevel";
    fs::rename(path, backup);
    CHECK(fs::create_directory(path));
    files.request(FileAction::Exit, tools);
    files.respond(FileChoice::Save, tools);
    CHECK(files.stage() == FileStage::Error && files.path() == path && editor.dirty());
    CHECK(editor.walls().size() == 2 && editor.selected()->id == 2 && editor.canUndo());
    CHECK(readDocument(backup).walls.at(1) == original && fs::is_empty(path));
    files.respond(FileChoice::Cancel, tools);
    files.request(FileAction::New, tools);
    files.respond(FileChoice::Discard, tools);
    CHECK(files.path().empty() && !editor.dirty() && editor.walls().empty());
    CHECK(!editor.selected() && !editor.canUndo() && !editor.canRedo());

    CHECK(editor.document().automatic && editor.create({-1, 2}, {3, 4}));
    CHECK(editor.document().supports().at(1).id == 1);
    files.request(FileAction::Exit, tools);
    files.respond(FileChoice::Save, tools);
    files.fileChosen(dir / "last.velevel", tools);
    CHECK(files.stage() == FileStage::Exit && *readDocument(files.path()).automatic == *editor.document().automatic);
}
} // namespace

int main() {
    try {
        TempDirectory directory;
        checkFormat(directory.path);
        checkDoorFormat(directory.path);
        checkPlaneFormat(directory.path);
        checkMigration(directory.path);
        checkHistory();
        checkWorkflow(directory.path);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
