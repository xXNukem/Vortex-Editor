#include "door_ui.h"
#include "workspace.h"
#include "region_inspector.h"
#include <imgui.h>

#include <cmath>
#include <cstdio>

namespace w = vortex::world;
namespace {
constexpr double degree = vortex::math::pi/180;
constexpr const char* phases[] = {"Closed","Opening","Open","Closing","Locked","Obstructed"};
constexpr const char* motions[] = {"Slide horizontal","Slide vertical","Double horizontal",
                                    "Double vertical","Hinge","Displacement","Frame sequence"};

void arrow(ImDrawList* list,ImVec2 a,ImVec2 b,ImU32 color,float scale) {
    const auto length = std::hypot(b.x-a.x,b.y-a.y);
    if (length < 7*scale) return;
    const auto x = (b.x-a.x)/length*scale*4, y = (b.y-a.y)/length*scale*4;
    list->AddLine(a,b,color,1.5f*scale);
    list->AddTriangleFilled(b,{b.x-2*x+y,b.y-2*y-x},{b.x-2*x-y,b.y-2*y+x},color);
}

bool number(const char* label,double& value) {
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*.47f);
    return ImGui::InputDouble(label,&value,0,0,"%.15g",ImGuiInputTextFlags_EnterReturnsTrue);
}

template<class T,std::size_t N>
void choice(const char* label,T& value,const char* const (&labels)[N]) {
    int index = int(value);
    ImGui::PushID(label);
    ImGui::TextDisabled("%s",label);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##choice",&index,labels,int(N))) value = T(index);
    ImGui::PopID();
}

void playback(DoorPreview& preview,EdgeId id) {
    auto& clock = preview.system.state(id);
    const auto& m = preview.system.drive(id);
    ImGui::TextColored({.36f,.81f,.94f,1},"%s%s",phases[int(clock.state)],clock.paused ? "   Paused" : "");
    float value = float(clock.fraction*100);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##Travel",&value,0,100,"%.1f%%",ImGuiSliderFlags_AlwaysClamp))
        preview.scrub(id,value/100.);
    const auto size = (ImGui::GetContentRegionAvail().x-2*ImGui::GetStyle().ItemSpacing.x)/3;
    if (ImGui::Button("Open",{size,0})) preview.command(id,w::Order::open);
    ImGui::SameLine();
    if (ImGui::Button("Close",{size,0})) preview.command(id,w::Order::close);
    ImGui::SameLine();
    if (ImGui::Button("Toggle",{-1,0})) preview.command(id,w::Order::toggle);
    if (ImGui::Button(clock.paused ? "Resume" : "Pause",{size*1.5f,0})) clock.paused = !clock.paused;
    ImGui::SameLine();
    if (ImGui::Button("Reset",{-1,0})) preview.reset(id);
    if (m.locked || !m.condition.empty() || m.state == w::Phase::locked)
        ImGui::Checkbox("Grant preview access",&preview.grant);
    if (m.external && ImGui::SmallButton("Send external trigger"))
        preview.command(id,w::Order::toggle,w::Trigger::external);
}

void movement(w::Door& d) {
    auto& m = d.drive;
    choice("Opening",d.motion,motions);
    if (d.motion == w::Motion::translation) {
        number("Offset X",d.offset.x);
        number("Offset Y",d.offset.y);
        number("Lift",d.lift);
    } else if (d.motion != w::Motion::sequence) {
        if (d.motion == w::Motion::hinge) {
            auto degrees = d.angle/degree;
            if (number("Angle (deg)",degrees)) d.angle = degrees*degree;
        } else {
            number("Travel",d.distance);
            ImGui::SetItemTooltip("Zero uses the full width or height, divided between the leaves.");
        }
        if (d.motion != w::Motion::splitHorizontal && d.motion != w::Motion::splitVertical)
            ImGui::Checkbox("Reverse direction",&d.reverse);
    }
    number("Open / sec",m.openingRate);
    number("Close / sec",m.closingRate);
    double limit = 100*m.maximum;
    if (number("Maximum %",limit)) {
        m.maximum = limit/100;
        m.initial = std::min(m.initial,m.maximum);
    }
    ImGui::Checkbox("Auto close",&m.automatic);
    if (m.automatic) number("Wait (s)",m.wait);
    constexpr const char* responses[] = {"Stop and retry","Reverse","Ignore"};
    choice("On obstruction",m.response,responses);
}

void behaviour(w::Mechanism& m) {
    const auto previous = m.state;
    choice("Initial state",m.state,phases);
    if (previous != m.state) {
        m.locked = m.state == w::Phase::locked;
        if (m.state == w::Phase::closed || m.locked || m.state == w::Phase::opening) m.initial = 0;
        if (m.state == w::Phase::open || m.state == w::Phase::closing) m.initial = m.maximum;
    }
    double position = m.initial*100;
    if (number("Initial %",position)) m.initial = position/100;
    ImGui::Checkbox("Manual (E)",&m.manual);
    ImGui::Checkbox("Proximity",&m.proximity);
    ImGui::Checkbox("External",&m.external);
    number("Range",m.radius);
    if (ImGui::Checkbox("Locked",&m.locked) && !m.locked && m.state == w::Phase::locked)
        m.state = w::Phase::closed;
    char code[257]{};
    std::snprintf(code,sizeof(code),"%s",m.condition.c_str());
    ImGui::TextDisabled("Access condition");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##Access",code,sizeof(code),ImGuiInputTextFlags_EnterReturnsTrue)) m.condition = code;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*.47f);
    ImGui::InputScalar("Group",ImGuiDataType_U64,&m.group,nullptr,nullptr,nullptr,ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SetItemTooltip("Zero runs independently. The first door in a group supplies its clock.");
}

void audio(DoorPreview& preview,authoring::Door& d) {
    constexpr const char* slots[] = {"Opening","Closing","Movement","Denied"};
    constexpr const char* sounds[] = {"Silent","Latch","Impact","Motor","Chime","Buzz"};
    for (unsigned i = 0; i < d.sounds.size(); ++i) {
        ImGui::PushID(int(i));
        int cue = int(d.sounds[i]);
        ImGui::TextDisabled("%s",slots[i]);
        ImGui::SetNextItemWidth(-4*ImGui::GetFontSize());
        if (ImGui::Combo("##sound",&cue,sounds,6)) d.sounds[i] = unsigned(cue);
        ImGui::SameLine();
        if (ImGui::Button("Test")) preview.test(d.sounds[i],d.volume);
        ImGui::PopID();
    }
    number("Volume",d.volume);
    number("Audible",d.range);
    if (!preview.audioError.empty()) ImGui::TextWrapped("%s",preview.audioError.c_str());
}
}


void doorInspector(Workspace& workspace,EdgeId id) {
    auto& tools = workspace.tools;
    auto& preview = workspace.preview.doors;
    preview.sync(tools.editor);
    const auto drawing = tools.editor.document().automatic;
    const auto& original = drawing->doors.at(id);
    auto door = original;
    auto& d = door.spec;
    ImGui::Text("Door #%llu",static_cast<unsigned long long>(id));
    ImGui::TextDisabled("%s",motions[int(d.motion)]);
    const auto leader = preview.system.leader(id);
    if (leader != id) {
        ImGui::TextWrapped("Linked. Edit timing and access on the group leader or set Group to 0.");
        if (ImGui::SmallButton(("Select leader #"+std::to_string(leader)).c_str()))
            tools.editor.pick({authoring::Kind::Door,leader});
    }
    for (const auto& [key,other] : drawing->doors)
        if (key != id && other.edges == door.edges &&
            ImGui::SmallButton(("Select shared door #"+std::to_string(key)).c_str()))
            tools.editor.pick({authoring::Kind::Door,key});

    if (ImGui::CollapsingHeader("Preview",ImGuiTreeNodeFlags_DefaultOpen)) playback(preview,id);
    if (ImGui::CollapsingHeader("Geometry")) {
        auto frame = d.frame;
        bool reshape = number("Start X",frame.a.x);
        reshape |= number("Start Y",frame.a.y);
        reshape |= number("End X",frame.b.x);
        reshape |= number("End Y",frame.b.y);
        auto length = d.width();
        auto angle = std::atan2(frame.b.y-frame.a.y,frame.b.x-frame.a.x)/degree;
        const bool resized = number("Width",length);
        if (number("Bearing",angle) || (resized && length > 0)) {
            frame.b = {frame.a.x+length*std::cos(angle*degree),frame.a.y+length*std::sin(angle*degree)};
            reshape = true;
        }
        if (reshape) tools.apply(authoring::reshapeDoor(*drawing,door,frame));
        number("Thickness",d.thickness);
        number("Bottom",d.bottom);
        number("Top",d.top);
        number("Pivot (0-1)",d.pivot);
    }
    if (ImGui::CollapsingHeader("Movement",ImGuiTreeNodeFlags_DefaultOpen)) movement(d);
    if (ImGui::CollapsingHeader("Appearance")) {
        constexpr const char* names[] = {"Front","Back","Sides","Top","Bottom"};
        for (unsigned i = 0; i < door.materials.size(); ++i)
            if (const auto m = finish(workspace,names[i],door.materials[i])) door.materials[i] = *m;
        if (ImGui::Button("Apply front to all",{-1,0})) door.materials.fill(door.materials[0]);
        if (d.motion == w::Motion::sequence) {
            ImGui::TextWrapped("The first frame uses Front and Back. Later frames apply to both sides.");
            for (std::size_t i = 0; i < door.frames.size(); ++i)
                if (auto m = finish(workspace,("Frame "+std::to_string(i+2)).c_str(),door.frames[i])) door.frames[i] = *m;
            if (ImGui::Button("Add frame")) door.frames.push_back(tools.editor.activeMaterial.value_or(door.materials[0]));
            if (!door.frames.empty() && ImGui::Button("Remove last frame")) door.frames.pop_back();
        }
        ImGui::Checkbox("Mirror U",&door.mirror);
        ImGui::Checkbox("Texture cutouts",&door.masked);
        number("Repeat U",door.repeatU);
        number("Repeat V",door.repeatV);
        number("Offset U",door.offsetU);
        number("Offset V",door.offsetV);
    }
    if (ImGui::CollapsingHeader("Behaviour")) behaviour(d.drive);
    if (door.source && ImGui::CollapsingHeader("Provider properties"))
        doorSourceProperties(tools.editor,*door.source);
    if (ImGui::CollapsingHeader("Audio")) audio(preview,door);
    if (!(door == original)) tools.apply(authoring::EditDoor{id,door});
    ImGui::BeginDisabled(workspace.preview.active);
    ImGui::Separator();
    if (ImGui::Button("Duplicate",{-1,0})) {
        door.source.reset();
        d.drive.group = 0;
        auto frame = d.frame;
        const auto scale = tools.grid.interval/d.width();
        for (auto v : {&frame.a,&frame.b}) {
            v->x -= (d.frame.b.y-d.frame.a.y)*scale;
            v->y += (d.frame.b.x-d.frame.a.x)*scale;
        }
        tools.apply(authoring::Add{frame.a,frame.b,door.materials[0],0,0,door});
    }
    if (ImGui::Button("Convert to Wall",{-1,0})) tools.apply(authoring::EditDoor{id,std::nullopt,true});
    if (ImGui::Button("Delete Door",{-1,0})) tools.apply(authoring::EditDoor{id,std::nullopt});
    ImGui::EndDisabled();
}

void drawDoors(const Viewport2D& view,const WallTools& tools,const DoorPreview& playback) {
    const auto& drawing = tools.editor.document().automatic;
    if (!drawing || !tools.showDynamics) return;
    auto* list = ImGui::GetWindowDrawList();
    const float ui = ImGui::GetStyle().FontScaleMain;
    const auto pick = tools.editor.selection();
    for (const auto& entry : drawing->doors) {
        const auto id = entry.first;
        const auto& door = entry.second;
        const auto& d = door.spec;
        const auto selected = pick.kind == authoring::Kind::Door && pick.id == id;
        const auto color = selected ? IM_COL32(97,241,172,255) :
            playback.system.state(id).state == w::Phase::locked ? IM_COL32(243,145,108,255) :
            IM_COL32(255,195,94,255);
        const auto toScreen = [&](Point2D p) {
            if (tools.drag == WallTools::Part::Group && tools.group.vertices.count(door.a)) {
                p.x += tools.group.shift.x;
                p.y += tools.group.shift.y;
            }
            const auto v = view.worldToScreen(p);
            return ImVec2{float(v.x),float(v.y)};
        };
        const auto a = toScreen(d.frame.a), b = toScreen(d.frame.b);
        const auto mid = toScreen(vortex::segmentPoint(d.frame.a,d.frame.b,.5));
        const auto length = std::hypot(b.x-a.x,b.y-a.y);
        list->AddLine(a,b,IM_COL32(75,152,208,120),ui*2);
        for (const auto& part : playback.pose(id)) {
            const auto weight = float((part.top-part.bottom)/(d.top-d.bottom));
            const auto thickness = std::max(ui*(1+3*weight),float(d.thickness*view.screenUnitsPerWorldUnit()));
            list->AddLine(toScreen(part.line.a),toScreen(part.line.b),color,thickness);
        }
        if (length <= 0 || (!selected && length < 32*ui)) continue;
        constexpr auto guide = IM_COL32(112,203,255,225);
        if (d.motion == w::Motion::hinge || d.motion == w::Motion::translation) {
            if (d.motion == w::Motion::hinge)
                list->AddCircleFilled(toScreen(vortex::segmentPoint(d.frame.a,d.frame.b,d.pivot)),4*ui,guide);
            const int count = d.motion == w::Motion::hinge ? 24 : 1;
            auto last = d.frame;
            for (int i = 1; i <= count; ++i) {
                const auto line = w::pose(d,d.drive.maximum*i/count).parts[0].line;
                const auto p = toScreen(last.a), q = toScreen(last.b);
                const auto u = toScreen(line.a), v = toScreen(line.b);
                list->AddTriangleFilled(p,q,u,IM_COL32(111,192,247,32));
                list->AddTriangleFilled(u,v,q,IM_COL32(111,192,247,32));
                list->AddLine(p,u,guide,ui);
                list->AddLine(q,v,guide,ui);
                if (i == count) {
                    list->AddLine(u,v,guide,ui);
                    const bool start = d.pivot > .5;
                    const auto prev = w::pose(d,d.drive.maximum*.75).parts[0].line;
                    arrow(list,toScreen(start ? prev.a : prev.b),start ? u : v,guide,ui);
                }
                last = line;
            }
        } else if (d.motion == w::Motion::sequence) {
            list->AddRect({mid.x-5*ui,mid.y-5*ui},{mid.x+5*ui,mid.y+5*ui},guide);
        } else if (d.motion == w::Motion::vertical || d.motion == w::Motion::splitVertical) {
            if (!d.reverse || d.motion == w::Motion::splitVertical)
                arrow(list,mid,{mid.x,mid.y-15*ui},guide,ui);
            if (d.reverse || d.motion == w::Motion::splitVertical)
                arrow(list,mid,{mid.x,mid.y+15*ui},guide,ui);
        } else {
            const float dx = (b.y-a.y)*8*ui/length, dy = (a.x-b.x)*8*ui/length;
            const auto shifted = [&](ImVec2 v) { return ImVec2{v.x+dx,v.y+dy}; };
            if (d.reverse || d.motion == w::Motion::splitHorizontal) arrow(list,shifted(mid),shifted(a),guide,ui);
            if (!d.reverse || d.motion == w::Motion::splitHorizontal) arrow(list,shifted(mid),shifted(b),guide,ui);
        }
    }
}
