#include "modern_ui/contracts.h"
#include "bridge/viewport_projector.h"
#include "ui/font_manager.h"
#include "ui/icon_atlas.h"
#include "ui/m1_hud.h"
#include "ui/modern_widgets.h"
#include "lodepng.h"
#include <SDL.h>
#include "imgui_impl_sdlrenderer2.h"
#include "imgui_internal.h"
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#include <atomic>
#else
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace modern_ui;
namespace {
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
std::string testLatinFontPath() {
    // Coordinate fixtures use DejaVu Sans on Linux. Windows runners can use
    // the same font without installing it or changing system font settings.
    if(const char* path=std::getenv("MODERN_UI_TEST_LATIN_FONT")) {
        require(std::filesystem::is_regular_file(path),"configured test Latin font exists");
        return path;
    }
#if defined(_WIN32)
    static constexpr const char* kCandidates[] = {
        "C:/Windows/Fonts/arial.ttf",
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/tahoma.ttf",
    };
    for(const char* candidate : kCandidates) {
        std::error_code ec;
        if(std::filesystem::is_regular_file(candidate,ec)&&!ec) return candidate;
    }
    return {};
#else
    return "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}
std::string testCjkFontPath() {
    if(const char* path=std::getenv("MODERN_UI_TEST_CJK_FONT")) {
        require(std::filesystem::is_regular_file(path),"configured test CJK font exists");
        return path;
    }
#if defined(_WIN32)
    static constexpr const char* kCandidates[] = {
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "C:/Windows/Fonts/simsun.ttc",
    };
    for(const char* candidate : kCandidates) {
        std::error_code ec;
        if(std::filesystem::is_regular_file(candidate,ec)&&!ec) return candidate;
    }
    return {};
#else
    return "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc";
#endif
}
extern ImGuiMemAllocFunc phase3Allocator;
extern void* phase3AllocatorData;
extern ImGuiContext* phase3Context;
void* phase3Alloc(size_t size,void*);
struct Fixture {
    SDL_Window* window=nullptr;
    SDL_Renderer* renderer=nullptr;
    UiFrontend frontend;
    FortressSnapshot snapshot;
    std::vector<UiCommand> commands;
    Fixture(int w=1024,int h=768) {
        window=SDL_CreateWindow("Phase1 regression",0,0,w,h,SDL_WINDOW_HIDDEN);
        require(window,"create dummy window");
        renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
        require(renderer,"create software renderer");
        snapshot.world_loaded=snapshot.map_loaded=snapshot.in_dwarfmode_default=true;
        snapshot.survival.citizens=7; snapshot.survival.food=60; snapshot.survival.drinks=60;
    }
    ~Fixture() { frontend.shutdown(); SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); }
    void init(ModConfig config={}, bool preserve_ui_language=false,
              const std::string& game_root="/nonexistent/phase1") {
        if(!preserve_ui_language && config.ui_language==UiLanguage::Auto) config.ui_language=UiLanguage::ZhCn;
        if(config.custom_font_path.empty()) config.custom_font_path=testLatinFontPath();
        require(frontend.init(window,renderer,game_root,game_root+"/hack",config),"frontend init");
    }
    void frame(int count=1) {
        for(int i=0;i<count;++i) {
            SDL_SetRenderDrawColor(renderer,0,0,0,255); SDL_RenderClear(renderer);
            // Same preservation contract as the bridge: logical size recomputes
            // letterboxing; never round-trip the already rounded SDL viewport.
            int w=0,h=0; SDL_RenderGetLogicalSize(renderer,&w,&h);
            // Windows SDL software rendering resets the logical canvas to the
            // 1x1 raster target after binding it or resizing the hidden window.
            // These fixtures need full window layout, with raster work clipped.
            if(w==1&&h==1&&SDL_GetRenderTarget(renderer)) {
                require(SDL_RenderSetLogicalSize(renderer,0,0)==0,"clear tiny target canvas");
                w=h=0;
            }
            const auto integer=SDL_RenderGetIntegerScale(renderer);
            float sx=1,sy=1; SDL_RenderGetScale(renderer,&sx,&sy);
            SDL_Rect viewport{},clip{}; SDL_RenderGetViewport(renderer,&viewport);
            const auto clipping=SDL_RenderIsClipEnabled(renderer); SDL_RenderGetClipRect(renderer,&clip);
            SDL_BlendMode blend; SDL_GetRenderDrawBlendMode(renderer,&blend);
            Uint8 r,g,b,a; SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a);
            frontend.renderFrame(window,renderer,snapshot,{},commands);
            if(w>0&&h>0) { SDL_RenderSetIntegerScale(renderer,integer); SDL_RenderSetLogicalSize(renderer,w,h); }
            else { SDL_RenderSetScale(renderer,sx,sy); SDL_RenderSetViewport(renderer,&viewport); }
            SDL_RenderSetClipRect(renderer,clipping?&clip:nullptr);
            SDL_SetRenderDrawBlendMode(renderer,blend); SDL_SetRenderDrawColor(renderer,r,g,b,a);
        }
    }
    bool motion(int x,int y) {
        SDL_Event e{}; e.type=SDL_MOUSEMOTION; e.motion.windowID=SDL_GetWindowID(window); e.motion.x=x;e.motion.y=y;
        return frontend.processSdlEvent(e);
    }
    bool button(int x,int y,bool down,Uint8 button=SDL_BUTTON_LEFT) {
        SDL_Event e{};e.type=down?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;e.button.windowID=SDL_GetWindowID(window);
        e.button.x=x;e.button.y=y;e.button.button=button;e.button.state=down?SDL_PRESSED:SDL_RELEASED;
        return frontend.processSdlEvent(e);
    }
    void click(int x,int y) {
        motion(x,y); require(button(x,y,true),"UI down consumed"); frame();
        require(button(x,y,false),"UI up consumed"); frame(2);
    }
    bool has(CommandType type) { return std::any_of(commands.begin(),commands.end(),[=](auto& c){return c.type==type;}); }
};
void settingsAvoidance(Fixture& f);
ImGuiWindow* phase3Window(const char* part);
ImVec2 phase3Locate(Fixture& f,const char* window,const char* label,std::initializer_list<int> ids={});
void phase3Click(Fixture& f,const char* window,const char* label,std::initializer_list<int> ids={});
struct ShortFont {
    std::filesystem::path path;
    ShortFont() {
#if defined(_WIN32)
        static std::atomic<unsigned long> counter{0};
        const auto unique_name="modern-ui-font-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(++counter)+".ini";
        path=std::filesystem::temp_directory_path()/unique_name;
        std::ofstream out(path,std::ios::binary|std::ios::trunc);
        require(out.is_open(),"create short font fixture");
        out<<std::string(29,'x');
        out.close();
        require(std::filesystem::file_size(path)==29,"short font fixture is exactly 29 bytes");
#else
        char pattern[]="/tmp/modern-ui-font-XXXXXX.ini";
        const int fd=mkstemps(pattern,4); require(fd>=0,"create short font fixture"); close(fd); path=pattern;
        std::ofstream out(path,std::ios::binary); out<<std::string(29,'x');
        out.close(); require(std::filesystem::file_size(path)==29,"short font fixture is exactly 29 bytes");
#endif
    }
    ~ShortFont() { std::error_code ignored;std::filesystem::remove(path,ignored); }
};
// Prove the linked imgui_draw.cpp evaluates its own assertion, not only
// the test translation unit's IM_ASSERT macro.
void fontAtlasAssertion() {
#if defined(_WIN32)
#ifdef NDEBUG
    require(false,"Run frontend regressions with NDEBUG undefined so IM_ASSERT is active");
#else
    bool assertion_evaluated=false;
    IM_ASSERT((assertion_evaluated=true));
    require(assertion_evaluated,"IM_ASSERT must evaluate its condition");
#endif
#else
    int output[2];require(pipe(output)==0,"assertion probe pipe");
    const pid_t child=fork();require(child>=0,"fork atlas assertion probe");
    if(child==0) {
        const rlimit limit{0,0};setrlimit(RLIMIT_CORE,&limit);
        close(output[0]);dup2(output[1],STDERR_FILENO);close(output[1]);
        ImFontAtlas atlas;char data[29]{};ImFontConfig config;config.FontDataOwnedByAtlas=false;
        atlas.AddFontFromMemoryTTF(data,sizeof(data),16,&config);
        _exit(0);
    }
    close(output[1]);std::string diagnostic;char buffer[512];ssize_t bytes;
    while((bytes=read(output[0],buffer,sizeof(buffer)))>0) diagnostic.append(buffer,bytes);
    close(output[0]);int result=0;
    require(waitpid(child,&result,0)==child&&WIFSIGNALED(result)&&WTERMSIG(result)==SIGABRT,
            "linked AddFontFromMemoryTTF must abort on invalid size");
    require(diagnostic.find("font_data_size > 100")!=std::string::npos,
            "abort must come from the ImGui font size assertion");
#endif
}
void fontFallback(bool default_only) {
#ifdef NDEBUG
    require(false,"Run frontend regressions with NDEBUG undefined so IM_ASSERT is active");
#else
    bool assertion_evaluated=false;
    IM_ASSERT((assertion_evaluated=true));
    require(assertion_evaluated,"IM_ASSERT must evaluate its condition");
#endif
    ShortFont short_font;
    Fixture f; ModConfig config; config.custom_font_path=short_font.path.string();
    require(std::filesystem::is_regular_file(config.custom_font_path),"real non-font fixture exists");
    ImGuiMemFreeFunc free_fn;
    ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
    ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
    f.init(config);
    ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
    f.frame(3);
    const auto path=f.frontend.localizationStatus().active_font_path;
    require(!path.empty()&&path!=config.custom_font_path,"invalid font falls back");
    if(default_only) {
#if defined(_WIN32)
        config.custom_font_path=MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json";
        require(std::filesystem::file_size(config.custom_font_path)>256,"large non-font fixture exercises magic validation");
        f.frontend.applyConfig(config);f.frame(3);
        const auto large_fallback=f.frontend.localizationStatus().active_font_path;
        require(!large_fallback.empty()&&large_fallback!=config.custom_font_path,"large invalid font also falls back");
#else
        require(path=="(ImGui Default)","no external fonts uses ImGui Default");
        config.custom_font_path=MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json";
        require(std::filesystem::file_size(config.custom_font_path)>256,"large non-font fixture exercises magic validation");
        f.frontend.applyConfig(config);f.frame(3);
        require(f.frontend.localizationStatus().active_font_path=="(ImGui Default)","large invalid font also falls back");
#endif
    }
    else settingsAvoidance(f);
}
void ownership() {
    Fixture f; ModConfig config;config.hud_visible=false;f.init(config);f.frame(2);
    f.motion(200,400);f.motion(964,20);
    require(f.button(964,20,true)&&f.frontend.wantCaptureMouse(),"zero-frame capsule down owns mouse");
    f.frame();require(f.button(964,20,false),"capsule release paired");f.frame(2);
    require(f.frontend.currentConfig().hud_visible,"capsule restores HUD");
    f.motion(200,15); f.motion(200,400);
    require(!f.button(200,400,true)&&!f.frontend.wantCaptureMouse(),"zero-frame leave passes down");
    require(!f.motion(200,15)&&!f.frontend.wantCaptureMouse(),"game drag stays game owned");
    require(!f.button(200,15,false),"game release never stolen");
}
void mixedButtonOwnership() {
    Fixture f;f.init();f.frame(2);
    require(!f.button(200,400,true),"map owns left down");
    require(!f.motion(200,15),"game drag passes over toolbar");
    require(!f.button(200,15,true,SDL_BUTTON_RIGHT),"existing game drag also owns right down over toolbar");
    require(!f.motion(200,400)&&!f.frontend.wantCaptureMouse(),"mixed-button map motion and hover agree");
    require(!f.button(200,400,false),"map left release passes through");
    require(!f.button(200,400,false,SDL_BUTTON_RIGHT),"game right release remains paired");
}
void hotkeyCycles() {
    Fixture f;f.init();f.frame(2);
    for(const auto sym:{SDLK_F9,SDLK_F10}) for(int cycle=0;cycle<2;++cycle) {
        const auto before=f.frontend.currentConfig();
        for(int phase=0;phase<3;++phase) {
            SDL_Event event{};event.type=phase==2?SDL_KEYUP:SDL_KEYDOWN;
            event.key.windowID=SDL_GetWindowID(f.window);event.key.keysym.sym=sym;
            event.key.state=phase==2?SDL_RELEASED:SDL_PRESSED;event.key.repeat=phase==1;
            require(f.frontend.processSdlEvent(event),"modern hotkey down/repeat/up all consumed");
            const auto after=f.frontend.currentConfig();
            require(after.glossary_mode==(sym==SDLK_F9?(before.glossary_mode==GlossaryMode::Original?GlossaryMode::GlossaryLookup:GlossaryMode::Original):before.glossary_mode),"F9 toggles once per cycle");
            require(after.hud_visible==(sym==SDLK_F10?!before.hud_visible:before.hud_visible),"F10 toggles once per cycle");
        }
    }
}
void modifiedHotkeyOwnership() {
    // Exercise both real SDL scancodes and synthetic events that only fill sym.
    for(const bool explicit_scancode:{true,false}) for(const auto sym:{SDLK_F9,SDLK_F10}) {
        Fixture f;
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator,&free_fn,&phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc,free_fn,phase3AllocatorData);
        f.init();
        ImGui::SetAllocatorFunctions(phase3Allocator,free_fn,phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(2);
        const auto settings_pt=phase3Locate(f,"##ModernUiTopBar","设置[F10]");
        const int sx=static_cast<int>(settings_pt.x),sy=static_cast<int>(settings_pt.y);
        const auto before=f.frontend.currentConfig();
        f.commands.clear();
        auto key=[&](SDL_Keycode code,bool down,Uint16 mod=KMOD_NONE,Uint8 repeat=0) {
            SDL_Event event{};event.type=down?SDL_KEYDOWN:SDL_KEYUP;
            event.key.windowID=SDL_GetWindowID(f.window);event.key.keysym.sym=code;
            if(explicit_scancode) event.key.keysym.scancode=SDL_GetScancodeFromKey(code);
            event.key.keysym.mod=mod;event.key.repeat=repeat;
            event.key.state=down?SDL_PRESSED:SDL_RELEASED;
            return f.frontend.processSdlEvent(event);
        };
        require(!key(SDLK_LSHIFT,true,KMOD_LSHIFT),"Shift down passes through");
        require(!key(sym,true,KMOD_LSHIFT),"modified hotkey down passes through");
        require(!key(SDLK_LSHIFT,false),"Shift up passes through");
        require(f.motion(sx,sy),"settings hover captured");
        f.frame();
        require(f.button(sx,sy,true),"settings mouse down captured");
        f.frame(2);
        require(f.frontend.wantCaptureKeyboard(),"held settings button activates keyboard capture");
        require(!key(sym,true,KMOD_NONE,1),"game-owned hotkey repeat passes through during keyboard capture");
        require(!key(sym,false),"game-owned hotkey up passes through during keyboard capture");
        const auto after=f.frontend.currentConfig();
        require(after.glossary_mode==before.glossary_mode&&after.hud_visible==before.hud_visible,
                "modified hotkey never toggles after Shift is released");
        require(f.button(sx,sy,false),"settings mouse up captured");
        f.frame(2);
        require(!f.has(CommandType::SaveConfig),"modified hotkey must not enqueue a config save");

        require(f.button(sx,sy,true),"settings second mouse down captured");
        f.frame(2);
        require(f.frontend.wantCaptureKeyboard(),"held settings button captures ordinary key down");
        require(key(SDLK_a,true),"ordinary key down captured by UI");
        require(f.button(sx,sy,false),"settings second mouse up captured");
        f.frame(2);
        require(!f.frontend.wantCaptureKeyboard(),"releasing settings button releases keyboard focus");
        require(key(SDLK_a,true,KMOD_NONE,1),"UI-owned key repeat stays captured after focus leaves");
        require(key(SDLK_a,false),"UI-owned key up stays captured after focus leaves");
    }
}
void phase2LaborMatrix() {
    Fixture f;
    auto labor=std::make_shared<LaborMatrixSnapshot>();
    labor->labor_generation=1;labor->assignable_adult_count=300;
    for(int id=0;id<static_cast<int>(kUnitLaborCount);++id) {
        if(id==76||id>=83) continue;
        const auto key=id==11?"CARPENTER":id==15?"MASON":id==18?"DIAGNOSE":id==19?"SURGERY":"Labor"+std::to_string(id);
        const auto category=id==11?"Woodworking":id==15?"Stoneworking":id>=18&&id<=24?"Healthcare":"Hauling";
        labor->valid_labors.push_back({id,key,key,category,-1,"",false});
    }
    require(labor->valid_labors.size()==82,"fixture contains precisely 82 valid labors");
    for(int i=0;i<300;++i) {
        auto& row=labor->citizens.emplace_back();row.unit_id=1000+i;
        char name[32];std::snprintf(name,sizeof(name),"Citizen %03d",i);row.display_name=name;
        row.raw_profession="Peasant";row.current_job="Idle";row.active_labors.fill(true);
        row.labor_skill_ratings.fill(-1);row.labor_skill_ratings[11]=i%16;
    }
    auto detail=[&](const char* name,WorkDetailMode mode,int id) -> WorkDetailSnapshot& {
        auto& wd=labor->work_details.emplace_back();wd.index=id;wd.raw_name=wd.display_name=name;wd.mode=mode;return wd;
    };
    auto& miners=detail("Miners",WorkDetailMode::OnlySelected,0);
    miners.cannot_be_everybody=miners.no_modify=true;miners.allowed_labors[0]=true;
    auto& planters=detail("Planters",WorkDetailMode::Everybody,1);planters.no_modify=true;planters.allowed_labors[39]=true;
    auto& managed=detail("auto:Laborers",WorkDetailMode::Everybody,2);managed.is_autolabor_managed=true;managed.allowed_labors[1]=managed.allowed_labors[15]=true;
    auto& carpenter=detail("chronicle-ui:CARPENTER",WorkDetailMode::OnlySelected,3);carpenter.is_modern_ui_managed=true;carpenter.allowed_labors[11]=true;
    auto& legacy_mason=detail("modern-ui:MASONRY",WorkDetailMode::OnlySelected,4);legacy_mason.is_modern_ui_managed=true;legacy_mason.allowed_labors[15]=true;
    f.snapshot.labor=labor;
    ImGuiMemFreeFunc free_fn;
    ImGui::GetAllocatorFunctions(&phase3Allocator,&free_fn,&phase3AllocatorData);
    ImGui::SetAllocatorFunctions(phase3Alloc,free_fn,phase3AllocatorData);
    f.init();
    ImGui::SetAllocatorFunctions(phase3Allocator,free_fn,phase3AllocatorData);
    ImGui::SetCurrentContext(phase3Context);
    f.frame(3);
    phase3Click(f,"##ModernUiTopBar","职责");f.frame(3);
    require(f.motion(500,300)&&f.frontend.wantCaptureMouse(),"M2 captures its interior");
    require(!f.motion(500,740)&&!f.frontend.wantCaptureMouse(),"M2 leaves vanilla bottom toolbar usable");
    auto single=[&](CommandType type) -> const UiCommand& {
        require(f.commands.size()==1&&f.commands.front().type==type,"one labor command per gesture");
        return f.commands.front();
    };
    auto brush=[&](int x,int y,int count) {
        f.commands.clear();f.motion(x,y);require(f.button(x,y,true),"brush down consumed");f.frame();
        for(int i=1;i<count;++i) {f.motion(x,y+i*30);f.frame();}
        require(f.commands.empty(),"brush batches changes until release");
        require(f.button(x,y+(count-1)*30,false),"brush release consumed");f.frame(2);
    };
    auto cellPt=[&](int unit_id,int col) {
        const auto p=phase3Locate(f,"##LaborMatrixTbl_","##Cell",{unit_id,col});
        return std::pair<int,int>{static_cast<int>(p.x),static_cast<int>(p.y)};
    };
    f.commands.clear();phase3Click(f,"##LaborMatrixTbl_","仅选",{10000});f.frame(2);
    require(single(CommandType::SetWorkDetailMode).work_detail_mode==WorkDetailMode::Nobody,
            "cannot_be_everybody cycles OnlySelected to Nobody");
    f.commands.clear();phase3Click(f,"##LaborMatrixTbl_","禁用",{10000});f.frame(2);
    require(single(CommandType::SetWorkDetailMode).work_detail_mode==WorkDetailMode::OnlySelected,
            "cannot_be_everybody cycles Nobody to OnlySelected");
    const auto [m0x,m0y]=cellPt(1000,0);
    brush(m0x,m0y,4);
    auto membership=single(CommandType::SetWorkDetailMembership);
    require(membership.work_detail_index==0&&membership.work_detail_raw_name=="Miners"&&membership.bool_arg&&
            membership.unit_ids==std::vector<int32_t>({1000,1001,1002,1003}),"four-row Miners brush is one exact batch");
    f.frame(8);brush(m0x,m0y,1);
    require(!single(CommandType::SetWorkDetailMembership).bool_arg,"membership optimistic state survives unchanged generation");
    ++labor->labor_generation;f.frame(2);brush(m0x,m0y,1);
    require(single(CommandType::SetWorkDetailMembership).bool_arg,"fresh generation clears stale optimistic membership");
    const auto [a0x,a0y]=cellPt(1000,2);
    brush(a0x,a0y,4);require(f.commands.empty(),"auto managed group rejects manual brush");
    phase3Click(f,"##ModernUiLaborMatrix","82项精细工种");f.frame(3);
    phase3Click(f,"##ModernUiLaborMatrix","伐木木工");f.frame(3);
    const auto [c0x,c0y]=cellPt(1000,0);
    brush(c0x,c0y,4);
    const auto expert=single(CommandType::SetExpertLabor);
    require(expert.labor_id==11&&expert.unit_ids==std::vector<int32_t>({1000,1001,1002,1003})&&!expert.bool_arg,
            "four-row CARPENTER brush emits one exact disable batch");
    // A real wheel scroll must reach the far end of the virtualized 300-row table.
    f.motion(500,600);SDL_Event wheel{};wheel.type=SDL_MOUSEWHEEL;wheel.wheel.windowID=SDL_GetWindowID(f.window);
    wheel.wheel.y=-200;wheel.wheel.preciseY=-200;require(f.frontend.processSdlEvent(wheel),"matrix owns wheel");f.frame(4);
    const int bottom_y=static_cast<int>(phase3Window("##LaborMatrixTbl_")->Rect().Max.y-24.0f);
    brush(c0x,bottom_y,1);
    require(single(CommandType::SetExpertLabor).unit_ids.front()>=1280,"virtualization reaches final citizen rows");
    wheel.wheel.y=200;wheel.wheel.preciseY=200;f.frontend.processSdlEvent(wheel);f.frame(4);
    labor->citizens[0].medical_occupation_locks=0x2u;
    labor->citizens[0].active_labors[18]=labor->citizens[0].active_labors[19]=true;
    ++labor->labor_generation;f.frame(2);
    phase3Click(f,"##ModernUiLaborMatrix","医疗照护");f.frame(3);
    const auto [surg_x,surg_y]=cellPt(1000,1);
    brush(surg_x,surg_y,1);require(f.commands.empty(),"SURGERY occupation lock blocks row zero");
    const auto [diag_x,diag_y]=cellPt(1000,0);
    brush(diag_x,diag_y,1);
    const auto diagnose=single(CommandType::SetExpertLabor);
    require(diagnose.labor_id==18&&!diagnose.bool_arg&&diagnose.unit_ids==std::vector<int32_t>({1000}),
            "SURGEON leaves DIAGNOSE editable on the same citizen");
    phase3Click(f,"##ModernUiLaborMatrix","采掘石工");f.frame(3);
    const auto [mas_x,mas_y]=cellPt(1000,0);
    brush(mas_x,mas_y,1);require(f.commands.empty(),"auto managed MASON rejects expert click");
    brush(mas_x,mas_y,3);require(f.commands.empty(),"auto managed MASON rejects expert brush");
    phase3Click(f,"##ModernUiLaborMatrix","伐木木工");f.frame(3);
    labor->automatic_professions_disabled=true;++labor->labor_generation;f.frame(3);
    const auto [ro_cx,ro_cy]=cellPt(1000,0);
    brush(ro_cx,ro_cy,4);require(f.commands.empty(),"legacy automatic professions disabled makes expert brush read only");
    phase3Click(f,"##ModernUiLaborMatrix","劳动组矩阵");f.frame(3);
    f.commands.clear();phase3Click(f,"##LaborMatrixTbl_","仅选",{10000});f.frame(2);
    require(f.commands.empty(),"read only mode blocks group mode buttons");
    const auto [ro_mx,ro_my]=cellPt(1000,0);
    brush(ro_mx,ro_my,4);
    require(f.commands.empty(),"read only mode blocks group modes and membership");
    labor->automatic_professions_disabled=false;++labor->labor_generation;f.frame(3);
    const auto [u0x,u0y]=cellPt(1000,0);
    f.commands.clear();f.motion(u0x,u0y);require(f.button(u0x,u0y,true),"unfinished Miners brush starts");f.frame();
    require(f.commands.empty(),"unfinished brush has not committed");
    f.snapshot.in_dwarfmode_default=false;f.frame(2);
    require(f.commands.empty(),"forced close cancels unfinished brush without committing");
    f.button(u0x,u0y,false);f.frame(2);
    f.commands.clear();require(!f.button(u0x,u0y+40,true),"native submenu owns matrix area");
    require(!f.button(u0x,u0y+130,false),"native submenu owns brush release");f.frame(2);
    require(f.commands.empty(),"native submenu cannot issue labor commands");
    f.snapshot.in_dwarfmode_default=true;f.frame(3);phase3Click(f,"##ModernUiTopBar","职责");f.frame(3);
    phase3Click(f,"##ModernUiLaborMatrix","显示细分项(2)");f.frame(3);
    auto captureHdrTooltip=[&](int col_id) {
        const auto p=phase3Locate(f,"##LaborMatrixTbl_","##WdHdrSort",{col_id});
        f.motion(static_cast<int>(p.x),static_cast<int>(p.y));f.frame(2);
        ImGuiContextHook hook;hook.Type=ImGuiContextHookType_NewFramePost;
        hook.Callback=[](ImGuiContext*,ImGuiContextHook*){ImGui::LogToBuffer();GImGui->LogWindow=nullptr;};
        const auto id=ImGui::AddContextHook(GImGui,&hook);f.frame();ImGui::RemoveContextHook(GImGui,id);
        std::string txt=GImGui->LogBuffer.c_str();ImGui::LogFinish();return txt;
    };
    const std::string new_hdr=captureHdrTooltip(10003);
    const std::string legacy_hdr=captureHdrTooltip(10004);
    require(new_hdr.find("细·")!=std::string::npos&&new_hdr.find("chronicle-ui:CARPENTER")!=std::string::npos,
            "chronicle-ui: managed work detail renders with 细· prefix");
    require(legacy_hdr.find("细·")!=std::string::npos&&legacy_hdr.find("modern-ui:MASONRY")!=std::string::npos,
            "legacy modern-ui: managed work detail renders with 细· prefix");
    auto escape=[&](bool down) {
        SDL_Event e{};e.type=down?SDL_KEYDOWN:SDL_KEYUP;e.key.windowID=SDL_GetWindowID(f.window);
        e.key.keysym.sym=SDLK_ESCAPE;e.key.keysym.scancode=SDL_SCANCODE_ESCAPE;
        e.key.state=down?SDL_PRESSED:SDL_RELEASED;return f.frontend.processSdlEvent(e);
    };
    require(f.motion(500,300)&&f.frontend.wantCaptureMouse(),"reopened M2 owns its interior");
    require(escape(true),"Esc closes M2 and is consumed");require(escape(false),"closing Esc release remains paired");
    require(!f.motion(500,300)&&!f.frontend.wantCaptureMouse(),"Esc releases M2 hit rectangles before the next frame");
    require(!f.button(500,300,true),"zero-frame closed M2 passes mouse down through");
    require(!f.button(500,300,false),"zero-frame closed M2 passes mouse up through");f.frame(3);
    require(!escape(true)&&!escape(false),"Esc passes through while M2 is closed");

}
// Use ImGui's built-in debug locator to resolve widget IDs to actual rectangles.
// This keeps input tests independent of font metrics and responsive positioning.
ImGuiMemAllocFunc phase3Allocator;
void* phase3AllocatorData;
ImGuiContext* phase3Context;
void* phase3Alloc(size_t size,void*) {
    auto ptr=phase3Allocator(size,phase3AllocatorData);
    if(size==sizeof(ImGuiContext)) phase3Context=static_cast<ImGuiContext*>(ptr);
    return ptr;
}
ImGuiWindow* phase3Window(const char* part) {
    for(auto w: GImGui->Windows) if(w->Active && std::string(w->Name).find(part)!=std::string::npos) return w;
    std::string detail;
    for(auto w:GImGui->Windows) detail+=" "+std::string(w->Name)+(w->Active?"(active)":"(inactive)");
    throw std::runtime_error(std::string("missing active window: ")+part+"; display="+
        std::to_string(GImGui->IO.DisplaySize.x)+"x"+std::to_string(GImGui->IO.DisplaySize.y)+"; windows:"+detail);
}
ImVec2 phase3Locate(Fixture& f,const char* window,const char* label,std::initializer_list<int> ids) {
    auto w=phase3Window(window);ImGuiID seed=w->ChildId && (std::string(window).find("Table")!=std::string::npos || std::string(window).find("Grid")!=std::string::npos || std::string(window).find("Matrix")!=std::string::npos)?w->ChildId:w->ID;
    for(int id:ids) seed=ImHashData(&id,sizeof(id),seed);
    f.motion(0,0);
    GImGui->DebugLocateId=ImHashStr(label,0,seed);GImGui->DebugLocateFrames=2;
    f.frame();
    if(GImGui->DebugLocateId!=0) throw std::runtime_error(std::string("missing widget: ")+window+" / "+label);
    auto dl=ImGui::GetForegroundDrawList();
    require(dl->VtxBuffer.Size>=8,"locator must draw its rectangle");
    ImVec2 lo=dl->VtxBuffer[0].pos,hi=lo;
    for(int i=1;i<8;++i) {
        const auto p=dl->VtxBuffer[i].pos;lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);
        hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);
    }
    return {(lo.x+hi.x)*0.5f,(lo.y+hi.y)*0.5f};
}
void phase3Click(Fixture& f,const char* window,const char* label,std::initializer_list<int> ids) {
    const auto p=phase3Locate(f,window,label,ids);
    const int px=static_cast<int>(p.x),py=static_cast<int>(p.y);
    f.motion(px,py);require(f.button(px,py,true),"Phase3 widget down consumed");f.frame();
    require(f.button(px,py,false),"Phase3 widget up consumed");f.frame();
}
bool phase3Key(Fixture& f,SDL_Keycode key,bool down) {
    SDL_Event e{};e.type=down?SDL_KEYDOWN:SDL_KEYUP;e.key.windowID=SDL_GetWindowID(f.window);
    e.key.keysym.sym=key;e.key.keysym.scancode=SDL_GetScancodeFromKey(key);
    e.key.state=down?SDL_PRESSED:SDL_RELEASED;return f.frontend.processSdlEvent(e);
}
void phase3Panels(int width,int height) {
    Fixture f(width,height);
    // Layout and draw-list regression: keep the full window dimensions while
    // clipping raster work to a tiny target. Full pixels are covered by E2E.
    auto target_texture=SDL_CreateTexture(f.renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,1,1);
    require(target_texture&&SDL_SetRenderTarget(f.renderer,target_texture)==0,"small regression raster target");
    auto orders=std::make_shared<WorkOrdersSnapshot>();orders->orders_generation=1;
    orders->has_appointed_manager=orders->manager_has_office=true;orders->manager_name="Manager";
    orders->total_orders=5;orders->executing_count=orders->queued_count=orders->blocked_count=orders->waiting_count=orders->unvalidated_count=1;
    for(int i=0;i<5;++i) {
        auto& c=orders->orders.emplace_back();c.order_id=10+i;c.queue_index=i;c.title="Order "+std::to_string(i);
        c.amount_total=c.amount_left=10;c.board_state=static_cast<OrderBoardState>(i);c.active_job_count=1;
        c.compatible_workshop_ids={40};c.blocker_reason="Fixture diagnosis";
    }
    WorkshopOptionInfo compatible;compatible.building_id=40;compatible.display_name="Compatible";
    compatible.raw_type_key="Carpenters";orders->workshops.push_back(compatible);
    compatible.building_id=41;compatible.display_name="Incompatible";orders->workshops.push_back(compatible);
    auto military=std::make_shared<MilitarySnapshot>();military->military_generation=1;
    military->total_world_squads=23;military->fortress_group_id=8;military->routine_names={"Routine A","Routine B"};
    military->burrows.push_back({7,"Test Burrow"});
    auto& sq=military->squads.emplace_back();sq.squad_id=50;sq.display_name="Fortress Squad";sq.filled_positions=1;sq.total_positions=10;
    sq.craftable_missing_items=3;sq.equipped_slots=sq.pending_pickup_slots=sq.missing_slots=1;sq.routine_months.resize(2);
    auto& soldier=sq.soldiers.emplace_back();soldier.unit_id=100;soldier.display_name="Soldier";soldier.pos={10,11,12};
    for(int i=0;i<3;++i) {auto& slot=soldier.slots[i];slot.slot=static_cast<EquipSlotKind>(i);slot.state=static_cast<EquipSlotState>(i+1);
        slot.required_count=1;slot.assigned_count=i==2?0:1;slot.worn_count=i==0?1:0;slot.missing_count=i==2?1:0;
        slot.pending_item_pos={20,21,22};slot.craftable=true;}
    f.snapshot.orders=orders;f.snapshot.military=military;f.snapshot.labor=std::make_shared<LaborMatrixSnapshot>();
    ModConfig config; // Pixel coverage of CJK is exercised separately in chineseGlyphs.
    config.custom_font_path=testLatinFontPath();
    ImGuiMemFreeFunc free_fn;ImGui::GetAllocatorFunctions(&phase3Allocator,&free_fn,&phase3AllocatorData);
    ImGui::SetAllocatorFunctions(phase3Alloc,free_fn,phase3AllocatorData);f.init(config);
    ImGui::SetAllocatorFunctions(phase3Allocator,free_fn,phase3AllocatorData);ImGui::SetCurrentContext(phase3Context);f.frame(3);
    auto click=[&](const char* w,const char* label,std::initializer_list<int> ids=std::initializer_list<int>{}) {phase3Click(f,w,label,ids);};
    auto single=[&](CommandType type) -> UiCommand {
        if(f.commands.size()!=1||f.commands[0].type!=type) throw std::runtime_error("Phase3 command mismatch: expected "+std::to_string(static_cast<int>(type))+" count "+std::to_string(f.commands.size()));
        auto c=f.commands[0];f.commands.clear();return c;
    };
    auto active=[&](const char* name) {for(auto w:GImGui->Windows) if(w->Active&&std::string(w->Name)==name) return true;return false;};
    for(const auto label:{"职责","工单","军团","工单"}) {
        click("##ModernUiTopBar",label);f.frame(2);
        require(active("##ModernUiLaborMatrix")== (std::string(label)=="职责"),"M2 exclusive panel");
        require(active("##ModernUiWorkOrders")== (std::string(label)=="工单"),"M3 exclusive panel");
        require(active("##ModernUiMilitary")== (std::string(label)=="军团"),"M4 exclusive panel");
        require(f.motion(width/2,300)&&f.frontend.wantCaptureMouse(),"active Phase3 panel captures interior");
        for(int y=height-(std::string(label)=="职责"?28:62);y<height;y+=15) require(!f.motion(width/2,y)&&!f.frontend.wantCaptureMouse(),"native bottom guard stays usable");
    }
    for(const auto label:{"执行中 1","排队中 1","生产受阻 1","等待条件 1","未审批 1","全部 5"}) click("##ModernUiWorkOrders",label);
    click("M3QuickCreateBar","##QuickTplCombo");click("##Combo_00","木床维持 (保障床位)");
    click("M3QuickCreateBar","＋ 创建维持工单");require(single(CommandType::CreateQuickWorkOrder).order_amount_total>0,"quick template valid amount");
    click("M3OrdersTable","↓",{10});require(single(CommandType::ReorderWorkOrder).order_target_index==1,"move down exact target");
    click("M3OrdersTable","↑",{10});require(single(CommandType::ReorderWorkOrder).order_target_index==0,"move up exact target");
    auto source=phase3Locate(f,"M3OrdersTable",":: 1",{10});auto target=phase3Locate(f,"M3OrdersTable","Order 2",{12});
    const int sx=static_cast<int>(source.x),sy=static_cast<int>(source.y);
    const int tx=static_cast<int>(target.x),ty=static_cast<int>(target.y);
    f.motion(sx,sy);f.button(sx,sy,true);f.frame();
    f.motion(sx,sy+8);f.frame();f.motion(tx,ty);f.frame();
    require(f.commands.empty(),"reorder drag batches until release");f.button(tx,ty,false);f.frame(2);
    require(single(CommandType::ReorderWorkOrder).order_id==10,"drag reorders original order");
    click("M3OrdersTable","Order 0",{10});
    click("M3DetailPane","+5");require(single(CommandType::SetWorkOrderAmountAndFreq).order_amount_total==15,"amount optimistic edit");
    click("M3DetailPane","##DetailFreq");click("##Combo_00","每月");require(single(CommandType::SetWorkOrderAmountAndFreq).order_frequency==OrderFrequency::Monthly,"frequency edit");
    click("M3DetailPane","##DetailWorkshop");
    GImGui->DebugLocateId=phase3Window("##Combo_00")->GetID("Incompatible (#41)");GImGui->DebugLocateFrames=2;
    f.frame();require(GImGui->DebugLocateId!=0,"incompatible workshop must not be offered");GImGui->DebugLocateId=0;
    click("##Combo_00","Compatible (#40)");require(single(CommandType::SetWorkOrderWorkshop).workshop_id==40,"compatible workshop binding");
    click("M3DetailPane","挂起任务");require(single(CommandType::SetWorkOrderJobsSuspended).bool_arg,"suspend jobs");
    click("M3DetailPane","恢复任务");require(!single(CommandType::SetWorkOrderJobsSuspended).bool_arg,"resume jobs");
    click("M3DetailPane","重验条件");single(CommandType::RecheckWorkOrder);
    click("M3DetailPane","复制工单");single(CommandType::DuplicateWorkOrder);
    click("M3DetailPane","删除工单");single(CommandType::DeleteWorkOrder);
    // A frequency-only edit must preserve the full native int16 amount range.
    auto& large=orders->orders.back();large.amount_total=large.amount_left=32000;
    large.frequency=OrderFrequency::OneTime;++orders->orders_generation;f.frame(3);
    click("M3OrdersTable","Order 4",{14});
    click("M3DetailPane","##DetailFreq");click("##Combo_00","每月");
    const auto monthly=single(CommandType::SetWorkOrderAmountAndFreq);
    require(monthly.order_id==large.order_id&&monthly.order_amount_total==32000&&monthly.order_frequency==OrderFrequency::Monthly,
            "monthly-only edit preserves 32000 items exactly");
    large.amount_total=large.amount_left=0;
    large.frequency=OrderFrequency::OneTime;++orders->orders_generation;f.frame(3);
    click("M3DetailPane","##DetailFreq");click("##Combo_00","每月");
    const auto unlimited_monthly=single(CommandType::SetWorkOrderAmountAndFreq);
    require(unlimited_monthly.order_id==large.order_id&&unlimited_monthly.order_amount_total==0&&
            unlimited_monthly.order_frequency==OrderFrequency::Monthly,
            "monthly-only edit preserves native zero/unlimited amount exactly");
    OrderItemConditionView unknown;unknown.current_stock=-1;unknown.satisfied_hint=true;
    unknown.item_key="BED";unknown.compare_key="AtMost";unknown.compare_val=5;
    large.item_conditions.push_back(unknown);++orders->orders_generation;f.frame(2);
    phase3Locate(f,"M3DetailPane","##CondCard0");
    auto marker=ImGui::GetForegroundDrawList();ImRect card(marker->VtxBuffer[0].pos,marker->VtxBuffer[0].pos);
    for(int i=1;i<8;++i) card.Add(marker->VtxBuffer[i].pos);
    card.Expand(-2.0f);
    const auto condition_palette=applyTheme(config.theme,1);
    bool neutral=false,green=false;
    for(int i=0;i<ImGui::GetDrawData()->CmdListsCount;++i)
        for(const auto& v:ImGui::GetDrawData()->CmdLists[i]->VtxBuffer) if(card.Contains(v.pos)) {
            neutral|=v.col==condition_palette.col_info;green|=v.col==condition_palette.col_healthy;
        }
    require(neutral&&!green,"unknown stock renders a neutral marker without a green check");
    // Tooltip text is logged from the real render path.
    const auto card_center=card.GetCenter();
    f.motion(static_cast<int>(card_center.x),static_cast<int>(card_center.y));
    f.frame(2);
    ImGuiContextHook condition_hook;condition_hook.Type=ImGuiContextHookType_NewFramePost;
    condition_hook.Callback=[](ImGuiContext*,ImGuiContextHook*) {ImGui::LogToBuffer();GImGui->LogWindow=nullptr;};
    const auto condition_hook_id=ImGui::AddContextHook(GImGui,&condition_hook);
    f.frame();ImGui::RemoveContextHook(GImGui,condition_hook_id);
    const std::string condition_text=GImGui->LogBuffer.c_str();ImGui::LogFinish();
    require(condition_text.find("判定状态: 待核验")!=std::string::npos,"unknown stock tooltip says pending verification");
    large.title="制作木床";++orders->orders_generation;f.frame(2);
    for(const auto& [title,query]:std::array<std::pair<const char*,const char*>,4>{{
            {"制作木床","muchuang"},{"制作木床","mc"},{"制作盾牌","dunpai"},{"制作盾牌","dp"}}}) {
        large.title=title;++orders->orders_generation;f.frame(2);
        click("##ModernUiWorkOrders","##M3Search");
        SDL_Event text{};text.type=SDL_TEXTINPUT;text.text.windowID=SDL_GetWindowID(f.window);
        std::snprintf(text.text.text,sizeof(text.text.text),"%s",query);
        require(f.frontend.processSdlEvent(text),"M3 captures pinyin text input");f.frame(2);
        phase3Locate(f,"M3OrdersTable",title,{14});
        auto table=phase3Window("M3OrdersTable");
        int other_id=11;auto seed=ImHashData(&other_id,sizeof(other_id),table->ChildId);
        GImGui->DebugLocateId=ImHashStr("Order 1",0,seed);GImGui->DebugLocateFrames=2;
        f.frame();require(GImGui->DebugLocateId!=0,"pinyin search excludes unrelated orders");GImGui->DebugLocateId=0;
        click("##ModernUiWorkOrders","×##ClearSearch");f.frame(2);
        phase3Locate(f,"M3OrdersTable","Order 1",{11});
    }
    require(phase3Key(f,SDLK_ESCAPE,true)&&phase3Key(f,SDLK_ESCAPE,false),"Esc closes M3");f.frame(2);
    require(!f.motion(width/2,300),"closed M3 releases mouse");
    click("##ModernUiTopBar","军团");f.frame(2);
    ImGuiContextHook log_hook;log_hook.Type=ImGuiContextHookType_NewFramePost;
    log_hook.Callback=[](ImGuiContext*,ImGuiContextHook*) {ImGui::LogToBuffer();GImGui->LogWindow=nullptr;};
    const auto hook_id=ImGui::AddContextHook(GImGui,&log_hook);f.frame();ImGui::RemoveContextHook(GImGui,hook_id);
    const std::string rendered_header=GImGui->LogBuffer.c_str();ImGui::LogFinish();
    require(rendered_header.find("本要塞军团: 1 支")!=std::string::npos &&
            rendered_header.find("已过滤外部文明军团 22 支 / 世界共 23 支")!=std::string::npos,
            "M4 displays fortress-only and filtered external counts");
    click("M4BrushBar","训练");
    auto begin=phase3Locate(f,"M4RegimeGrid","##MonthCell",{50,0});auto end=phase3Locate(f,"M4RegimeGrid","##MonthCell",{50,11});end.x=std::min(end.x,static_cast<float>(width)-32.0f);
    const int bx=static_cast<int>(begin.x),by=static_cast<int>(begin.y);
    const int ex=static_cast<int>(end.x),ey=static_cast<int>(end.y);
    f.motion(bx,by);f.button(bx,by,true);f.frame(2);f.motion(ex,ey);f.frame(2);
    require(f.commands.empty(),"schedule brush batches all months");f.button(ex,ey,false);f.frame(2);
    auto command=single(CommandType::ApplySquadScheduleBrush);require(command.months_mask==0xfff&&command.squad_id==50&&command.schedule_duty==ScheduleDutyType::Train,"12 months emit one exact brush");
    for(auto cancel:{SDLK_ESCAPE,SDLK_F10}) {
        begin=phase3Locate(f,"M4RegimeGrid","##MonthCell",{50,0});
        const int cbx=static_cast<int>(begin.x),cby=static_cast<int>(begin.y);
        f.motion(cbx,cby);f.button(cbx,cby,true);f.frame();
        phase3Key(f,cancel,true);phase3Key(f,cancel,false);f.frame();f.button(cbx,cby,false);f.frame(2);
        require(!f.has(CommandType::ApplySquadScheduleBrush),"cancel never commits brush");f.commands.clear();
        if(cancel==SDLK_F10) {phase3Key(f,SDLK_F10,true);phase3Key(f,SDLK_F10,false);f.frame(2);f.commands.clear();}
        click("##ModernUiTopBar","军团");f.frame(2);
    }
    click("M4RegimeGrid","##CurRoutine",{50});click("##Combo_00","Routine B##CR1");require(single(CommandType::SetSquadRoutine).routine_idx==1,"active routine switch");
    click("##ModernUiMilitary","士兵装备缺口矩阵 (Assign & Gaps)");f.frame(2);
    // Check each cell's rim, excluding the summary counters and adjacent cells.
    const auto palette=applyTheme(config.theme,1);
    const ImU32 colors[]={palette.col_healthy,palette.col_warning,palette.col_crisis};
    for(int slot=0;slot<3;++slot) {
        phase3Locate(f,"M4EquipMatrix","##SlotBtn",{100,slot});
        auto debug=ImGui::GetForegroundDrawList();ImRect rect(debug->VtxBuffer[0].pos,debug->VtxBuffer[0].pos);
        for(int i=1;i<8;++i) rect.Add(debug->VtxBuffer[i].pos);
        rect.Expand(-2.5f);bool found=false;
        for(int i=0;i<ImGui::GetDrawData()->CmdListsCount;++i)
            for(const auto& v:ImGui::GetDrawData()->CmdLists[i]->VtxBuffer)
                found|=v.col==colors[slot]&&rect.Contains(v.pos);
        require(found,"each equipment cell renders its own semantic color");
    }
    // Fully covered in-flight gaps explain why replenish is disabled;
    // unsupported specs keep their own diagnosis and neither submits a command.
    auto& pending_slot=soldier.slots[2];
    pending_slot.craftable=false;
    for(bool in_flight:{true,false}) {
        pending_slot.item_summary=in_flight?"缺少 1 件装备（已在途生产）":"缺少 1 件装备";
        ++military->military_generation;f.frame(2);
        auto p=phase3Locate(f,"M4EquipMatrix","##SlotBtn",{100,2});
        const int px=static_cast<int>(p.x),py=static_cast<int>(p.y);
        f.motion(px,py);f.frame(2);
        const auto tooltip=phase3Window("##Tooltip");
        const ImU32 info=ImGui::ColorConvertFloat4ToU32(palette.info);
        bool has_info=false;
        for(const auto& v:tooltip->DrawList->VtxBuffer) has_info|=v.col==info;
        require(has_info==in_flight,"missing slot tooltip distinguishes in-flight output with info color");
        f.commands.clear();f.click(px,py);
        require(!f.has(CommandType::EnqueueMissingEquipOrders),"covered or unsupported slot cannot enqueue duplicates");
    }
    pending_slot.craftable=true;pending_slot.item_summary.clear();
    ++military->military_generation;f.frame(2);
    // Per-spec stock can be pending even when another spec is over-assigned.
    sq.ammo.spec_count=2;sq.ammo.total_quota=50;sq.ammo.total_assigned=50;
    for(int state=0;state<4;++state) {
        sq.ammo.total_missing=state==0?1:0;
        sq.ammo.total_assigned=state==1?25:50;
        sq.ammo.summary=state==2?"弹药 50 / 50（另有库内待领现货 25 支）":"弹药";
        ++military->military_generation;f.frame(2);
        const ImU32 expected=state==0?palette.col_crisis:state<3?palette.col_warning:palette.col_healthy;
        const auto ammo_window=phase3Window("M4AmmoCard");
        bool found=false,other=false;
        for(const auto& v:ammo_window->DrawList->VtxBuffer) {
            found|=v.col==expected;
            other|=v.col!=expected && (v.col==palette.col_crisis || v.col==palette.col_warning || v.col==palette.col_healthy);
        }
        require(found&&!other,"ammo quota renders crisis, pending stock warning, or healthy per coverage");
    }
    click("M4EquipMatrix","##SlotBtn",{100,1});require(single(CommandType::FocusCoord).target_coord.x==20,"pending item click focuses ground item");
    click("##ModernUiMilitary","一键补造本军团缺口装备 (3)");require(single(CommandType::EnqueueMissingEquipOrders).squad_id==50,"one click replenish");
    click("M4ReplenishBanner","前往工单面板查看 →");
    require(f.motion(width/2,300)&&f.frontend.wantCaptureMouse(),"M4 to M3 has no interaction hole");
    require(active("##ModernUiWorkOrders"),"M4 renders M3 in same frame as the jump");
    f.frame();require(!active("##ModernUiMilitary"),"M4 stays closed after the jump");
    SDL_SetRenderTarget(f.renderer,nullptr);SDL_DestroyTexture(target_texture);
}

void phase4SpatialOverlay() {
    // 1. 验证 Phase 4 新增词表与拼音表覆盖
    {
        I18nManager i18n;
        i18n.loadAll(MODERN_UI_SOURCE_DIR, "", MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json");
        require(plainAnnouncementText("[C:7:0:1]A Dwarven Outpost[C:7:0:0][B]Strike the earth!") ==
                "A Dwarven Outpost\n\nStrike the earth!", "announcement colors and paragraph breaks render as readable text");
        require(plainAnnouncementText("[[B]] [literal] [C:broken] [unfinished") ==
                "[B] [literal] [C:broken] [unfinished", "literal brackets and unknown tags are preserved");
        require(i18n.translateTerm("bars_blocks", GlossaryMode::GlossaryLookup) == "锭块砖石", "stockpile category translation");
        require(i18n.translateTerm("armor", GlossaryMode::GlossaryLookup) == "护甲", "stockpile armor category exact translation");
        require(i18n.translateTerm("ARMOR", GlossaryMode::GlossaryLookup) == "护甲穿戴", "skill ARMOR exact translation preserved");
        require(i18n.translateTerm("Dormitory", GlossaryMode::GlossaryLookup) == "集体宿舍", "civzone Dormitory translation");
        require(i18n.translateTerm("INN_TAVERN", GlossaryMode::GlossaryLookup) == "旅店酒馆", "abstract building INN_TAVERN translation");
        require(matchesTextOrPinyin("垃圾倾倒区", "qd") && matchesTextOrPinyin("垃圾倾倒区", "qingdao"), "pinyin covers 倾倒");
        require(matchesTextOrPinyin("神龛", "sk") && matchesTextOrPinyin("神龛", "shenkan"), "pinyin covers 神龛");
        require(matchesTextOrPinyin("牧场围栏", "wl") && matchesTextOrPinyin("纸张卷轴", "jz"), "pinyin covers 围栏/卷轴");
        require(matchesTextOrPinyin("钱币", "qb") && matchesTextOrPinyin("要塞主堡", "yszb"), "pinyin covers 钱币/要塞主堡");
    }

    auto runForResolution = [](int width, int height) {
        Fixture f(width, height);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "phase4 small raster target");

        f.snapshot.labor = std::make_shared<LaborMatrixSnapshot>();
        f.snapshot.orders = std::make_shared<WorkOrdersSnapshot>();
        f.snapshot.military = std::make_shared<MilitarySnapshot>();

        auto ov = std::make_shared<OverlaySnapshot>();
        ov->overlay_generation = 1;
        ov->isolated_stockpile_count = 1;
        ov->hospital_zone_count = 1;

        // 储藏区 1：回字形挖空不规则 spans（中心 (110, 210) 被擦除留空）
        {
            StockpileOverlayItem sp{};
            sp.building_id = 501;
            sp.stockpile_number = 1;
            sp.display_name = "粮食库 #1";
            sp.primary_category_key = "food";
            sp.z = 50;
            sp.x1 = 109; sp.y1 = 209; sp.x2 = 111; sp.y2 = 211;
            sp.center = {110, 210, 50}; // 位于挖空洞内，测试回退至可见有效 span 锚点
            sp.spans = {{209, 109, 111}, {210, 109, 109}, {210, 111, 111}, {211, 109, 111}};
            sp.total_tiles = 8;
            sp.occupied_tiles = 7;
            sp.barrel_count = 3; sp.max_barrels = 5;
            sp.bin_count = 1; sp.max_bins = 2;
            sp.wheelbarrow_count = 1; sp.max_wheelbarrows = 1;
            ov->stockpiles.push_back(std::move(sp));
        }

        // 储藏区 2：开启 use_links_only 且无输入源（断链告警）
        {
            StockpileOverlayItem sp{};
            sp.building_id = 502;
            sp.stockpile_number = 2;
            sp.display_name = "孤立锭块库";
            sp.primary_category_key = "bars_blocks";
            sp.z = 50;
            sp.x1 = 117; sp.y1 = 212; sp.x2 = 119; sp.y2 = 213;
            sp.center = {118, 212, 50};
            sp.spans = {{212, 117, 119}, {213, 117, 119}};
            sp.total_tiles = 6;
            sp.occupied_tiles = 6;
            sp.use_links_only = true;
            sp.isolated_links_only_warning = true;
            ov->stockpiles.push_back(std::move(sp));
        }

        // 区域 1：医院（含半轴线 current=7500 < desired=15000, unit_scale=15000 缺口告警）
        {
            CivzoneOverlayItem hz{};
            hz.building_id = 601;
            hz.zone_num = 1;
            hz.location_id = 10;
            hz.display_name = "山腹医院";
            hz.zone_type_key = "MeetingHall";
            hz.location_type_key = "HOSPITAL";
            hz.active = true;
            hz.z = 50;
            hz.x1 = 113; hz.y1 = 214; hz.x2 = 115; hz.y2 = 215;
            hz.center = {114, 214, 50};
            hz.spans = {{214, 113, 115}, {215, 113, 115}};
            hz.total_tiles = 6;
            hz.room_furniture_count = 10;
            hz.is_hospital = true;
            hz.hospital.location_id = 10;
            hz.hospital.display_name = "山腹医院";
            hz.hospital.beds = 4;
            hz.hospital.tables = 2;
            hz.hospital.traction_benches = 1;
            hz.hospital.containers = 3;
            hz.hospital.splints = {5, 5, 1};
            hz.hospital.thread = {7500, 15000, 15000}; // 半轴线：必须判缺口！
            hz.hospital.cloth = {20000, 10000, 10000};
            hz.hospital.crutches = {5, 5, 1};
            hz.hospital.powder = {300, 150, 150};
            hz.hospital.buckets = {3, 2, 1};
            hz.hospital.soap = {300, 150, 150};
            ov->zones.push_back(std::move(hz));
        }

        // 区域 2：普通卧室
        {
            CivzoneOverlayItem bz{};
            bz.building_id = 602;
            bz.zone_num = 2;
            bz.display_name = "矿工卧室";
            bz.zone_type_key = "Bedroom";
            bz.active = true;
            bz.z = 50;
            bz.x1 = 120; bz.y1 = 208; bz.x2 = 122; bz.y2 = 209;
            bz.center = {121, 208, 50};
            bz.spans = {{208, 120, 122}, {209, 120, 122}};
            bz.total_tiles = 6;
            bz.owner_name = "Urist McMiner";
            ov->zones.push_back(std::move(bz));
        }

        // 覆盖全部 6 类 SupplyLinkKind（含同层曲线 + 跨 Z 下行 Z-2 + 跨 Z 上行 Z+3）
        ov->links.push_back({501, 502, {109, 209, 50}, {118, 212, 50}, "粮食库 #1", "孤立锭块库", SupplyLinkKind::PileToPile, 0});
        ov->links.push_back({501, 701, {111, 209, 50}, {115, 209, 50}, "粮食库 #1", "酿酒坊", SupplyLinkKind::PileToWorkshop, 0});
        ov->links.push_back({701, 502, {115, 209, 50}, {117, 212, 50}, "酿酒坊", "孤立锭块库", SupplyLinkKind::WorkshopToPile, 0});
        ov->links.push_back({801, 501, {107, 213, 50}, {109, 211, 50}, "1号货运站", "粮食库 #1", SupplyLinkKind::HaulingGive, 0});
        ov->links.push_back({501, 802, {111, 211, 50}, {114, 211, 50}, "粮食库 #1", "2号货运站", SupplyLinkKind::HaulingTake, 0});
        ov->links.push_back({901, 503, {112, 211, 50}, {125, 222, 48}, "矿车倾倒站", "地下矿仓", SupplyLinkKind::TrackStopDump, -2});
        ov->links.push_back({504, 502, {130, 230, 53}, {116, 211, 50}, "地表木场", "孤立锭块库", SupplyLinkKind::PileToPile, -3});

        f.snapshot.overlay = ov;
        f.snapshot.viewport.window_x = 100;
        f.snapshot.viewport.window_y = 200;
        f.snapshot.viewport.window_z = 50;
        f.snapshot.viewport.origin_x = 0;
        f.snapshot.viewport.origin_y = 0;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 28;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.logical_w = width;
        f.snapshot.viewport.logical_h = height;

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        auto active = [&](const char* name) {
            for (auto w : GImGui->Windows) {
                if (w->Active && std::string(w->Name) == name) return true;
            }
            return false;
        };
        auto single = [&](CommandType type) -> UiCommand {
            require(f.commands.size() == 1 && f.commands[0].type == type, "phase4 exact single command");
            auto cmd = f.commands[0];
            f.commands.clear();
            return cmd;
        };

        // 2. 点击顶栏「图层」按钮开启 M5 空间叠层
        require(!active("##ModernUiSpatialCanvas") && !active("##ModernUiSpatialBar"), "M5 initially closed");
        phase3Click(f, "##ModernUiTopBar", "图层");
        f.frame(2);
        require(active("##ModernUiSpatialCanvas") && active("##ModernUiSpatialBar"), "top bar 图层 button opens M5");
        require(active("##M5CrossZBadge_0") && active("##M5CrossZBadge_1"), "cross-Z jump badges active");

        // 验证多缩放因子（含非 4 倍数 110）零断言异常稳定渲染
        for (int32_t zoom : {64, 110, 128, 192}) {
            f.snapshot.viewport.viewport_zoom_factor = zoom;
            f.frame(2);
            require(active("##ModernUiSpatialCanvas"), "M5 renders cleanly at all zoom factors");
        }
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.frame(2);

        // 验证医院半轴线 (7500/15000) 必须以缺口警告色绘制，而非全绿达标
        const auto palette = applyTheme(config.theme, 1.0f);
        const auto canvas_win = phase3Window("##ModernUiSpatialCanvas");
        bool has_crisis = false, has_warning = false;
        for (const auto& v : canvas_win->DrawList->VtxBuffer) {
            has_crisis |= (v.col == palette.col_crisis);
            has_warning |= (v.col == palette.col_warning);
        }
        require(has_crisis && has_warning, "hospital half-spool shortage and isolated stockpile render crisis/warning colors");

        // 3. 鼠标零阻挡透传红线测试：储藏区有效格、挖空洞格、医院格与曲线区域均必须 100% 透传！
        auto checkMapPassThrough = [&](int32_t wx, int32_t wy, bool expect_hover_card, const char* tag) {
            float lx = 0.0f, ly = 0.0f;
            bool in_bounds = false;
            require(ViewportProjector::worldXYToLogicalCenter(f.snapshot.viewport, wx, wy, lx, ly, &in_bounds) && in_bounds,
                    "test tile must be in viewport");
            const int mx = static_cast<int>(lx);
            const int my = static_cast<int>(ly);
            require(!f.motion(mx, my) && !f.frontend.wantCaptureMouse(), tag);
            f.frame(2);
            require(!f.frontend.wantCaptureMouse(), tag);
            require(active("##ModernUiSpatialHover") == expect_hover_card, tag);
            require(!f.button(mx, my, true), tag);
            require(!f.frontend.wantCaptureMouse(), tag);
            require(!f.button(mx, my, false), tag);
            f.frame();
        };
        checkMapPassThrough(109, 209, true, "stockpile valid span tile passes mouse through and shows hover card");
        checkMapPassThrough(110, 210, false, "stockpile erased hole tile passes mouse through without false hover");
        checkMapPassThrough(114, 214, true, "hospital tile passes mouse through and shows hover card");
        checkMapPassThrough(113, 209, false, "supply curve midpoint passes mouse through");

        // 4. 点击 M5 悬浮控制条「断链储藏区 (1)」与「定位医院」必须被捕获并产出精确 FocusCoord
        f.commands.clear();
        phase3Click(f, "##ModernUiSpatialBar", "断链储藏区 (1)");
        {
            const auto cmd = single(CommandType::FocusCoord);
            require(cmd.target_coord.x == 118 && cmd.target_coord.y == 212 && cmd.target_coord.z == 50,
                    "isolated stockpile button focuses exact center");
        }
        phase3Click(f, "##ModernUiSpatialBar", "定位医院");
        {
            const auto cmd = single(CommandType::FocusCoord);
            require(cmd.target_coord.x == 114 && cmd.target_coord.y == 214 && cmd.target_coord.z == 50,
                    "locate hospital button focuses exact hospital center");
        }

        // 5. 点击跨 Z 层跳转徽章必须被捕获并产出对端 Z 层 FocusCoord
        phase3Click(f, "##M5CrossZBadge_0", "-> Z-2");
        {
            const auto cmd = single(CommandType::FocusCoord);
            require(cmd.target_coord.x == 125 && cmd.target_coord.y == 222 && cmd.target_coord.z == 48,
                    "outgoing cross-Z badge focuses Z-2 destination");
        }
        phase3Click(f, "##M5CrossZBadge_1", "<- Z+3");
        {
            const auto cmd = single(CommandType::FocusCoord);
            require(cmd.target_coord.x == 130 && cmd.target_coord.y == 230 && cmd.target_coord.z == 53,
                    "incoming cross-Z badge focuses Z+3 source");
        }

        // 6. 打开 M2/M3/M4 模态面板时自动挂起 M5 绘制与徽章命中，按 Esc 关闭模态后自动恢复 M5！
        for (const auto modal_btn : {"职责", "工单", "军团"}) {
            phase3Click(f, "##ModernUiTopBar", modal_btn);
            f.frame(2);
            require(!active("##ModernUiSpatialCanvas") && !active("##ModernUiSpatialBar") && !active("##M5CrossZBadge_0"),
                    "modal panel suspends M5 canvas, toolbar, and cross-Z badges");
            require(phase3Key(f, SDLK_ESCAPE, true) && phase3Key(f, SDLK_ESCAPE, false),
                    "Esc closes modal panel without closing M5");
            f.frame(2);
            require(active("##ModernUiSpatialCanvas") && active("##ModernUiSpatialBar") && active("##M5CrossZBadge_0"),
                    "closing modal panel automatically resumes M5 overlay");
        }

        // 7. 通过顶栏「图层」再次点击关闭 M5
        phase3Click(f, "##ModernUiTopBar", "图层");
        f.frame(2);
        require(!active("##ModernUiSpatialCanvas") && !active("##ModernUiSpatialBar") && !active("##M5CrossZBadge_0"),
                "clicking 图层 again closes M5 overlay");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    };

    runForResolution(1280, 800);
    runForResolution(1920, 1080);

    // 8. Astra High 2 专项回归：同一地图格多枚跨 Z 徽章在底边 / 右下角钳位时严禁重叠且均独立可点
    {
        constexpr int width = 1280;
        constexpr int height = 800;
        Fixture f(width, height);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "phase4 badge clamp target");

        f.snapshot.labor = std::make_shared<LaborMatrixSnapshot>();
        f.snapshot.orders = std::make_shared<WorkOrdersSnapshot>();
        f.snapshot.military = std::make_shared<MilitarySnapshot>();

        auto ov = std::make_shared<OverlaySnapshot>();
        ov->overlay_generation = 1;
        // 靠近安全画布底边 (y = 222 -> logical_y = 22*32 + 16 = 720, safe_bottom = 800 - 62 = 738)
        ov->links.push_back({911, 511, {112, 222, 50}, {125, 210, 48}, "底边起点", "地下目标A", SupplyLinkKind::TrackStopDump, -2});
        ov->links.push_back({912, 512, {112, 222, 50}, {126, 210, 48}, "底边起点", "地下目标B", SupplyLinkKind::TrackStopDump, -2});

        f.snapshot.overlay = ov;
        f.snapshot.viewport.window_x = 100;
        f.snapshot.viewport.window_y = 200;
        f.snapshot.viewport.window_z = 50;
        f.snapshot.viewport.origin_x = 0;
        f.snapshot.viewport.origin_y = 0;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 28;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.logical_w = width;
        f.snapshot.viewport.logical_h = height;

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        phase3Click(f, "##ModernUiTopBar", "图层");
        f.frame(2);

        const float scale = static_cast<float>(config.ui_scale);
        const float top_bar_h = M1Hud::topBarHeight(ImVec2(static_cast<float>(width), static_cast<float>(height)), config.ui_scale);
        const float safe_bottom = static_cast<float>(height) - 62.0f * scale;

        auto rectsOverlapStrict = [](const ImRect& a, const ImRect& b) {
            return a.Min.x < b.Max.x && a.Max.x > b.Min.x && a.Min.y < b.Max.y && a.Max.y > b.Min.y;
        };
        auto checkBadgeGroup = [&](const std::vector<const char*>& win_names,
                                   const std::vector<WorldCoord>& expected_targets,
                                   const char* tag) {
            require(win_names.size() == expected_targets.size(), "badge test size mismatch");
            std::vector<ImRect> rects;
            rects.reserve(win_names.size());
            for (const char* wname : win_names) {
                ImGuiWindow* w = phase3Window(wname);
                const ImRect r = w->Rect();
                require(r.Max.x > r.Min.x && r.Max.y > r.Min.y, tag);
                require(r.Min.x >= 0.0f && r.Min.y >= top_bar_h &&
                        r.Max.x <= static_cast<float>(width) && r.Max.y <= safe_bottom,
                        tag);
                rects.push_back(r);
            }
            for (size_t i = 0; i < rects.size(); ++i) {
                for (size_t j = i + 1; j < rects.size(); ++j) {
                    require(!rectsOverlapStrict(rects[i], rects[j]), tag);
                }
            }
            for (size_t i = 0; i < rects.size(); ++i) {
                const int cx = static_cast<int>(std::lround(0.5f * (rects[i].Min.x + rects[i].Max.x)));
                const int cy = static_cast<int>(std::lround(0.5f * (rects[i].Min.y + rects[i].Max.y)));
                f.commands.clear();
                f.click(cx, cy);
                require(f.commands.size() == 1 && f.commands[0].type == CommandType::FocusCoord, tag);
                const auto& got = f.commands[0].target_coord;
                const auto& exp = expected_targets[i];
                require(got.x == exp.x && got.y == exp.y && got.z == exp.z, tag);
            }
        };

        checkBadgeGroup(
            {"##M5CrossZBadge_0", "##M5CrossZBadge_1"},
            {{125, 210, 48}, {126, 210, 48}},
            "bottom-edge dual cross-Z badges stay in safe canvas, never overlap, and focus distinct targets");

        // 右下角 (x = 139 -> logical_x = 1264, y = 222 -> logical_y = 720) 同格 3 枚跨 Z 徽章
        auto ov_corner = std::make_shared<OverlaySnapshot>();
        ov_corner->overlay_generation = 2;
        ov_corner->links.push_back({921, 521, {139, 222, 50}, {135, 222, 48}, "右下角起点", "角目标1", SupplyLinkKind::TrackStopDump, -2});
        ov_corner->links.push_back({922, 522, {139, 222, 50}, {136, 222, 48}, "右下角起点", "角目标2", SupplyLinkKind::TrackStopDump, -2});
        ov_corner->links.push_back({923, 523, {139, 222, 50}, {137, 222, 53}, "右下角起点", "角目标3", SupplyLinkKind::PileToPile, 3});
        f.snapshot.overlay = ov_corner;
        f.frame(2);

        checkBadgeGroup(
            {"##M5CrossZBadge_0", "##M5CrossZBadge_1", "##M5CrossZBadge_2"},
            {{135, 222, 48}, {136, 222, 48}, {137, 222, 53}},
            "bottom-right corner triple cross-Z badges stay in safe canvas, never overlap, and focus distinct targets");

        // 9. 场景 A：左下选中单位速查卡激活 + 左下底边双跨 Z 徽章（严禁落入速查卡矩形，点击必须产出精确 FocusCoord）
        {
            f.snapshot.selected_unit = {};
            f.snapshot.selected_unit.present = true;
            f.snapshot.selected_unit.unit_id = 7001;
            f.snapshot.selected_unit.display_name = "Urist McHauler";
            f.snapshot.selected_unit.raw_profession = "Miner";
            f.snapshot.selected_unit.current_job = "Haul Stone";
            f.snapshot.selected_unit.pos = {102, 220, 50};
            f.snapshot.selected_unit.stress = 1200;
            f.snapshot.selected_unit.stress_tier = 2;
            f.snapshot.selected_unit.hungry = true;
            f.snapshot.selected_unit.thirsty = true;
            f.snapshot.selected_unit.injured = true;
            f.snapshot.selected_unit.top_skills = {{"MINING", 12}, {"MASONRY", 9}, {"CARPENTRY", 7}};

            auto ov_card = std::make_shared<OverlaySnapshot>();
            ov_card->overlay_generation = 3;
            // (103, 221) -> logical (112, 688)，位于左下选中单位速查卡覆盖区域内
            ov_card->links.push_back({931, 531, {103, 221, 50}, {125, 210, 48}, "左下起点", "左下目标A", SupplyLinkKind::TrackStopDump, -2});
            ov_card->links.push_back({932, 532, {103, 221, 50}, {126, 210, 48}, "左下起点", "左下目标B", SupplyLinkKind::TrackStopDump, -2});
            f.snapshot.overlay = ov_card;
            f.frame(2);

            const ImRect selected_rect = phase3Window("##ModernUiSelectedCard")->Rect();
            require(selected_rect.Max.x > selected_rect.Min.x && selected_rect.Max.y > selected_rect.Min.y,
                    "scenario A selected unit card active");
            for (const char* wname : {"##M5CrossZBadge_0", "##M5CrossZBadge_1"}) {
                const ImRect br = phase3Window(wname)->Rect();
                require(!rectsOverlapStrict(br, selected_rect),
                        "scenario A cross-Z badge must not overlap selected unit card");
            }
            checkBadgeGroup(
                {"##M5CrossZBadge_0", "##M5CrossZBadge_1"},
                {{125, 210, 48}, {126, 210, 48}},
                "scenario A dual cross-Z badges avoid selected unit card and focus exact targets");
        }

        // 10. 场景 B：右侧多条警报栈激活 + 右上跨 Z 徽章（严禁落入警报栈并误触发警报坐标跳转）
        {
            f.snapshot.selected_unit = {};
            f.snapshot.alerts.clear();
            for (int i = 0; i < 5; ++i) {
                AlertItem al{};
                al.report_id = 200 + i;
                al.severity = (i == 0) ? AlertSeverity::Crisis : AlertSeverity::Warning;
                al.raw_text = "Alert stack obstacle entry " + std::to_string(i);
                al.pos = {103, 205, 50};
                al.year = 105;
                f.snapshot.alerts.push_back(std::move(al));
            }

            auto ov_alert = std::make_shared<OverlaySnapshot>();
            ov_alert->overlay_generation = 4;
            // (101, 204) -> logical (48, 144)，位于左侧警报图标栏覆盖区域内
            ov_alert->links.push_back({941, 541, {101, 204, 50}, {125, 210, 48}, "左上起点", "地下矿仓", SupplyLinkKind::TrackStopDump, -2});
            f.snapshot.overlay = ov_alert;
            f.frame(2);

            const ImRect alert_stack = phase3Window("##ModernUiAlertStack")->Rect();
            const ImRect alert_scroll = phase3Window("##AlertScroll")->Rect();
            const ImRect badge_rect = phase3Window("##M5CrossZBadge_0")->Rect();
            require(!rectsOverlapStrict(badge_rect, alert_stack) && !rectsOverlapStrict(badge_rect, alert_scroll),
                    "scenario B cross-Z badge must not overlap alert stack");
            checkBadgeGroup(
                {"##M5CrossZBadge_0"},
                {{125, 210, 48}},
                "scenario B cross-Z badge avoids alert stack and focuses exact cross-Z target");
        }

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }

    // 11. Astra High 复核反例专项回归：高缩放窄高屏 @ 200% 缩放（随顶栏双行浮岛高度 88*scale 同步平移 +40px），
    //     左下选中单位速查卡 + 5 条警报同时显示，双跨 Z 徽章必须精准落入悬浮工具栏与速查卡之间的合法空隙，
    //     满足安全间距零重叠且均独立可点
    for (const int height : {840, 816, 815}) {
        constexpr int width = 1280;
        Fixture f(width, height);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "phase4 200% scale target");

        f.snapshot.labor = std::make_shared<LaborMatrixSnapshot>();
        f.snapshot.orders = std::make_shared<WorkOrdersSnapshot>();
        f.snapshot.military = std::make_shared<MilitarySnapshot>();

        f.snapshot.selected_unit = {};
        f.snapshot.selected_unit.present = true;
        f.snapshot.selected_unit.unit_id = 7002;
        f.snapshot.selected_unit.display_name = "Urist McHauler";
        f.snapshot.selected_unit.raw_profession = "Miner";
        f.snapshot.selected_unit.current_job = "Haul Stone";
        f.snapshot.selected_unit.pos = {104, 211, 50};
        f.snapshot.selected_unit.stress = 1200;
        f.snapshot.selected_unit.stress_tier = 2;
        f.snapshot.selected_unit.hungry = true;
        f.snapshot.selected_unit.thirsty = true;
        f.snapshot.selected_unit.injured = true;
        f.snapshot.selected_unit.top_skills = {{"MINING", 12}, {"MASONRY", 9}, {"CARPENTRY", 7}};

        f.snapshot.alerts.clear();
        for (int i = 0; i < 5; ++i) {
            AlertItem al{};
            al.report_id = 300 + i;
            al.severity = (i == 0) ? AlertSeverity::Crisis : AlertSeverity::Warning;
            al.raw_text = "Alert stack obstacle entry " + std::to_string(i);
            al.pos = {103, 205, 50};
            al.year = 105;
            f.snapshot.alerts.push_back(std::move(al));
        }

        auto ov = std::make_shared<OverlaySnapshot>();
        ov->overlay_generation = 1;
        // (104, 211) 对应逻辑像素区域 [128, 160) × [352, 384)，覆盖 (128, 380)
        ov->links.push_back({951, 551, {104, 211, 50}, {100, 210, 48}, "左下起点", "地下目标1", SupplyLinkKind::TrackStopDump, -2});
        ov->links.push_back({952, 552, {104, 211, 50}, {101, 210, 48}, "左下起点", "地下目标2", SupplyLinkKind::TrackStopDump, -2});
        f.snapshot.overlay = ov;

        f.snapshot.viewport.window_x = 100;
        f.snapshot.viewport.window_y = 200;
        f.snapshot.viewport.window_z = 50;
        f.snapshot.viewport.origin_x = 0;
        f.snapshot.viewport.origin_y = 0;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 28;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.logical_w = width;
        f.snapshot.viewport.logical_h = height;

        ModConfig config;
        config.ui_scale = 2.0f;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        phase3Click(f, "##ModernUiTopBar", "图层");
        f.frame(2);

        const float scale = static_cast<float>(config.ui_scale);
        const float gap = 2.0f * scale;
        const float top_bar_h = M1Hud::topBarHeight(ImVec2(static_cast<float>(width), static_cast<float>(height)), config.ui_scale);
        const float safe_bottom = static_cast<float>(height) - 62.0f * scale;

        auto rectsOverlapWithGap = [](const ImRect& a, const ImRect& b, float g) {
            return a.Min.x < b.Max.x + g && a.Max.x + g > b.Min.x &&
                   a.Min.y < b.Max.y + g && a.Max.y + g > b.Min.y;
        };

        const ImRect top_bar_rect = phase3Window("##ModernUiTopBar")->Rect();
        const ImRect spatial_bar_rect = phase3Window("##ModernUiSpatialBar")->Rect();
        const ImRect selected_rect = phase3Window("##ModernUiSelectedCard")->Rect();
        const ImRect alert_stack_rect = phase3Window("##ModernUiAlertStack")->Rect();
        const ImRect alert_scroll_rect = phase3Window("##AlertScroll")->Rect();
        const std::array<ImRect, 5> hud_rects = {
            top_bar_rect, spatial_bar_rect, selected_rect, alert_stack_rect, alert_scroll_rect
        };

        const std::array<const char*, 2> badge_names = {"##M5CrossZBadge_0", "##M5CrossZBadge_1"};
        const std::array<WorldCoord, 2> expected_targets = {{{100, 210, 48}, {101, 210, 48}}};
        std::array<ImRect, 2> badge_rects{};

        for (size_t i = 0; i < badge_names.size(); ++i) {
            const ImRect br = phase3Window(badge_names[i])->Rect();
            require(br.Max.x > br.Min.x && br.Max.y > br.Min.y, "200% scale cross-Z badge active");
            require(br.Min.x >= 0.0f && br.Min.y >= top_bar_h &&
                    br.Max.x <= static_cast<float>(width) && br.Max.y <= safe_bottom,
                    "200% scale cross-Z badge stays inside safe canvas");
            require(br.Min.y >= spatial_bar_rect.Max.y + gap && br.Max.y + gap <= selected_rect.Min.y,
                    "200% scale cross-Z badge fits in the gap between spatial toolbar and selected unit card");
            for (const auto& hr : hud_rects) {
                require(!rectsOverlapWithGap(br, hr, gap), "200% scale cross-Z badge has zero overlap with all HUD windows");
            }
            badge_rects[i] = br;
        }
        require(!rectsOverlapWithGap(badge_rects[0], badge_rects[1], gap),
                "200% scale dual cross-Z badges have zero overlap with each other");

        for (size_t i = 0; i < badge_rects.size(); ++i) {
            const int cx = static_cast<int>(std::lround(0.5f * (badge_rects[i].Min.x + badge_rects[i].Max.x)));
            const int cy = static_cast<int>(std::lround(0.5f * (badge_rects[i].Min.y + badge_rects[i].Max.y)));
            f.commands.clear();
            f.click(cx, cy);
            require(f.commands.size() == 1 && f.commands[0].type == CommandType::FocusCoord,
                    "200% scale cross-Z badge click emits exact single FocusCoord");
            const auto& got = f.commands[0].target_coord;
            const auto& exp = expected_targets[i];
            require(got.x == exp.x && got.y == exp.y && got.z == exp.z,
                    "200% scale cross-Z badge focuses distinct target coordinate");
        }

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }

    // 12. 全画布障碍物满载场景：传入覆盖整个可用画布的 blocked_hud_rects 时，跨 Z 徽章必须安全跳过（0 枚徽章命中框，不回退重叠绘制）
    {
        ImGuiContext* prev_ctx = ImGui::GetCurrentContext();
        ImGuiContext* ctx = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280.0f, 775.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.Fonts->AddFontDefault();
        io.Fonts->Build();

        ModConfig config{};
        config.ui_scale = 2.0f;
        const float scale = static_cast<float>(config.ui_scale);
        const float top_bar_h = M1Hud::topBarHeight(io.DisplaySize, scale);
        const float safe_bottom = io.DisplaySize.y - 62.0f * scale;
        const ThemePalette palette = applyTheme(config.theme, scale);
        I18nManager i18n;

        FortressSnapshot snap{};
        snap.world_loaded = true;
        snap.map_loaded = true;
        snap.in_dwarfmode_default = true;
        snap.viewport.window_x = 100;
        snap.viewport.window_y = 200;
        snap.viewport.window_z = 50;
        snap.viewport.origin_x = 0;
        snap.viewport.origin_y = 0;
        snap.viewport.map_dim_x = 40;
        snap.viewport.map_dim_y = 28;
        snap.viewport.viewport_zoom_factor = 128;
        snap.viewport.logical_w = 1280;
        snap.viewport.logical_h = 775;

        auto ov = std::make_shared<OverlaySnapshot>();
        ov->overlay_generation = 1;
        ov->links.push_back({961, 561, {104, 211, 50}, {100, 210, 48}, "满载起点", "目标1", SupplyLinkKind::TrackStopDump, -2});
        ov->links.push_back({962, 562, {104, 211, 50}, {101, 210, 48}, "满载起点", "目标2", SupplyLinkKind::TrackStopDump, -2});
        snap.overlay = ov;

        M5SpatialOverlay overlay;
        overlay.setOpen(true);

        auto runFullCanvasCheck = [&](const std::vector<OverlayHitRect>& blocked) {
            std::vector<OverlayHitRect> interactive;
            std::vector<UiCommand> cmds;
            ImGui::NewFrame();
            overlay.renderControlsAndHover(
                io.DisplaySize, top_bar_h, scale, false, snap, config, i18n, palette,
                blocked, interactive, cmds);
            ImGui::Render();
            return interactive;
        };

        // 对照：无阻塞时产出 1 个悬浮工具栏 + 2 枚跨 Z 徽章（共 3 个交互框）
        const auto unblocked_rects = runFullCanvasCheck({});
        require(unblocked_rects.size() == 3, "unblocked canvas renders toolbar plus 2 cross-Z badges");

        // 满载：覆盖整个可用画布的 blocked_hud_rects 仅保留 1 个悬浮工具栏，0 枚跨 Z 徽章命中框
        const std::vector<OverlayHitRect> full_canvas_blocker = {
            OverlayHitRect{0.0f, top_bar_h, io.DisplaySize.x, safe_bottom}
        };
        const auto blocked_rects = runFullCanvasCheck(full_canvas_blocker);
        require(blocked_rects.size() == 1, "full-canvas blocked HUD skips all cross-Z badges without overlapping fallback");
        for (const auto* w : GImGui->Windows) {
            if (w->Active) {
                require(std::string(w->Name).rfind("##M5CrossZBadge_", 0) != 0,
                        "no cross-Z badge window may render when canvas is fully blocked");
            }
        }

        ImGui::DestroyContext(ctx);
        ImGui::SetCurrentContext(prev_ctx);
    }
}

void phase5HotkeysAndMultiRes() {
    auto isValidUtf8NonEmpty = [](std::string_view sv) -> bool {
        if (sv.empty()) {
            return false;
        }
        size_t i = 0;
        while (i < sv.size()) {
            const unsigned char c = static_cast<unsigned char>(sv[i]);
            if (c < 0x80u) {
                ++i;
            } else if ((c & 0xE0u) == 0xC0u) {
                if (i + 1 >= sv.size() || (static_cast<unsigned char>(sv[i + 1]) & 0xC0u) != 0x80u) return false;
                i += 2;
            } else if ((c & 0xF0u) == 0xE0u) {
                if (i + 2 >= sv.size() ||
                    (static_cast<unsigned char>(sv[i + 1]) & 0xC0u) != 0x80u ||
                    (static_cast<unsigned char>(sv[i + 2]) & 0xC0u) != 0x80u) return false;
                // 拒绝 UTF-8 替换乱码字符 U+FFFD (EF BF BD)
                if (c == 0xEFu && static_cast<unsigned char>(sv[i + 1]) == 0xBFu &&
                    static_cast<unsigned char>(sv[i + 2]) == 0xBDu) return false;
                i += 3;
            } else if ((c & 0xF8u) == 0xF0u) {
                if (i + 3 >= sv.size() ||
                    (static_cast<unsigned char>(sv[i + 1]) & 0xC0u) != 0x80u ||
                    (static_cast<unsigned char>(sv[i + 2]) & 0xC0u) != 0x80u ||
                    (static_cast<unsigned char>(sv[i + 3]) & 0xC0u) != 0x80u) return false;
                i += 4;
            } else {
                return false;
            }
        }
        return true;
    };

    // 1. 双语词条覆盖校验（GlossaryLookup 与 Original 模式）
    {
        I18nManager i18n;
        i18n.loadAll(MODERN_UI_SOURCE_DIR, "", MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json");
        const std::vector<const char*> core_terms = {
            // 顶栏季节
            "spring", "summer", "autumn", "winter",
            // 工种分类
            "Mining", "Stoneworking", "Woodworking", "Farming", "Fishing", "Hunting",
            "Healthcare", "Metalsmithing", "Jewelry", "Crafts", "Engineering", "Hauling", "Other",
            // 工单与车间状态/条件
            "BREW_DRINK_FROM_PLANT", "PrepareMeal", "MakeCharcoal", "ConstructBed",
            "ConstructBin", "MakeBarrel", "ConstructBlocks",
            "DRINK", "FOOD", "WOOD", "BAR", "Carpenters", "Masons", "MetalsmithsForge", "Still", "Kitchen",
            // 军团排班与装备
            "Off duty", "Staggered training", "Constant training", "Ready",
            "Battle Axe", "Short Sword", "War Hammer", "Crossbow",
            "Breastplate", "Mail Shirt", "Greaves", "Gauntlets", "High Boots", "Steel", "Iron", "Bronze",
            // 空间图层储藏区/活动区/场所
            "food", "furniture", "stone", "ammo", "coins", "bars_blocks", "gems",
            "finished_goods", "leather", "cloth", "wood", "weapons", "armor", "sheet", "mixed", "empty",
            "Bedroom", "Dormitory", "DiningHall", "Office", "MeetingHall", "Barracks",
            "Pen", "Dump", "WaterSource", "HOSPITAL", "INN_TAVERN", "TEMPLE", "LIBRARY", "GUILDHALL",
        };
        for (const char* term : core_terms) {
            const std::string_view zh = i18n.translateTerm(term, GlossaryMode::GlossaryLookup);
            const std::string_view orig = i18n.translateTerm(term, GlossaryMode::Original);
            require(isValidUtf8NonEmpty(zh) && zh != term,
                    (std::string("GlossaryLookup missing/garbled translation for: ") + term).c_str());
            require(isValidUtf8NonEmpty(orig) && orig == term,
                    (std::string("Original mode must preserve exact term: ") + term).c_str());
        }
    }

    auto populateRichSnapshot = [](Fixture& f, int w, int h) {
        auto labor = std::make_shared<LaborMatrixSnapshot>();
        labor->labor_generation = 1;
        labor->assignable_adult_count = 3;
        labor->valid_labors.push_back({0, "MINE", "Mining", "Mining", -1, "", true});
        labor->valid_labors.push_back({11, "CARPENTER", "Carpentry", "Woodworking", -1, "", false});
        for (int i = 0; i < 3; ++i) {
            auto& row = labor->citizens.emplace_back();
            row.unit_id = 2000 + i;
            row.display_name = "Dwarf " + std::to_string(i);
            row.raw_profession = "Miner";
            row.current_job = "Idle";
            row.labor_skill_ratings.fill(-1);
        }
        auto& wd = labor->work_details.emplace_back();
        wd.index = 0;
        wd.raw_name = wd.display_name = "Miners";
        wd.mode = WorkDetailMode::OnlySelected;
        wd.allowed_labors[0] = true;
        f.snapshot.labor = labor;

        auto orders = std::make_shared<WorkOrdersSnapshot>();
        orders->orders_generation = 1;
        orders->has_appointed_manager = orders->manager_has_office = true;
        orders->manager_name = "Manager";
        orders->total_orders = 1;
        orders->queued_count = 1;
        {
            auto& o = orders->orders.emplace_back();
            o.order_id = 101;
            o.queue_index = 0;
            o.title = "ConstructBed";
            o.amount_total = o.amount_left = 5;
            o.board_state = OrderBoardState::Queued;
        }
        f.snapshot.orders = orders;

        auto mil = std::make_shared<MilitarySnapshot>();
        mil->military_generation = 1;
        mil->fortress_group_id = 1;
        mil->total_world_squads = 1;
        mil->routine_names = {"Off duty", "Constant training"};
        {
            auto& sq = mil->squads.emplace_back();
            sq.squad_id = 70;
            sq.display_name = "Guard Squad";
            sq.filled_positions = 1;
            sq.total_positions = 10;
            sq.routine_months.resize(2);
        }
        f.snapshot.military = mil;

        auto ov = std::make_shared<OverlaySnapshot>();
        ov->overlay_generation = 1;
        ov->links.push_back({901, 503, {112, 211, 50}, {125, 222, 48}, "矿车倾倒站", "地下矿仓", SupplyLinkKind::TrackStopDump, -2});
        f.snapshot.overlay = ov;

        f.snapshot.viewport.window_x = 100;
        f.snapshot.viewport.window_y = 200;
        f.snapshot.viewport.window_z = 50;
        f.snapshot.viewport.origin_x = 0;
        f.snapshot.viewport.origin_y = 0;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 28;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.logical_w = w;
        f.snapshot.viewport.logical_h = h;
    };

    auto sendKey = [](Fixture& f, SDL_Keycode sym, bool down, Uint16 mod = KMOD_NONE, Uint8 repeat = 0) {
        SDL_Event e{};
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.windowID = SDL_GetWindowID(f.window);
        e.key.keysym.sym = sym;
        e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
        e.key.keysym.mod = mod;
        e.key.repeat = repeat;
        e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        return f.frontend.processSdlEvent(e);
    };
    auto activeWin = [](const char* name) {
        for (auto w : GImGui->Windows) {
            if (w->Active && std::string(w->Name) == name) return true;
        }
        return false;
    };
    auto captureRenderedText = [](Fixture& f) -> std::string {
        ImGuiContextHook hook;
        hook.Type = ImGuiContextHookType_NewFramePost;
        hook.Callback = [](ImGuiContext*, ImGuiContextHook*) {
            ImGui::LogToBuffer();
            GImGui->LogWindow = nullptr;
        };
        const auto id = ImGui::AddContextHook(GImGui, &hook);
        f.frame();
        ImGui::RemoveContextHook(GImGui, id);
        std::string text = GImGui->LogBuffer.c_str();
        ImGui::LogFinish();
        return text;
    };

    // 2. 热键自定义全链路回归
    {
        Fixture f(1280, 800);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "phase5 hotkey target");
        populateRichSnapshot(f, 1280, 800);

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        // 2a. 默认 Ctrl+1..4 分别开关 M2/M3/M4/M5 及零帧关闭后地图透传
        struct ModuleHotkeyCase {
            SDL_Keycode key;
            const char* win_name;
        };
        for (const auto& mc : std::array<ModuleHotkeyCase, 3>{{
                 {SDLK_1, "##ModernUiLaborMatrix"},
                 {SDLK_2, "##ModernUiWorkOrders"},
                 {SDLK_3, "##ModernUiMilitary"},
             }}) {
            require(sendKey(f, mc.key, true, KMOD_LCTRL | KMOD_NUM), "Ctrl+1..3 down opens panel even with NumLock");
            require(sendKey(f, mc.key, false, KMOD_LCTRL | KMOD_NUM), "Ctrl+1..3 up consumed");
            f.frame(2);
            require(activeWin(mc.win_name), "Ctrl+1..3 activates target panel");
            require(f.motion(640, 360) && f.frontend.wantCaptureMouse(), "active modal panel captures interior");
            require(sendKey(f, mc.key, true, KMOD_LCTRL), "Ctrl+1..3 second press closes panel");
            require(sendKey(f, mc.key, false, KMOD_LCTRL), "Ctrl+1..3 second release consumed");
            // 零帧关闭验证（未调 f.frame() 前立即透传地图点击）
            require(!f.motion(640, 360) && !f.frontend.wantCaptureMouse(), "zero-frame panel close releases mouse");
            require(!f.button(640, 360, true) && !f.button(640, 360, false), "zero-frame panel close passes map click");
            f.frame(2);
            require(!activeWin(mc.win_name), "panel stays closed after hotkey toggle");
        }

        // Ctrl+4 开关 M5 空间叠层及零帧关闭命中裁剪
        require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL), "Ctrl+4 opens M5");
        f.frame(2);
        require(activeWin("##ModernUiSpatialCanvas") && activeWin("##ModernUiSpatialBar") && activeWin("##M5CrossZBadge_0"),
                "Ctrl+4 activates M5 canvas, toolbar, and cross-Z badge");
        const ImRect bar_rect = phase3Window("##ModernUiSpatialBar")->Rect();
        const ImRect badge_rect = phase3Window("##M5CrossZBadge_0")->Rect();
        const int bar_cx = static_cast<int>(0.5f * (bar_rect.Min.x + bar_rect.Max.x));
        const int bar_cy = static_cast<int>(0.5f * (bar_rect.Min.y + bar_rect.Max.y));
        const int badge_cx = static_cast<int>(0.5f * (badge_rect.Min.x + badge_rect.Max.x));
        const int badge_cy = static_cast<int>(0.5f * (badge_rect.Min.y + badge_rect.Max.y));
        require(f.motion(bar_cx, bar_cy) && f.frontend.wantCaptureMouse(), "M5 toolbar captured while open");
        require(f.motion(badge_cx, badge_cy) && f.frontend.wantCaptureMouse(), "M5 cross-Z badge captured while open");
        require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL), "Ctrl+4 closes M5");
        // 零帧校验：未调 f.frame() 前原工具栏与徽章位置均立即透传地图
        require(!f.motion(bar_cx, bar_cy) && !f.frontend.wantCaptureMouse(), "zero-frame M5 close releases toolbar rect");
        require(!f.button(bar_cx, bar_cy, true) && !f.button(bar_cx, bar_cy, false), "zero-frame M5 close passes map click at toolbar");
        require(!f.motion(badge_cx, badge_cy) && !f.frontend.wantCaptureMouse(), "zero-frame M5 close releases badge rect");
        require(!f.button(badge_cx, badge_cy, true) && !f.button(badge_cx, badge_cy, false), "zero-frame M5 close passes map click at badge");
        f.frame(2);
        require(!activeWin("##ModernUiSpatialCanvas") && !activeWin("##ModernUiSpatialBar"), "M5 stays closed after Ctrl+4");

        // Super/Gui 修饰键绝不匹配任何绑定
        require(!sendKey(f, SDLK_1, true, KMOD_LCTRL | KMOD_LGUI) && !sendKey(f, SDLK_1, false, KMOD_LCTRL | KMOD_LGUI),
                "Super/Gui modifier must not match bindings");

        // 2b. 子菜单与主菜单下绝不误触发要塞模块热键
        f.snapshot.in_dwarfmode_default = false;
        f.frame(2);
        for (SDL_Keycode k : {SDLK_1, SDLK_2, SDLK_3, SDLK_4}) {
            require(!sendKey(f, k, true, KMOD_LCTRL) && !sendKey(f, k, false, KMOD_LCTRL),
                    "submenu passes through module hotkeys");
        }
        f.snapshot.world_loaded = false;
        f.frame(2);
        for (SDL_Keycode k : {SDLK_1, SDLK_2, SDLK_3, SDLK_4}) {
            require(!sendKey(f, k, true, KMOD_LCTRL) && !sendKey(f, k, false, KMOD_LCTRL),
                    "main menu passes through module hotkeys");
        }
        f.snapshot.world_loaded = true;
        f.snapshot.in_dwarfmode_default = true;
        f.frame(2);

        // 2c. 搜索框 WantTextInput 保护：非功能键组合不抢占，功能键 F9 照常生效
        require(sendKey(f, SDLK_2, true, KMOD_LCTRL) && sendKey(f, SDLK_2, false, KMOD_LCTRL), "open M3 for text guard");
        f.frame(2);
        phase3Click(f, "##ModernUiWorkOrders", "##M3Search");
        f.frame(2);
        require(f.frontend.wantTextInput(), "M3 search input activates WantTextInput");
        require(sendKey(f, SDLK_1, true, KMOD_LCTRL) && sendKey(f, SDLK_1, false, KMOD_LCTRL),
                "Ctrl+1 during text input goes to ImGui rather than toggling M2");
        f.frame(2);
        require(activeWin("##ModernUiWorkOrders") && !activeWin("##ModernUiLaborMatrix"),
                "non-function hotkey does not hijack WantTextInput");
        const auto mode_before_fn = f.frontend.currentConfig().glossary_mode;
        require(sendKey(f, SDLK_F9, true) && sendKey(f, SDLK_F9, false), "F9 still works during WantTextInput");
        require(f.frontend.currentConfig().glossary_mode != mode_before_fn, "F9 toggled glossary mode during text input");
        require(sendKey(f, SDLK_F9, true) && sendKey(f, SDLK_F9, false), "F9 restores glossary mode");
        // 点击空白处退出搜索框并关闭 M3
        phase3Click(f, "##ModernUiTopBar", "工单");
        f.frame(2);
        require(!activeWin("##ModernUiWorkOrders"), "M3 closed cleanly");

        // 2d. 设置抽屉交互式热键录制全链路
        phase3Click(f, "##ModernUiTopBar", "设置[F10]");
        f.frame(2);
        require(activeWin("##ModernUiSettingsDrawer"), "settings drawer opens");

        // 点击 ToggleHud 录制按钮进入录制态
        phase3Click(f, "##ModernUiSettingsDrawer", "###HotkeyBind", {static_cast<int>(HotkeyAction::ToggleHud)});
        f.frame(2);
        require(f.frontend.wantCaptureKeyboard(), "hotkey capture activates wantCaptureKeyboard");
        {
            const std::string txt = captureRenderedText(f);
            require(txt.find("请按键... (Esc取消/退格解绑)") != std::string::npos,
                    "recording prompt displayed prominently");
        }

        // 纯修饰键按下被拦截并保持录制态
        require(sendKey(f, SDLK_LCTRL, true, KMOD_LCTRL) && sendKey(f, SDLK_LCTRL, false, KMOD_NONE),
                "pure modifier consumed during capture");
        require(f.frontend.wantCaptureKeyboard(), "pure modifier keeps capture active");

        // 录制中按 Shift+F1：弹出拒绝提示且事件 100% 透传给 DFCN (return false)
        require(!sendKey(f, SDLK_F1, true, KMOD_LSHIFT), "Shift+F1 during capture passes through to DFCN");
        require(!sendKey(f, SDLK_F1, false, KMOD_LSHIFT), "Shift+F1 release passes through to DFCN");
        f.frame(2);
        {
            const std::string txt = captureRenderedText(f);
            require(txt.find("DFCN") != std::string::npos, "Shift+F1 rejection displays DFCN warning");
        }
        require(f.frontend.currentConfig().hotkeys.toggle_hud == "F10", "rejected DFCN hotkey preserves original binding");
        require(f.frontend.wantCaptureKeyboard(), "capture remains active after rejection");

        // 录制中按重复热键 F9（已被 ToggleGlossary 占用）：拒绝冲突
        require(sendKey(f, SDLK_F9, true) && sendKey(f, SDLK_F9, false), "conflicting key consumed by capture");
        f.frame(2);
        {
            const std::string txt = captureRenderedText(f);
            require(txt.find("占用") != std::string::npos, "duplicate hotkey shows conflict warning");
        }
        require(f.frontend.currentConfig().hotkeys.toggle_hud == "F10", "duplicate conflict preserves original binding");

        // 录制中按无修饰单字母 A：拒绝并提示
        require(sendKey(f, SDLK_a, true) && sendKey(f, SDLK_a, false), "unmodified letter consumed by capture");
        f.frame(2);
        require(f.frontend.currentConfig().hotkeys.toggle_hud == "F10", "unmodified letter rejected");

        // 录制改绑 ToggleHud -> F11
        f.commands.clear();
        require(sendKey(f, SDLK_F11, true) && sendKey(f, SDLK_F11, false), "F11 captured for toggle_hud");
        f.frame(2);
        require(!f.frontend.wantCaptureKeyboard(), "successful capture exits capture mode");
        require(f.frontend.currentConfig().hotkeys.toggle_hud == "F11", "toggle_hud updated to F11");
        require(std::any_of(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                    return c.type == CommandType::SaveConfig && c.config_payload.hotkeys.toggle_hud == "F11";
                }),
                "SaveConfig payload carries toggle_hud=F11");
        {
            const ImVec2 rebound_settings_pt = phase3Locate(f, "##ModernUiTopBar", "设置[F11]");
            const std::string txt = captureRenderedText(f);
            require(rebound_settings_pt.x > 0.0f && rebound_settings_pt.y > 0.0f &&
                    txt.find("显示编年史主界面 [F11]") != std::string::npos,
                    "dynamic HUD labels reflect F11 immediately");
        }

        // 录制改绑 ToggleOrders -> Alt+O
        phase3Click(f, "##ModernUiSettingsDrawer", "###HotkeyBind", {static_cast<int>(HotkeyAction::ToggleOrders)});
        f.frame(2);
        f.commands.clear();
        require(sendKey(f, SDLK_o, true, KMOD_LALT) && sendKey(f, SDLK_o, false, KMOD_LALT),
                "Alt+O captured for toggle_orders");
        f.frame(2);
        require(f.frontend.currentConfig().hotkeys.toggle_orders == "Alt+O", "toggle_orders updated to Alt+O");
        require(std::any_of(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                    return c.type == CommandType::SaveConfig && c.config_payload.hotkeys.toggle_orders == "Alt+O";
                }),
                "SaveConfig payload carries toggle_orders=Alt+O");

        // 验证新热键 F11（显隐 + 动态唤醒胶囊）与 Alt+O（工单面板）生效，旧键失效
        require(!sendKey(f, SDLK_F10, true) && !sendKey(f, SDLK_F10, false), "old F10 no longer triggers ToggleHud");
        require(!sendKey(f, SDLK_2, true, KMOD_LCTRL) && !sendKey(f, SDLK_2, false, KMOD_LCTRL),
                "old Ctrl+2 no longer triggers ToggleOrders");
        require(sendKey(f, SDLK_o, true, KMOD_LALT) && sendKey(f, SDLK_o, false, KMOD_LALT), "Alt+O opens M3");
        f.frame(2);
        require(activeWin("##ModernUiWorkOrders"), "Alt+O activated M3 work orders");
        require(sendKey(f, SDLK_o, true, KMOD_LALT) && sendKey(f, SDLK_o, false, KMOD_LALT), "Alt+O closes M3");
        f.frame(2);
        require(!activeWin("##ModernUiWorkOrders"), "Alt+O closed M3 work orders");

        // 悬停工单按钮，验证 Tooltip 标题行包含 [Alt+O]
        {
            const ImVec2 ord_pos = phase3Locate(f, "##ModernUiTopBar", "工单");
            f.motion(static_cast<int>(ord_pos.x), static_cast<int>(ord_pos.y));
            f.frame(2);
            const std::string tip_txt = captureRenderedText(f);
            require(tip_txt.find("[Alt+O]") != std::string::npos, "orders dock tooltip displays [Alt+O]");
        }

        // 验证主菜单徽章动态热键标签同步为 [F11] 设置 与 [F9] 词表模式
        {
            f.snapshot.world_loaded = false;
            f.frame(1);
            const std::string menu_txt = captureRenderedText(f);
            require(menu_txt.find("[F11] 设置") != std::string::npos &&
                    menu_txt.find("[F9] 词表模式") != std::string::npos,
                    "main menu badge reflects rebound F11 and F9 hotkeys");
            f.snapshot.world_loaded = true;
            f.frame(1);
        }

        // F11 隐藏 HUD，验证唤醒胶囊文案为 编年史界面 [F11]，再按 F11 恢复
        require(sendKey(f, SDLK_F11, true) && sendKey(f, SDLK_F11, false), "F11 hides HUD");
        f.frame(2);
        require(activeWin("##ModernUiWakeCapsule"), "wake capsule active after F11");
        {
            const std::string txt = captureRenderedText(f);
            require(txt.find("编年史界面 [F11]") != std::string::npos, "wake capsule renders dynamic [F11]");
        }
        require(sendKey(f, SDLK_F11, true) && sendKey(f, SDLK_F11, false), "F11 restores HUD");
        f.frame(2);
        require(activeWin("##ModernUiTopBar"), "HUD restored by F11");

        // Esc 取消录制不改绑定
        phase3Click(f, "##ModernUiTopBar", "设置[F11]");
        f.frame(2);
        phase3Click(f, "##ModernUiSettingsDrawer", "###HotkeyBind", {static_cast<int>(HotkeyAction::ToggleGlossary)});
        f.frame(2);
        require(f.frontend.wantCaptureKeyboard(), "glossary capture active");
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc cancels capture");
        require(!f.frontend.wantCaptureKeyboard(), "Esc exited capture");
        require(f.frontend.currentConfig().hotkeys.toggle_glossary == "F9", "Esc leaves binding untouched");

        // Backspace 解绑 toggle_hud 后隐藏 HUD，验证唤醒胶囊（无括号文案）仍可点击恢复
        phase3Click(f, "##ModernUiSettingsDrawer", "###HotkeyBind", {static_cast<int>(HotkeyAction::ToggleHud)});
        f.frame(2);
        f.commands.clear();
        require(sendKey(f, SDLK_BACKSPACE, true) && sendKey(f, SDLK_BACKSPACE, false), "Backspace unbinds toggle_hud");
        f.frame(2);
        require(f.frontend.currentConfig().hotkeys.toggle_hud.empty(), "toggle_hud is now unbound");
        require(std::any_of(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                    return c.type == CommandType::SaveConfig && c.config_payload.hotkeys.toggle_hud.empty();
                }),
                "SaveConfig payload persists empty unbound toggle_hud");
        phase3Click(f, "##ModernUiSettingsDrawer", "显示编年史主界面");
        f.frame(2);
        require(!f.frontend.currentConfig().hud_visible && activeWin("##ModernUiWakeCapsule"),
                "unchecking checkbox hides HUD into unbound wake capsule");
        phase3Click(f, "##ModernUiWakeCapsule", "编年史界面");
        f.frame(2);
        require(f.frontend.currentConfig().hud_visible && activeWin("##ModernUiTopBar"),
                "unbound wake capsule remains clickable to restore HUD");

        // 一键恢复默认热键
        phase3Click(f, "##ModernUiTopBar", "设置");
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##ModernUiSettingsDrawer", "恢复默认热键");
        f.frame(2);
        require(f.frontend.currentConfig().hotkeys == HotkeyBindings{}, "restore default hotkeys resets all 6 bindings");
        require(std::any_of(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                    return c.type == CommandType::SaveConfig && c.config_payload.hotkeys == HotkeyBindings{};
                }),
                "restore defaults emits SaveConfig");

        // 切入原版子菜单自动关闭设置抽屉并清理录制态
        phase3Click(f, "##ModernUiSettingsDrawer", "###HotkeyBind", {static_cast<int>(HotkeyAction::ToggleLabor)});
        f.frame(2);
        require(f.frontend.wantCaptureKeyboard(), "capture active before submenu transition");
        f.snapshot.in_dwarfmode_default = false;
        f.frame(2);
        require(!f.frontend.wantCaptureKeyboard() && !activeWin("##ModernUiSettingsDrawer"),
                "submenu transition closes settings drawer and cancels hotkey capture");

        // 3. 多分辨率与黑边缩放矩阵回归（复用已初始化前端与词库，外层按缩放复用字库图集，覆盖 4 档分辨率 × 5 档缩放 + 黑边逻辑画布）
        f.snapshot.world_loaded = true;
        f.snapshot.in_dwarfmode_default = true;

        auto verifyAllPanelsAtCanvas = [&](int canvas_w, int canvas_h, float scale, bool has_logical) {
            const float top_bar_h = M1Hud::topBarHeight(
                ImVec2(static_cast<float>(canvas_w), static_cast<float>(canvas_h)), scale);
            const float safe_bottom = static_cast<float>(canvas_h) - 62.0f * scale;

            auto checkBounds = [&](const char* wname, bool below_topbar) {
                const ImRect r = phase3Window(wname)->Rect();
                require(r.Max.x > r.Min.x && r.Max.y > r.Min.y, "window has positive size");
                require(r.Min.x >= -0.5f && r.Max.x <= static_cast<float>(canvas_w) + 0.5f,
                        "window stays within horizontal canvas");
                if (below_topbar) {
                    require(r.Min.y >= top_bar_h - 0.5f && r.Max.y <= safe_bottom + 0.5f,
                            "window stays below top bar and above 62*scale vanilla bottom guard");
                } else {
                    require(r.Min.y >= -0.5f && r.Max.y <= top_bar_h + 1.0f,
                            "top bar fits its declared height");
                }
            };

            checkBounds("##ModernUiTopBar", false);

            // 打开并验证设置抽屉不越界且不侵入 62*scale 底部工具栏（高缩放窄屏下可纵向滚动）
            const char* settings_btn = "设置[F10]";
            ImVec2 settings_pos = phase3Locate(f, "##ModernUiTopBar", settings_btn);
            if (has_logical) {
                float lx = settings_pos.x, ly = settings_pos.y;
                SDL_RenderWindowToLogical(f.renderer, static_cast<int>(settings_pos.x), static_cast<int>(settings_pos.y), &lx, &ly);
                settings_pos = ImVec2(lx, ly);
            }
            auto clickTopBarSettings = [&]() {
                f.motion(static_cast<int>(settings_pos.x), static_cast<int>(settings_pos.y));
                require(f.button(static_cast<int>(settings_pos.x), static_cast<int>(settings_pos.y), true), "multi-res settings down consumed");
                f.frame(1);
                require(f.button(static_cast<int>(settings_pos.x), static_cast<int>(settings_pos.y), false), "multi-res settings up consumed");
                f.frame(1);
            };

            clickTopBarSettings();
            checkBounds("##ModernUiSettingsDrawer", true);
            if (canvas_w == 1280 && canvas_h == 800 && scale >= 2.0f) {
                const ImGuiWindow* drawer = phase3Window("##ModernUiSettingsDrawer");
                require(drawer->ScrollMax.y > 0.0f, "Steam Deck 200% settings drawer scrolls vertically within safe height");
            }
            clickTopBarSettings();

            // 验证 M2 / M3 / M4 主面板全部在画布内且高于 62*scale 底边安全区
            for (const auto& mc : std::array<std::pair<SDL_Keycode, const char*>, 3>{{
                     {SDLK_1, "##ModernUiLaborMatrix"},
                     {SDLK_2, "##ModernUiWorkOrders"},
                     {SDLK_3, "##ModernUiMilitary"},
                 }}) {
                require(sendKey(f, mc.first, true, KMOD_LCTRL) && sendKey(f, mc.first, false, KMOD_LCTRL),
                        "open modal panel in multi-res matrix");
                f.frame(1);
                checkBounds(mc.second, true);
                require(sendKey(f, mc.first, true, KMOD_LCTRL) && sendKey(f, mc.first, false, KMOD_LCTRL),
                        "close modal panel in multi-res matrix");
            }

            // 验证 M5 空间工具栏在画布内且高于 62*scale 底边安全区
            require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL),
                    "open M5 overlay in multi-res matrix");
            f.frame(1);
            checkBounds("##ModernUiSpatialBar", true);
            require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL),
                    "close M5 overlay in multi-res matrix");
        };

        const std::array<std::pair<int, int>, 4> native_resolutions = {{
            {1280, 800},
            {1920, 1080},
            {2560, 1440},
            {3840, 2160},
        }};

        config = f.frontend.currentConfig();
        for (float scale : {1.0f, 0.85f, 1.25f, 1.5f, 2.0f}) {
            config.ui_scale = scale;
            config.hud_visible = true;
            f.frontend.applyConfig(config);

            // 1) 4 档标准与 Steam Deck 分辨率（1×1 轻量光栅目标）
            require(SDL_SetRenderTarget(f.renderer, target_texture) == 0, "bind small raster target");
            require(SDL_RenderSetLogicalSize(f.renderer, 0, 0) == 0, "clear logical size");
            for (const auto& [w, h] : native_resolutions) {
                SDL_SetWindowSize(f.window, w, h);
                populateRichSnapshot(f, w, h);
                f.frame(1);
                verifyAllPanelsAtCanvas(w, h, scale, false);
            }

            // 2) 带上下黑边逻辑画布：1920×1200 物理窗口承载 1920×1080 逻辑画布（1.0x 全模块验证，1.5x 顶栏/设置/叠层与原点稳定性验证）
            if (scale == 1.0f || scale == 1.5f) {
                require(SDL_SetRenderTarget(f.renderer, nullptr) == 0, "bind default target for letterbox");
                SDL_SetWindowSize(f.window, 1920, 1200);
                require(SDL_RenderSetLogicalSize(f.renderer, 1920, 1080) == 0, "set 1920x1080 letterbox canvas");
                populateRichSnapshot(f, 1920, 1080);
                f.frame(1);
                int ox = 0, oy = 0;
                SDL_RenderLogicalToWindow(f.renderer, 0.0f, 0.0f, &ox, &oy);
                require(ox == 0 && oy == 60, "letterboxed 1920x1200->1920x1080 origin stays (0, 60)");
                if (scale == 1.0f) {
                    verifyAllPanelsAtCanvas(1920, 1080, scale, true);
                } else {
                    const float top_bar_h = M1Hud::topBarHeight(ImVec2(1920.0f, 1080.0f), scale);
                    const float safe_bottom = 1080.0f - 62.0f * scale;
                    const ImRect tb = phase3Window("##ModernUiTopBar")->Rect();
                    require(tb.Min.x >= -0.5f && tb.Max.x <= 1920.5f && tb.Min.y >= -0.5f && tb.Max.y <= top_bar_h + 1.0f,
                            "letterbox 1.5x top bar stays within logical canvas");
                    require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL),
                            "letterbox 1.5x opens M5");
                    f.frame(1);
                    const ImRect sb = phase3Window("##ModernUiSpatialBar")->Rect();
                    require(sb.Min.x >= -0.5f && sb.Max.x <= 1920.5f && sb.Min.y >= top_bar_h - 0.5f && sb.Max.y <= safe_bottom + 0.5f,
                            "letterbox 1.5x M5 bar stays within safe logical canvas");
                    require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL),
                            "letterbox 1.5x closes M5");
                }
                SDL_RenderLogicalToWindow(f.renderer, 0.0f, 0.0f, &ox, &oy);
                require(ox == 0 && oy == 60, "letterboxed origin stays stable after panel cycle");
            }
        }

        require(SDL_RenderSetLogicalSize(f.renderer, 0, 0) == 0, "reset logical size");
        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }
}

void phase6TakeoverAndDock() {
    // 1. 验证 Phase 6 地形词表与新增汉字拼音覆盖
    {
        I18nManager i18n;
        i18n.loadAll(MODERN_UI_SOURCE_DIR, "", MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json");
        require(i18n.translateTerm("Rough-hewn Rock Wall", GlossaryMode::GlossaryLookup) == "粗糙岩壁",
                "Phase 6 terrain Rough-hewn Rock Wall translation");
        require(i18n.translateTerm("Stone Floor", GlossaryMode::GlossaryLookup) == "石质地面",
                "Phase 6 terrain Stone Floor translation");
        require(i18n.translateTerm("Soil Floor", GlossaryMode::GlossaryLookup) == "泥土地面",
                "Phase 6 terrain Soil Floor translation");
        require(i18n.translateTerm("Grass", GlossaryMode::GlossaryLookup) == "草地",
                "Phase 6 terrain Grass translation");
        require(i18n.translateTerm("Open Space", GlossaryMode::GlossaryLookup) == "露天空间",
                "Phase 6 terrain Open Space translation");
        require(i18n.translateTerm("Upward Stairway", GlossaryMode::GlossaryLookup) == "上行阶梯",
                "Phase 6 terrain Upward Stairway translation");
        require(i18n.translateTerm("Downward Stairway", GlossaryMode::GlossaryLookup) == "下行阶梯",
                "Phase 6 terrain Downward Stairway translation");
        require(i18n.translateTerm("Up/Down Stairway", GlossaryMode::GlossaryLookup) == "双向阶梯",
                "Phase 6 terrain Up/Down Stairway translation");
        require(i18n.translateTerm("Ramp", GlossaryMode::GlossaryLookup) == "斜坡",
                "Phase 6 terrain Ramp translation");
        require(matchesTextOrPinyin("粗糙岩壁", "ccyb") && matchesTextOrPinyin("粗糙岩壁", "cucao"),
                "Phase 6 pinyin covers 粗糙岩壁");
        require(matchesTextOrPinyin("露天空间", "ltkj") && matchesTextOrPinyin("保存并返回标题", "bt"),
                "Phase 6 pinyin covers 露天空间 and 标题");
    }

    // 2. 验证 bottomDockHeight 计算契约（全尺寸浮岛 68*scale / 紧凑纯图标 58*scale）
    require(std::fabs(M1Hud::bottomDockHeight(1.0f, true, true, false) - 68.0f) < 0.01f, "takeover full dock height = 68*scale");
    require(std::fabs(M1Hud::bottomDockHeight(1.5f, true, true, false) - 102.0f) < 0.01f, "takeover full dock height scales by 1.5x");
    require(std::fabs(M1Hud::bottomDockHeight(1.0f, true, true, true) - 58.0f) < 0.01f, "takeover compact dock height = 58*scale");
    require(std::fabs(M1Hud::bottomDockHeight(1.0f, true, false) - 0.0f) < 0.01f, "takeover hidden HUD dock height = 0");
    require(std::fabs(M1Hud::bottomDockHeight(1.0f, false, true) - 62.0f) < 0.01f, "legacy passthrough keeps 62*scale");

    constexpr int width = 1280;
    constexpr int height = 800;
    Fixture f(width, height);
    auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
    require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "phase6 raster target");

    f.snapshot.in_fortress_mode = true;
    f.snapshot.ui_takeover_active = true;
    f.snapshot.takeover_scope = TakeoverScope::Fortress;
    f.snapshot.in_dwarfmode_default = true;
    f.snapshot.target_sim_fps = 100;
    f.snapshot.map_size_x = 128;
    f.snapshot.map_size_y = 128;
    f.snapshot.map_size_z = 80;
    f.snapshot.calendar.year = 105;
    f.snapshot.calendar.month = 3;
    f.snapshot.calendar.day = 12;
    f.snapshot.calendar.season_key = "summer";
    f.snapshot.calendar.fps = 98;
    f.snapshot.calendar.gfps = 60;
    f.snapshot.viewport.window_x = 100;
    f.snapshot.viewport.window_y = 200;
    f.snapshot.viewport.window_z = 50;
    f.snapshot.viewport.origin_x = 0;
    f.snapshot.viewport.origin_y = 0;
    f.snapshot.viewport.map_dim_x = 40;
    f.snapshot.viewport.map_dim_y = 25;
    f.snapshot.viewport.viewport_zoom_factor = 128;
    f.snapshot.viewport.logical_w = width;
    f.snapshot.viewport.logical_h = height;
    f.snapshot.labor = std::make_shared<LaborMatrixSnapshot>();
    f.snapshot.orders = std::make_shared<WorkOrdersSnapshot>();
    f.snapshot.military = std::make_shared<MilitarySnapshot>();
    f.snapshot.overlay = std::make_shared<OverlaySnapshot>();

    ModConfig config;
    config.custom_font_path = testLatinFontPath();
    ImGuiMemFreeFunc free_fn;
    ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
    ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
    f.init(config);
    ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
    ImGui::SetCurrentContext(phase3Context);
    f.frame(3);

    auto activeWin = [](const char* name) {
        for (auto w : GImGui->Windows) {
            if (w->Active && std::string(w->Name) == name) return true;
        }
        return false;
    };
    auto countActiveWindows = []() -> int {
        int n = 0;
        for (auto w : GImGui->Windows) {
            if (w->Active) ++n;
        }
        return n;
    };
    auto sendKey = [&](SDL_Keycode sym, bool down, Uint16 mod = KMOD_NONE, Uint8 repeat = 0) {
        SDL_Event e{};
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.windowID = SDL_GetWindowID(f.window);
        e.key.keysym.sym = sym;
        e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
        e.key.keysym.mod = mod;
        e.key.repeat = repeat;
        e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        return f.frontend.processSdlEvent(e);
    };
    auto sendWheel = [&](int y) {
        SDL_Event e{};
        e.type = SDL_MOUSEWHEEL;
        e.wheel.windowID = SDL_GetWindowID(f.window);
        e.wheel.y = y;
        e.wheel.preciseY = static_cast<float>(y);
        return f.frontend.processSdlEvent(e);
    };
    auto singleCmd = [&](CommandType type) -> UiCommand {
        f.frame(1);
        require(f.commands.size() == 1 && f.commands[0].type == type,
                "Phase 6 expected single matching command");
        UiCommand c = f.commands[0];
        f.commands.clear();
        return c;
    };

    // 3. wantCaptureMouse 恒为 true；即使 in_dwarfmode_default=false 仍保持完整顶栏+底坞不退化为避让胶囊
    require(f.motion(500, 400) && f.frontend.wantCaptureMouse(), "takeover motion over empty map captured and wants mouse");
    f.snapshot.in_dwarfmode_default = false;
    f.frame(2);
    require(activeWin("##ModernUiTopBar") && activeWin("##ModernUiBottomDock") && !activeWin("##ModernUiSubmenuCapsule"),
            "takeover renders full top bar and bottom dock regardless of in_dwarfmode_default");
    f.snapshot.in_dwarfmode_default = true;
    f.frame(2);

    f.snapshot.native_popup_active = true;
    f.snapshot.ui_takeover_active = false;
    f.snapshot.takeover_scope = TakeoverScope::None;
    f.frame(2);
    require(!activeWin("##ModernUiTopBar") && !activeWin("##ModernUiBottomDock"),
            "native popup remains unobscured by modern HUD");
    require(!f.frontend.wantCaptureMouse() && !f.frontend.wantCaptureKeyboard() &&
            !f.frontend.wantTextInput(), "native popup owns input");
    require(!sendKey(SDLK_RETURN, true) && !sendKey(SDLK_RETURN, false) &&
            !f.motion(500, 400) && !f.button(500, 400, true, SDL_BUTTON_LEFT) &&
            !f.button(500, 400, false, SDL_BUTTON_LEFT), "popup confirmation reaches native engine");
    f.snapshot.native_popup_active = false;
    f.snapshot.ui_takeover_active = true;
    f.snapshot.takeover_scope = TakeoverScope::Fortress;
    f.frame(2);
    require(activeWin("##ModernUiTopBar") && f.frontend.wantCaptureMouse(),
            "modern UI resumes after native popup closes");

    // 4. DFCN 保留热键 Shift+F1 与 SDL_QUIT 仍放行
    require(!sendKey(SDLK_F1, true, KMOD_LSHIFT) && !sendKey(SDLK_F1, false, KMOD_LSHIFT),
            "DFCN Shift+F1 still passes through in takeover mode");
    {
        SDL_Event q{};
        q.type = SDL_QUIT;
        require(!f.frontend.processSdlEvent(q), "SDL_QUIT passes through in takeover mode");
    }

    // 5. 地图画布交互：左键点选 SelectMapTile、中键拖拽 PanCamera、滚轮 ZoomViewport、Ctrl+滚轮 StepZLevel
    f.commands.clear();
    // 像素 (336, 368) -> dx = 336/32 = 10, dy = 368/32 = 11 -> (110, 211, 50)
    require(f.motion(336, 368), "map hover motion consumed");
    require(f.button(336, 368, true, SDL_BUTTON_LEFT), "map left down consumed");
    require(f.button(337, 369, false, SDL_BUTTON_LEFT), "map left up consumed");
    {
        const UiCommand cmd = singleCmd(CommandType::SelectMapTile);
        require(cmd.target_coord.x == 110 && cmd.target_coord.y == 211 && cmd.target_coord.z == 50,
                "left click on empty map selects exact world tile");
    }

    // 中键拖拽 64px 向右、32px 向下 -> pan_dx = -2, pan_dy = -1
    require(f.button(400, 400, true, SDL_BUTTON_MIDDLE), "middle drag down consumed");
    require(f.motion(464, 432), "middle drag motion consumed");
    require(f.button(464, 432, false, SDL_BUTTON_MIDDLE), "middle drag up consumed");
    {
        const UiCommand cmd = singleCmd(CommandType::PanCamera);
        require(cmd.pan_dx == -2 && cmd.pan_dy == -1, "middle drag emits grab-style PanCamera");
    }

    // 无修饰滚轮 -> ZoomViewport
    require(f.motion(336, 368), "wheel hover motion consumed");
    require(sendWheel(1), "map wheel consumed");
    {
        const UiCommand cmd = singleCmd(CommandType::ZoomViewport);
        require(cmd.zoom_delta == 16 && cmd.target_coord.x == 110 && cmd.target_coord.y == 211 && cmd.target_coord.z == 50,
                "unmodified wheel emits ZoomViewport anchored at hovered tile");
    }

    // Ctrl + 滚轮 -> StepZLevel
    require(sendKey(SDLK_LCTRL, true, KMOD_LCTRL), "Ctrl down consumed in takeover");
    require(sendWheel(1), "Ctrl+wheel up consumed");
    require(sendKey(SDLK_LCTRL, false, KMOD_NONE), "Ctrl up consumed in takeover");
    {
        const UiCommand cmd = singleCmd(CommandType::StepZLevel);
        require(cmd.pan_dz == 1, "Ctrl+wheel up emits StepZLevel(+1)");
    }

    // 6. 键盘导航：WASD（常规+repeat+Shift）、Space、PageUp/PageDown/E/C、=/-/0
    require(sendKey(SDLK_w, true) && sendKey(SDLK_w, false), "W key consumed");
    {
        const UiCommand cmd = singleCmd(CommandType::PanCamera);
        require(cmd.pan_dx == 0 && cmd.pan_dy == -2, "W emits PanCamera(0, -2)");
    }
    require(sendKey(SDLK_d, true, KMOD_LSHIFT) && sendKey(SDLK_d, true, KMOD_LSHIFT, 1) && sendKey(SDLK_d, false, KMOD_LSHIFT),
            "Shift+D press and repeat consumed");
    f.frame(1);
    require(f.commands.size() == 2 &&
            f.commands[0].type == CommandType::PanCamera && f.commands[0].pan_dx == 8 &&
            f.commands[1].type == CommandType::PanCamera && f.commands[1].pan_dx == 8,
            "Shift+D press and repeat both emit fast PanCamera(+8, 0)");
    f.commands.clear();

    require(sendKey(SDLK_SPACE, true) && sendKey(SDLK_SPACE, true, KMOD_NONE, 1) && sendKey(SDLK_SPACE, false),
            "Space consumed");
    {
        const UiCommand cmd = singleCmd(CommandType::TogglePause);
        require(cmd.type == CommandType::TogglePause, "Space emits single TogglePause ignoring repeat");
    }

    require(sendKey(SDLK_e, true) && sendKey(SDLK_e, false), "E key consumed");
    require(singleCmd(CommandType::StepZLevel).pan_dz == 1, "E emits StepZLevel(+1)");
    require(sendKey(SDLK_c, true) && sendKey(SDLK_c, false), "C key consumed");
    require(singleCmd(CommandType::StepZLevel).pan_dz == -1, "C emits StepZLevel(-1)");
    require(sendKey(SDLK_0, true) && sendKey(SDLK_0, false), "0 key consumed");
    require(singleCmd(CommandType::ZoomViewport).zoom_delta == 0, "0 emits ZoomViewport(0)");

    // 7. 底部三岛悬浮功能坞几何布局（距底 10*scale，岛高 58*scale）与小地图/顶栏控制胶囊命令
    f.snapshot.selected_map_coord = {110, 211, 50};
    f.snapshot.selected_tile_summary = "Rough-hewn Rock Wall";
    f.frame(2);
    {
        const ImRect dock_r = phase3Window("##ModernUiBottomDock")->Rect();
        require(std::fabs(dock_r.Max.y - (static_cast<float>(height) - 10.0f)) < 1.0f &&
                std::fabs(dock_r.GetHeight() - 58.0f) < 1.0f,
                "bottom floating dock renders 10*scale above bottom with 58*scale island height");
        require(activeWin("##ModernUiMapCursorCanvas"), "map cursor canvas renders for hovered/selected tile");
        require(activeWin("##ModernUiMinimapIsland"), "right-top minimap island renders in takeover mode");
    }
    phase3Click(f, "##ModernUiMinimapIsland", "Z+");
    require(singleCmd(CommandType::StepZLevel).pan_dz == 1, "minimap island Z+ emits StepZLevel(+1)");
    phase3Click(f, "##ModernUiTopBar", "2x");
    require(singleCmd(CommandType::SetSimSpeed).sim_fps_target == 200, "top control capsule 2x emits SetSimSpeed(200)");
    phase3Click(f, "##ModernUiMinimapIsland", "放大");
    require(singleCmd(CommandType::ZoomViewport).zoom_delta == 16, "minimap island zoom in emits ZoomViewport(+16)");

    // 8. 面板底部避让对齐现代悬浮底坞保留高度 bottomDockHeight(scale, true, true)
    for (const auto& mc : std::array<std::pair<SDL_Keycode, const char*>, 3>{{
             {SDLK_1, "##ModernUiLaborMatrix"},
             {SDLK_2, "##ModernUiWorkOrders"},
             {SDLK_3, "##ModernUiMilitary"},
         }}) {
        require(sendKey(mc.first, true, KMOD_LCTRL) && sendKey(mc.first, false, KMOD_LCTRL), "open panel via hotkey");
        f.frame(2);
        const ImRect r = phase3Window(mc.second)->Rect();
        const float expected_bot = M1Hud::bottomDockHeight(1.0f, true, true, false);
        require(std::fabs(r.Max.y - (static_cast<float>(height) - expected_bot)) <= 1.5f,
                "modal panel aligns cleanly above floating bottom dock reserve");
        require(sendKey(mc.first, true, KMOD_LCTRL) && sendKey(mc.first, false, KMOD_LCTRL), "close panel via hotkey");
        f.frame(1);
    }
    // 1.5x 缩放下设置抽屉溢出滚屏，底部应严格贴合 display_size.y - bottomDockHeight(1.5f, true, true)
    {
        ModConfig scaled_cfg = f.frontend.currentConfig();
        scaled_cfg.ui_scale = 1.5f;
        f.frontend.applyConfig(scaled_cfg);
        f.frame(2);
        phase3Click(f, "##ModernUiTopBar", "设置[F10]");
        f.frame(2);
        const ImRect dr = phase3Window("##ModernUiSettingsDrawer")->Rect();
        const float expected_bot = M1Hud::bottomDockHeight(1.5f, true, true, false);
        require(dr.Max.y <= static_cast<float>(height) - expected_bot + 1.5f &&
                dr.Max.y > static_cast<float>(height) - expected_bot - 10.0f,
                "settings drawer extends down to floating bottom dock reserve in takeover mode");
        // 按 Esc 关闭设置抽屉
        require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes settings drawer");
        f.frame(2);
        require(!activeWin("##ModernUiSettingsDrawer"), "settings drawer closed by Esc");
        scaled_cfg.ui_scale = 1.0f;
        f.frontend.applyConfig(scaled_cfg);
        f.frame(2);
    }

    // 9. F10 隐藏 HUD：全屏 0 窗口遮挡，再按 F10 恢复
    require(sendKey(SDLK_F10, true) && sendKey(SDLK_F10, false), "F10 hides HUD in takeover");
    f.frame(2);
    require(countActiveWindows() == 0, "takeover F10 hide leaves zero active windows (100% unobstructed canvas)");
    require(f.frontend.wantCaptureMouse(), "wantCaptureMouse remains true in takeover even while HUD hidden");
    require(sendKey(SDLK_F10, true) && sendKey(SDLK_F10, false), "F10 restores HUD in takeover");
    f.frame(2);
    require(activeWin("##ModernUiTopBar") && activeWin("##ModernUiBottomDock"), "F10 restores top bar and bottom dock");
    f.commands.clear();

    // 10. Escape 优先级链与现代 ESC 系统菜单保存命令
    // 10a. 有地图选中态时，首次 Esc 先发出 ClearMapSelection，不直接弹出系统菜单
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc clears map selection first");
    require(singleCmd(CommandType::ClearMapSelection).type == CommandType::ClearMapSelection,
            "Esc emits ClearMapSelection when map tile selected");
    require(!activeWin("##ModernUiSystemMenu"), "system menu stays closed when Esc cleared selection");
    // 验证系统光标被原版隐藏后，进入接管或移动鼠标均自动恢复可见指针；且非接管模式按下的鼠标键在接管后释放仍透传给引擎
    {
        f.snapshot.ui_takeover_active = false;
        f.snapshot.in_dwarfmode_default = true;
        f.frame(2);
        SDL_Event down{};
        down.type = SDL_MOUSEBUTTONDOWN;
        down.button.x = 500;
        down.button.y = 400;
        down.button.button = SDL_BUTTON_LEFT;
        down.button.state = SDL_PRESSED;
        down.button.clicks = 1;
        require(!f.frontend.processSdlEvent(down), "non-takeover map mouse down forwarded to native engine");

        SDL_ShowCursor(SDL_DISABLE);
        require(SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE, "cursor disabled prior to takeover");
        f.snapshot.ui_takeover_active = true;
        f.frame(2);
        require(SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE, "entering takeover restores visible OS cursor immediately");

        SDL_Event up{};
        up.type = SDL_MOUSEBUTTONUP;
        up.button.x = 500;
        up.button.y = 400;
        up.button.button = SDL_BUTTON_LEFT;
        up.button.state = SDL_RELEASED;
        up.button.clicks = 1;
        require(!f.frontend.processSdlEvent(up), "button pressed before takeover forwards release to native engine");

        // 禁用期间按下的鼠标键：新建 UiFrontend 实例进入接管后收到孤立松键仍须透传给原版引擎
        require(!f.frontend.processSdlEvent(up),
                "orphan button release without matching takeover press (e.g. pressed while plugin disabled) forwards to native engine");

        SDL_ShowCursor(SDL_DISABLE);
        require(f.motion(336, 368) && SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE,
                "mouse motion during takeover restores OS cursor if hidden");
        f.frame(2);
    }

    // 验证底坞横向滚动条标志未被 NoDecoration/NoScrollbar 抑制，且静止鼠标下跨 Z 层/平移自动重投影悬停框
    {
        auto* dock_win = phase3Window("##ModernUiBottomDock");
        require((dock_win->Flags & ImGuiWindowFlags_HorizontalScrollbar) != 0 &&
                (dock_win->Flags & ImGuiWindowFlags_NoScrollbar) == 0,
                "bottom dock enables HorizontalScrollbar without NoScrollbar suppression");
        require(f.motion(336, 368), "stationary mouse placed over map tile");
        f.frame(2);
        require(activeWin("##ModernUiMapCursorCanvas"), "hover cursor canvas active before camera Z step");
        f.snapshot.selected_map_coord = {};
        f.snapshot.selected_unit = {};
        f.snapshot.selected_building = {};
        f.snapshot.viewport.window_z += 1;
        ImGui::SetCurrentContext(nullptr);
        f.frame(2);
        ImGui::SetCurrentContext(phase3Context);
        require(activeWin("##ModernUiMapCursorCanvas"),
                "hover cursor canvas stays active on new Z-level without moving mouse (even with null outer GImGui)");
        f.snapshot.viewport.window_z -= 1;
    }

    f.snapshot.selected_map_coord = {48, 32, 12};
    f.snapshot.selected_tile_summary = "unexplored | Dig: Channel | Water 4/7 | Stockpile";
    f.frame(2);
    phase3Click(f, "##ModernUiSelectedTileCapsule", "(48,32,Z:12) 未探索岩层 · 挖沟渠 · 积水 4/7 · 储藏区");
    {
        const UiCommand focus = singleCmd(CommandType::FocusCoord);
        require(focus.target_coord.x == 48 && focus.target_coord.y == 32 && focus.target_coord.z == 12,
                "translated compound tile summary button (with Dig subtype) emits FocusCoord");
    }
    f.snapshot.selected_tile_summary = "unexplored | Dig: UpStair";
    f.frame(2);
    phase3Click(f, "##ModernUiSelectedTileCapsule", "(48,32,Z:12) 未探索岩层 · 上行阶梯");
    (void)singleCmd(CommandType::FocusCoord);
    f.snapshot.selected_map_coord = {};
    f.snapshot.selected_tile_summary.clear();
    f.frame(2);

    // 10a-bis. 点击底部坞「系统 [Esc]」开/关菜单，验证 ImGui ColorStack 严格平衡
    phase3Click(f, "##ModernUiBottomDock", "系统 [Esc]");
    f.frame(2);
    require(activeWin("##ModernUiSystemMenu") && ImGui::GetCurrentContext()->ColorStack.Size == 0,
            "clicking bottom dock system button opens system menu with balanced ColorStack");
    phase3Click(f, "##ModernUiBottomDock", "系统 [Esc]");
    f.frame(2);
    require(!activeWin("##ModernUiSystemMenu") && ImGui::GetCurrentContext()->ColorStack.Size == 0,
            "clicking bottom dock system button again closes system menu with balanced ColorStack");

    // 10b. 无选中态无面板时，按 Esc 打开 ##ModernUiSystemMenu
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc opens modern system menu");
    f.frame(2);
    require(activeWin("##ModernUiSystemMenu"), "modern ESC system menu is active");

    // 10c. 点击 3 个保存按钮准确发出对应 TriggerSystemSave
    phase3Click(f, "##ModernUiSystemMenu", "保存当前进度");
    {
        const UiCommand cmd = singleCmd(CommandType::TriggerSystemSave);
        require(cmd.save_action == SystemSaveAction::SaveAndContinue, "SaveAndContinue emitted");
    }
    phase3Click(f, "##ModernUiSystemMenu", "保存并返回标题");
    {
        const UiCommand cmd = singleCmd(CommandType::TriggerSystemSave);
        require(cmd.save_action == SystemSaveAction::SaveAndReturnToTitle, "SaveAndReturnToTitle emitted");
    }
    phase3Click(f, "##ModernUiSystemMenu", "保存并退出游戏");
    {
        const UiCommand cmd = singleCmd(CommandType::TriggerSystemSave);
        require(cmd.save_action == SystemSaveAction::SaveAndQuitGame, "SaveAndQuitGame emitted");
    }

    // 10d. saving_in_progress = true 时渲染保存横幅并禁用重复保存点击
    f.snapshot.saving_in_progress = true;
    f.frame(2);
    require(activeWin("##ModernUiSavingBanner"), "saving banner active during save");
    f.commands.clear();
    phase3Click(f, "##ModernUiSystemMenu", "保存当前进度");
    f.frame(1);
    require(f.commands.empty(), "save button disabled while saving_in_progress");
    f.snapshot.saving_in_progress = false;
    f.frame(2);
    require(!activeWin("##ModernUiSavingBanner"), "saving banner disappears when save completes");

    // 10e. 点击「界面、缩放与热键设置」关闭系统菜单并打开设置抽屉；再按 Esc 依次关闭
    phase3Click(f, "##ModernUiSystemMenu", "界面、缩放与热键设置");
    f.frame(2);
    require(!activeWin("##ModernUiSystemMenu") && activeWin("##ModernUiSettingsDrawer"),
            "system menu settings button switches to settings drawer");
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes settings drawer");
    f.frame(2);
    require(!activeWin("##ModernUiSettingsDrawer"), "settings drawer closed");
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc reopens system menu");
    f.frame(2);
    require(activeWin("##ModernUiSystemMenu"), "system menu reopened");
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes system menu");
    f.frame(2);
    require(!activeWin("##ModernUiSystemMenu"), "system menu closed by Esc");

    SDL_SetRenderTarget(f.renderer, nullptr);
    SDL_DestroyTexture(target_texture);
}

void phase7ConstructionDock() {
    // 1. 验证 Phase 7 词表与拼音/首字母检索覆盖
    {
        I18nManager i18n;
        i18n.loadAll(MODERN_UI_SOURCE_DIR, "", MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json");
        require(i18n.translateTerm("Wall", GlossaryMode::GlossaryLookup) == "砌筑墙体", "Phase 7 Wall translation");
        require(i18n.translateTerm("TractionBench", GlossaryMode::GlossaryLookup) == "牵引床", "Phase 7 TractionBench translation");
        require(i18n.translateTerm("TrackStop", GlossaryMode::GlossaryLookup) == "轨道站", "Phase 7 TrackStop translation");
        require(i18n.translateTerm("GearAssembly", GlossaryMode::GlossaryLookup) == "齿轮组", "Phase 7 GearAssembly translation");
        require(i18n.translateTerm("SOAP_MAKER", GlossaryMode::GlossaryLookup) == "肥皂坊", "Phase 7 SOAP_MAKER translation");
        require(i18n.translateTerm("granite boulder", GlossaryMode::GlossaryLookup) == "花岗岩原石", "Phase 7 granite boulder translation");

        require(matchesTextOrPinyin("花岗岩", "hgy") && matchesTextOrPinyin("花岗岩", "huagang"),
                "Phase 7 pinyin matches 花岗岩");
        require(matchesTextOrPinyin("花岗岩原石", "huagang") && matchesTextOrPinyin("花岗岩原石", "hgyys"),
                "Phase 7 pinyin matches 花岗岩原石");
        require(matchesTextOrPinyin("拉杆", "lg") && matchesTextOrPinyin("拉杆", "lagan"),
                "Phase 7 pinyin matches 拉杆");
        require(matchesTextOrPinyin("吊桥", "dq") && matchesTextOrPinyin("吊桥", "diaoqiao"),
                "Phase 7 pinyin matches 吊桥");
        require(matchesTextOrPinyin("木匠坊", "mjf") && matchesTextOrPinyin("石匠坊", "sjf"),
                "Phase 7 pinyin matches 木匠坊 and 石匠坊");
        require(matchesTextOrPinyin("齿轮组", "clz") && matchesTextOrPinyin("舱口盖", "ckg"),
                "Phase 7 pinyin matches 齿轮组 and 舱口盖");
    }

    constexpr int width = 1280;
    constexpr int height = 800;
    Fixture f(width, height);
    auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
    require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "phase7 raster target");

    f.snapshot.in_fortress_mode = true;
    f.snapshot.ui_takeover_active = true;
    f.snapshot.takeover_scope = TakeoverScope::Fortress;
    f.snapshot.in_dwarfmode_default = true;
    f.snapshot.target_sim_fps = 100;
    f.snapshot.map_size_x = 128;
    f.snapshot.map_size_y = 128;
    f.snapshot.map_size_z = 80;
    f.snapshot.viewport.window_x = 0;
    f.snapshot.viewport.window_y = 0;
    f.snapshot.viewport.window_z = 50;
    f.snapshot.viewport.origin_x = 0;
    f.snapshot.viewport.origin_y = 0;
    f.snapshot.viewport.map_dim_x = 40;
    f.snapshot.viewport.map_dim_y = 25;
    f.snapshot.viewport.viewport_zoom_factor = 128;
    f.snapshot.viewport.logical_w = width;
    f.snapshot.viewport.logical_h = height;

    auto construction = std::make_shared<Phase7ConstructionSnapshot>();
    construction->generation = 1;
    construction->free_mechanism_count = 6;
    construction->free_minecart_count = 2;
    {
        CustomBuildingDefItem soap{};
        soap.is_furnace = false;
        soap.custom_type = 1;
        soap.code = "SOAP_MAKER";
        soap.raw_name = "Soap Maker's Workshop";
        soap.dim_x = 3;
        soap.dim_y = 3;
        construction->custom_buildings.push_back(soap);
    }
    {
        MaterialCandidateGroup granite{};
        granite.item_type = 5;
        granite.item_subtype = -1;
        granite.mat_type = 0;
        granite.mat_index = 42;
        granite.item_type_key = "BOULDER";
        granite.raw_name = "granite boulder";
        granite.display_name = "花岗岩原石";
        granite.available_count = 18;
        granite.nearest_distance = 7;
        granite.economic_warning = false;
        construction->material_groups.push_back(granite);

        MaterialCandidateGroup hematite{};
        hematite.item_type = 5;
        hematite.item_subtype = -1;
        hematite.mat_type = 0;
        hematite.mat_index = 99;
        hematite.item_type_key = "BOULDER";
        hematite.raw_name = "hematite boulder";
        hematite.display_name = "赤铁矿原石";
        hematite.available_count = 30;
        hematite.nearest_distance = 4;
        hematite.economic_warning = true;
        construction->material_groups.push_back(hematite);

        MaterialCandidateGroup granite_blocks{};
        granite_blocks.item_type = 6;
        granite_blocks.item_subtype = -1;
        granite_blocks.mat_type = 0;
        granite_blocks.mat_index = 42;
        granite_blocks.item_type_key = "BLOCKS";
        granite_blocks.raw_name = "granite blocks";
        granite_blocks.display_name = "";
        granite_blocks.available_count = 24;
        granite_blocks.nearest_distance = 9;
        granite_blocks.economic_warning = false;
        construction->material_groups.push_back(granite_blocks);
    }
    {
        MechanismTriggerItem trig{};
        trig.building_id = 501;
        trig.is_pressure_plate = false;
        trig.display_name = "大门拉杆";
        trig.x = 12;
        trig.y = 8;
        trig.z = 50;
        trig.constructed = true;
        construction->triggers.push_back(trig);

        MechanismLinkableTarget bridge{};
        bridge.building_id = 602;
        bridge.display_name = "主城吊桥";
        bridge.building_type_key = "Bridge";
        bridge.x = 20;
        bridge.y = 8;
        bridge.z = 50;
        bridge.distance_to_trigger = 8;
        bridge.already_linked_to_selected = false;
        construction->linkable_targets.push_back(bridge);
    }
    {
        HaulingRouteSummary route{};
        route.route_id = 701;
        route.name = "铁矿运输线";
        route.assigned_minecarts = 1;
        HaulingStopSummary stop{};
        stop.stop_id = 711;
        stop.name = "矿坑装车点";
        stop.x = 5;
        stop.y = 5;
        stop.z = 50;
        stop.linked_stockpiles = 1;
        route.stops.push_back(stop);
        construction->hauling_routes.push_back(route);
    }
    f.snapshot.construction = construction;

    ModConfig config;
    config.custom_font_path = testLatinFontPath();
    config.custom_glossary_path = MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json";
    ImGuiMemFreeFunc free_fn;
    ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
    ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
    f.init(config);
    ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
    ImGui::SetCurrentContext(phase3Context);
    f.frame(3);

    auto activeWin = [](const char* name) {
        for (auto w : GImGui->Windows) {
            if (w->Active && std::string(w->Name) == name) return true;
        }
        return false;
    };
    auto sendKey = [&](SDL_Keycode sym, bool down, Uint16 mod = KMOD_NONE) {
        SDL_Event e{};
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.windowID = SDL_GetWindowID(f.window);
        e.key.keysym.sym = sym;
        e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
        e.key.keysym.mod = mod;
        e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        return f.frontend.processSdlEvent(e);
    };
    auto sendText = [&](const char* txt) {
        SDL_Event e{};
        e.type = SDL_TEXTINPUT;
        e.text.windowID = SDL_GetWindowID(f.window);
        std::snprintf(e.text.text, sizeof(e.text.text), "%s", txt);
        require(f.frontend.processSdlEvent(e), "Phase 7 text input consumed");
        f.frame(2);
    };
    auto singleCmd = [&](CommandType type) -> UiCommand {
        f.frame(1);
        require(f.commands.size() == 1 && f.commands[0].type == type,
                "Phase 7 expected single matching command");
        UiCommand c = f.commands[0];
        f.commands.clear();
        return c;
    };

    // 2. 常规未打开抽屉时非小地图门控位为 kDemandNone（小地图默认开启时置位 kDemandMinimap）
    {
        const FrontendDemandState d = f.frontend.demandState();
        require((d.flags & ~kDemandMinimap) == kDemandNone && !d.blueprint_query.active && d.selected_trigger_building_id == -1,
                "Phase 7 idle demandState must have no panel demand flags with inactive blueprint_query");
    }

    // 3. 点击底坞「挖掘 [B]」+ 切换优先级 2 + auto_mine_veins + 地图拖拽 (4,4)->(8,6) 发出 ApplyDesignationBox
    phase3Click(f, "##ModernUiBottomDock", "挖掘 [B]");
    f.frame(2);
    require(activeWin("##ModernUiConstructionDock"), "clicking bottom dock 挖掘 [B] opens M6 drawer");
    require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandNone, "Designation tab keeps panel demand flags kDemandNone");

    // 验证快捷键 B 可关闭再重新打开
    require(sendKey(SDLK_b, true) && sendKey(SDLK_b, false), "B hotkey toggles M6 off");
    f.frame(2);
    require(!activeWin("##ModernUiConstructionDock"), "B hotkey closes M6 drawer");
    require(sendKey(SDLK_b, true) && sendKey(SDLK_b, false), "B hotkey reopens M6");
    f.frame(2);
    require(activeWin("##ModernUiConstructionDock"), "B hotkey reopens M6 drawer");

    phase3Click(f, "##ModernUiConstructionDock", "2##Prio2");
    phase3Click(f, "##ModernUiConstructionDock", "自动追踪矿脉");
    phase3Click(f, "##M6DesigPane", "挖矿");
    f.frame(2);

    // 拖拽地图 (4,4) -> (8,6)（像素 (144,144) -> (272,208)，远离底部抽屉 y>=444）
    f.commands.clear();
    require(f.motion(144, 144), "drag start hover consumed");
    require(f.button(144, 144, true, SDL_BUTTON_LEFT), "drag start down consumed");
    f.frame(1);
    require(f.motion(272, 208), "drag move consumed");
    f.frame(1);
    require(activeWin("##ModernUiBlueprintPreviewCanvas"), "designation preview canvas renders during drag");
    require(f.button(272, 208, false, SDL_BUTTON_LEFT), "drag release consumed");
    {
        const UiCommand cmd = singleCmd(CommandType::ApplyDesignationBox);
        require(cmd.phase7.designation_tool == DesignationTool::Mine &&
                cmd.phase7.priority == 2 &&
                cmd.phase7.auto_mine_veins &&
                cmd.phase7.corner_ax == 4 && cmd.phase7.corner_ay == 4 && cmd.phase7.corner_az == 50 &&
                cmd.phase7.corner_bx == 8 && cmd.phase7.corner_by == 6 && cmd.phase7.corner_bz == 50,
                "Phase 7 designation box drag emits exact Mine command with priority 2 and auto_mine_veins");
    }
    require(ImGui::GetCurrentContext()->ColorStack.Size == 0, "ColorStack balanced after designation drag");

    // 4. 点击「建造 [V]」-> 拼音搜索 "sjf" 选中石匠坊 -> 关闭自动选材 -> 点击地图弹出选材弹窗 -> 拼音搜索 "huagang" 选花岗岩原石
    phase3Click(f, "##ModernUiBottomDock", "建造 [V]");
    f.frame(2);
    require((f.frontend.demandState().flags & kDemandPhase7Construction) != 0,
            "Blueprint tab sets kDemandPhase7Construction");

    phase3Click(f, "##ModernUiConstructionDock", "##M6BlueprintSearch");
    sendText("sjf");
    phase3Click(f, "##M6BlueprintPane", "石匠坊");
    f.frame(2);

    // 悬停地图格 (10, 8) -> 像素 (336, 272)，核对 blueprint_query 精准上报
    require(f.motion(336, 272), "blueprint hover motion consumed");
    f.frame(1);
    {
        const FrontendDemandState d = f.frontend.demandState();
        require((d.flags & kDemandPhase7Construction) != 0 &&
                d.blueprint_query.active &&
                d.blueprint_query.spec.kind == BlueprintKind::Workshop &&
                d.blueprint_query.spec.subtype == 2 &&
                d.blueprint_query.anchor_x == 10 &&
                d.blueprint_query.anchor_y == 8 &&
                d.blueprint_query.anchor_z == 50,
                "active Masons blueprint reports exact FrontendBlueprintQuery");
    }

    // 填充合法占地掩码并关闭「就近自动选材」
    construction->footprint.valid_query = true;
    construction->footprint.origin_x = 10;
    construction->footprint.origin_y = 8;
    construction->footprint.origin_z = 50;
    construction->footprint.width = 3;
    construction->footprint.height = 3;
    construction->footprint.requires_material = true;
    construction->footprint.tiles_free = true;
    construction->footprint.has_support = true;
    construction->footprint.materials_available = true;
    construction->footprint.can_place = true;
    construction->footprint.tile_valid_mask.assign(9, 1u);
    f.frame(1);
    require(activeWin("##ModernUiBlueprintPreviewCanvas"), "blueprint footprint preview canvas active");

    phase3Click(f, "##ModernUiConstructionDock", "就近自动选材");
    f.frame(1);
    f.commands.clear();

    // 左键点击地图 (10, 8) 锁定锚点并打开 ##ModernUiMaterialPicker
    require(f.motion(336, 272), "blueprint click hover");
    require(f.button(336, 272, true, SDL_BUTTON_LEFT), "blueprint click down");
    require(f.button(336, 272, false, SDL_BUTTON_LEFT), "blueprint click up");
    f.frame(2);
    require(f.commands.empty(), "manual material picker delays PlaceBlueprint until material chosen");
    require(activeWin("##ModernUiMaterialPicker"), "##ModernUiMaterialPicker opens on map click");

    // 在选材弹窗用拼音过滤 "huagang" 并点击花岗岩原石
    phase3Click(f, "##ModernUiMaterialPicker", "##M6MaterialSearch");
    sendText("huagang");
    phase3Click(f, "##M6MaterialList", "花岗岩原石 · 原石  [库存 18 · 距 7 格]##MatRow0");
    {
        const UiCommand cmd = singleCmd(CommandType::PlaceBlueprint);
        require(cmd.target_coord.x == 10 && cmd.target_coord.y == 8 && cmd.target_coord.z == 50 &&
                cmd.phase7.blueprint.kind == BlueprintKind::Workshop &&
                cmd.phase7.blueprint.subtype == 2 &&
                !cmd.phase7.material.auto_closest &&
                cmd.phase7.material.item_type == 5 &&
                cmd.phase7.material.mat_type == 0 &&
                cmd.phase7.material.mat_index == 42,
                "material picker emits exact PlaceBlueprint with chosen granite boulder MaterialChoice");
    }
    f.frame(2);
    require(!activeWin("##ModernUiMaterialPicker"), "material picker closes after choosing material");

    // 4b. 验证 display_name 为空的 "granite blocks" (BLOCKS) 在 GlossaryLookup 模式下通过类别拼音 "zk" 检索并渲染为 "花岗岩砖块 · 砖块"
    require(f.frontend.currentConfig().glossary_mode == GlossaryMode::GlossaryLookup,
            "Phase 7 default glossary mode is GlossaryLookup");
    f.commands.clear();
    require(f.motion(336, 272) && f.button(336, 272, true, SDL_BUTTON_LEFT) && f.button(336, 272, false, SDL_BUTTON_LEFT),
            "reopen material picker for blocks translation test");
    f.frame(2);
    require(activeWin("##ModernUiMaterialPicker"), "material picker reopens for granite blocks test");
    phase3Click(f, "##ModernUiMaterialPicker", "×##M6MatClear");
    phase3Click(f, "##ModernUiMaterialPicker", "##M6MaterialSearch");
    sendText("zk");
    phase3Click(f, "##M6MaterialList", "花岗岩砖块 · 砖块  [库存 24 · 距 9 格]##MatRow0");
    {
        const UiCommand cmd = singleCmd(CommandType::PlaceBlueprint);
        require(!cmd.phase7.material.auto_closest &&
                cmd.phase7.material.item_type == 6 &&
                cmd.phase7.material.mat_type == 0 &&
                cmd.phase7.material.mat_index == 42,
                "material picker translates empty-display_name granite blocks and matches category pinyin zk");
    }
    f.frame(2);
    require(!activeWin("##ModernUiMaterialPicker"), "material picker closes after choosing granite blocks");

    // 5. 无需建材的农田 FarmPlot 原地按下保持默认 3x3 尺寸，松开直接放置发出 PlaceBlueprint
    phase3Click(f, "##ModernUiConstructionDock", "×##M6BpClear");
    phase3Click(f, "##ModernUiConstructionDock", "农田道路桥梁");
    phase3Click(f, "##M6BlueprintPane", "农田");
    f.frame(2);
    f.commands.clear();
    // 点击 (12, 10) -> 像素 (400, 336)
    require(f.motion(400, 336), "farm hover");
    require(f.button(400, 336, true, SDL_BUTTON_LEFT), "farm down");
    f.frame(1);
    {
        const FrontendDemandState d = f.frontend.demandState();
        require(d.blueprint_query.active &&
                d.blueprint_query.spec.kind == BlueprintKind::FarmPlot &&
                d.blueprint_query.anchor_x == 12 && d.blueprint_query.anchor_y == 10 &&
                d.blueprint_query.spec.width == 3 && d.blueprint_query.spec.height == 3,
                "pressing resizable FarmPlot in place preserves default 3x3 footprint");
    }
    require(f.button(400, 336, false, SDL_BUTTON_LEFT), "farm up");
    {
        const UiCommand cmd = singleCmd(CommandType::PlaceBlueprint);
        require(cmd.target_coord.x == 12 && cmd.target_coord.y == 10 && cmd.target_coord.z == 50 &&
                cmd.phase7.blueprint.kind == BlueprintKind::FarmPlot &&
                cmd.phase7.blueprint.width == 3 && cmd.phase7.blueprint.height == 3,
                "FarmPlot places directly without material picker");
    }
    require(!activeWin("##ModernUiMaterialPicker"), "FarmPlot never opens material picker");

    // 5b. 轨道站摩擦合法档位对齐（50000 点击一次回绕至 10）与射箭机 1x1 占地对齐
    phase3Click(f, "##ModernUiConstructionDock", "陷阱攻城");
    phase3Click(f, "##M6BlueprintPane", "轨道站");
    f.frame(2);
    phase3Click(f, "##ModernUiConstructionDock", "摩擦:50000##TsFric");
    f.frame(1);
    f.commands.clear();
    require(f.motion(336, 272) && f.button(336, 272, true, SDL_BUTTON_LEFT) && f.button(336, 272, false, SDL_BUTTON_LEFT),
            "click map to open picker for TrackStop");
    f.frame(2);
    require(activeWin("##ModernUiMaterialPicker"), "TrackStop opens material picker when manual mode active");
    phase3Click(f, "##ModernUiMaterialPicker", "任意可用材料（就近自动挑拣）");
    {
        const UiCommand cmd = singleCmd(CommandType::PlaceBlueprint);
        require(cmd.phase7.blueprint.kind == BlueprintKind::Trap &&
                cmd.phase7.blueprint.subtype == 5 &&
                cmd.phase7.blueprint.track_stop_friction == 10,
                "TrackStop friction toggle wraps from 50000 to legal tier 10");
    }
    f.frame(2);

    phase3Click(f, "##M6BlueprintPane", "射箭机");
    f.frame(2);
    require(f.motion(336, 272), "hover map with Bolt Thrower blueprint");
    f.frame(1);
    {
        const FrontendDemandState d = f.frontend.demandState();
        require(d.blueprint_query.active &&
                d.blueprint_query.spec.kind == BlueprintKind::SiegeEngine &&
                d.blueprint_query.spec.subtype == 2 &&
                d.blueprint_query.spec.direction == 0 &&
                d.blueprint_query.spec.width == 1 &&
                d.blueprint_query.spec.height == 1,
                "Bolt Thrower blueprint defaults to 1x1 North");
        const char* const kCardinalLabels[4] = {
            "朝向:向北 [R]##BpRot",
            "朝向:向东 [R]##BpRot",
            "朝向:向南 [R]##BpRot",
            "朝向:向西 [R]##BpRot",
        };
        for (int step = 0; step < 4; ++step) {
            phase3Click(f, "##ModernUiConstructionDock", kCardinalLabels[step]);
            f.frame(1);
            const FrontendDemandState rot = f.frontend.demandState();
            require(rot.blueprint_query.spec.direction == ((step + 1) & 3),
                    "SiegeEngine rotates clockwise N->E->S->W");
        }
    }

    // 5c. 螺旋水泵与滚筒输送带顺时针旋转方向文案与宽高切换对齐 DF/DFHack
    phase3Click(f, "##ModernUiConstructionDock", "机械动力");
    phase3Click(f, "##M6BlueprintPane", "螺旋水泵");
    f.frame(2);
    {
        const char* const kScrewPumpLabels[4] = {
            "朝向:从北取水 [R]##BpRot",
            "朝向:从东取水 [R]##BpRot",
            "朝向:从南取水 [R]##BpRot",
            "朝向:从西取水 [R]##BpRot",
        };
        const int32_t expected_w[4] = {1, 2, 1, 2};
        const int32_t expected_h[4] = {2, 1, 2, 1};
        for (int step = 0; step < 4; ++step) {
            const FrontendDemandState cur = f.frontend.demandState();
            require(cur.blueprint_query.spec.kind == BlueprintKind::Mechanical &&
                    cur.blueprint_query.spec.subtype == 33 &&
                    cur.blueprint_query.spec.direction == step &&
                    cur.blueprint_query.spec.width == expected_w[step] &&
                    cur.blueprint_query.spec.height == expected_h[step],
                    "ScrewPump orientation and WxH match df::screw_pump_direction");
            phase3Click(f, "##ModernUiConstructionDock", kScrewPumpLabels[step]);
            f.frame(1);
        }
    }

    phase3Click(f, "##M6BlueprintPane", "滚筒输送带");
    f.frame(2);
    {
        const char* const kRollersLabels[4] = {
            "朝向:北→南推送 [R]##BpRot",
            "朝向:东→西推送 [R]##BpRot",
            "朝向:南→北推送 [R]##BpRot",
            "朝向:西→东推送 [R]##BpRot",
        };
        const int32_t expected_w[4] = {1, 3, 1, 3};
        const int32_t expected_h[4] = {3, 1, 3, 1};
        for (int step = 0; step < 4; ++step) {
            const FrontendDemandState cur = f.frontend.demandState();
            require(cur.blueprint_query.spec.kind == BlueprintKind::Mechanical &&
                    cur.blueprint_query.spec.subtype == 50 &&
                    cur.blueprint_query.spec.direction == step &&
                    cur.blueprint_query.spec.width == expected_w[step] &&
                    cur.blueprint_query.spec.height == expected_h[step],
                    "Rollers orientation and WxH match DFHack getCorrectSize");
            phase3Click(f, "##ModernUiConstructionDock", kRollersLabels[step]);
            f.frame(1);
        }
        // 滚筒在南北纵向 (dir=0) 缩至 1x1 再加长应增加 height 而非 width
        phase3Click(f, "##ModernUiConstructionDock", "-##LenDec");
        phase3Click(f, "##ModernUiConstructionDock", "-##LenDec");
        f.frame(1);
        phase3Click(f, "##ModernUiConstructionDock", "+##LenInc");
        f.frame(1);
        const FrontendDemandState grown = f.frontend.demandState();
        require(grown.blueprint_query.spec.direction == 0 &&
                grown.blueprint_query.spec.width == 1 &&
                grown.blueprint_query.spec.height == 2,
                "Rollers length increment at 1x1 respects N/S direction axis");
    }

    // 5d. 跨蓝图切换不误用上一蓝图 (Door 1x1) 残留的 blocked_tile 拦截当前蓝图 (Chair 1x1)，
    // 且选材弹窗在新快照到达前不暴露上一蓝图候选材料
    {
        auto hasWidget = [&](const char* window, const char* label) {
            auto* w = phase3Window(window);
            f.motion(0, 0);
            GImGui->DebugLocateId = ImHashStr(label, 0, w->ID);
            GImGui->DebugLocateFrames = 2;
            f.frame();
            const bool found = (GImGui->DebugLocateId == 0);
            GImGui->DebugLocateId = 0;
            GImGui->DebugLocateFrames = 0;
            return found;
        };

        construction->footprint = BlueprintFootprintPreview{};
        construction->footprint.valid_query = true;
        construction->footprint.queried_kind = BlueprintKind::Furniture;
        construction->footprint.queried_subtype = 8; // Door
        construction->footprint.queried_custom_type = -1;
        construction->footprint.queried_direction = 0;
        construction->footprint.origin_x = 10;
        construction->footprint.origin_y = 8;
        construction->footprint.origin_z = 50;
        construction->footprint.width = 1;
        construction->footprint.height = 1;
        construction->footprint.can_place = false;
        construction->footprint.blocked_reason_key = "blocked_tile";
        construction->footprint.tile_valid_mask = {0u};

        phase3Click(f, "##ModernUiConstructionDock", "生活家具");
        phase3Click(f, "##M6BlueprintPane", "座椅");
        phase3Click(f, "##ModernUiConstructionDock", "就近自动选材");
        f.frame(2);
        f.commands.clear();
        require(f.motion(336, 272) && f.button(336, 272, true, SDL_BUTTON_LEFT) && f.button(336, 272, false, SDL_BUTTON_LEFT),
                "click map for Chair with stale Door blocked_tile");
        {
            const UiCommand cmd = singleCmd(CommandType::PlaceBlueprint);
            require(cmd.phase7.blueprint.kind == BlueprintKind::Furniture &&
                    cmd.phase7.blueprint.subtype == 0 &&
                    cmd.target_coord.x == 10 && cmd.target_coord.y == 8,
                    "stale Door blocked_tile must not block Chair placement");
        }
        // 恢复手动选材状态，用仍是 Door 的旧快照打开 Chair 选材弹窗：不得暴露旧蓝图候选材料
        phase3Click(f, "##ModernUiConstructionDock", "就近自动选材");
        f.frame(1);
        construction->footprint.can_place = true;
        construction->footprint.blocked_reason_key.clear();
        construction->footprint.tile_valid_mask = {1u};
        f.commands.clear();
        require(f.motion(336, 272) && f.button(336, 272, true, SDL_BUTTON_LEFT) && f.button(336, 272, false, SDL_BUTTON_LEFT),
                "open Chair material picker while snapshot still belongs to Door");
        f.frame(2);
        require(activeWin("##ModernUiMaterialPicker"), "Chair material picker opens");
        if (hasWidget("##ModernUiMaterialPicker", "×##M6MatClear")) {
            phase3Click(f, "##ModernUiMaterialPicker", "×##M6MatClear");
            f.frame(1);
        }
        require(!hasWidget("##M6MaterialList", "赤铁矿原石 · 原石  [库存 30 · 距 4 格] [经济矿石]##MatRow0") &&
                !hasWidget("##M6MaterialList", "花岗岩原石 · 原石  [库存 18 · 距 7 格]##MatRow1"),
                "material picker must not expose stale blueprint candidates before matching snapshot arrives");
        // 新快照到达并匹配 Chair 后，候选材料立即恢复渲染
        construction->footprint.queried_subtype = 0; // Chair
        f.frame(2);
        require(hasWidget("##M6MaterialList", "赤铁矿原石 · 原石  [库存 30 · 距 4 格] [经济矿石]##MatRow0") &&
                hasWidget("##M6MaterialList", "花岗岩原石 · 原石  [库存 18 · 距 7 格]##MatRow1"),
                "material picker shows candidates once snapshot matches pending blueprint");
        phase3Click(f, "##ModernUiMaterialPicker", "×##CloseMatPicker");
        f.frame(1);
        construction->footprint = BlueprintFootprintPreview{};
    }

    // 6. 机关分页：轨道站同步编辑 + 选中拉杆 -> LinkMechanismTrigger + PullLever；货运子栏 -> CreateHaulingRoute + AddHaulingStop
    f.snapshot.selected_building = SelectedBuildingCard{};
    f.snapshot.selected_building.present = true;
    f.snapshot.selected_building.building_id = 808;
    f.snapshot.selected_building.raw_name = "Custom Stop";
    f.snapshot.selected_building.raw_type_name = "Trap";
    f.snapshot.selected_building.is_track_stop = true;
    f.snapshot.selected_building.track_stop_friction = 10;
    f.snapshot.selected_building.track_stop_dump = TrackDumpDir::North;

    phase3Click(f, "##ModernUiBottomDock", "机关 [M]");
    f.frame(2);
    require((f.frontend.demandState().flags & kDemandPhase7Mechanisms) != 0,
            "Mechanisms tab sets kDemandPhase7Mechanisms");

    // 轨道站编辑器自动同步摩擦 10 与向北倾倒；仅修改摩擦到 50 后应用，完整保留向北倾倒
    phase3Locate(f, "##ModernUiConstructionDock", "向北倾倒##CfgDump");
    phase3Click(f, "##ModernUiConstructionDock", "轨道站摩擦:10##CfgFric");
    f.frame(1);
    phase3Click(f, "##ModernUiConstructionDock", "应用轨道站配置");
    {
        const UiCommand cmd = singleCmd(CommandType::ConfigureTrackStop);
        require(cmd.phase7.target_building_id == 808 &&
                cmd.phase7.blueprint.track_stop_friction == 50 &&
                cmd.phase7.blueprint.track_stop_dump == TrackDumpDir::North,
                "TrackStop quick editor syncs selected building and preserves dump direction when editing friction");
    }

    // 关闭重开 M6 且同一轨道站 #808 在快照中倾倒方向从 North 变为 East 后，单改摩擦不会覆盖 East
    phase3Click(f, "##ModernUiConstructionDock", "×##CloseM6");
    f.frame(2);
    require(!activeWin("##ModernUiConstructionDock"), "M6 drawer closes before track stop resync test");
    f.snapshot.selected_building.track_stop_friction = 10;
    f.snapshot.selected_building.track_stop_dump = TrackDumpDir::East;
    phase3Click(f, "##ModernUiBottomDock", "机关 [M]");
    f.frame(2);
    phase3Locate(f, "##ModernUiConstructionDock", "向东倾倒##CfgDump");
    phase3Click(f, "##ModernUiConstructionDock", "轨道站摩擦:10##CfgFric");
    f.frame(1);
    phase3Click(f, "##ModernUiConstructionDock", "应用轨道站配置");
    {
        const UiCommand cmd = singleCmd(CommandType::ConfigureTrackStop);
        require(cmd.phase7.target_building_id == 808 &&
                cmd.phase7.blueprint.track_stop_friction == 50 &&
                cmd.phase7.blueprint.track_stop_dump == TrackDumpDir::East,
                "reopening M6 resyncs same TrackStop from snapshot and preserves updated East dump");
    }
    // 面板保持打开时，外部直接更新同一轨道站快照倾倒方向也自动重新同步
    f.snapshot.selected_building.track_stop_dump = TrackDumpDir::South;
    f.frame(2);
    phase3Locate(f, "##ModernUiConstructionDock", "向南倾倒##CfgDump");
    f.snapshot.selected_building = SelectedBuildingCard{};
    f.frame(1);

    phase3Click(f, "##M6MechLeft", "大门拉杆 #501 [完工 · 待机]##TrigSel", {501});
    f.frame(1);
    require(f.frontend.demandState().selected_trigger_building_id == 501,
            "selecting trigger updates demandState.selected_trigger_building_id");

    phase3Click(f, "##M6MechRight", "连线绑定", {602});
    {
        const UiCommand cmd = singleCmd(CommandType::LinkMechanismTrigger);
        require(cmd.phase7.trigger_building_id == 501 && cmd.phase7.target_building_id == 602,
                "LinkMechanismTrigger binds lever 501 to bridge 602");
    }

    phase3Click(f, "##M6MechLeft", "拉动拉杆", {501});
    {
        const UiCommand cmd = singleCmd(CommandType::PullLever);
        require(cmd.phase7.trigger_building_id == 501 && !cmd.phase7.cancel_pull,
                "PullLever emitted for lever 501");
    }

    // 切换到货运路线子栏
    phase3Click(f, "##ModernUiConstructionDock", "矿车货运路线");
    f.frame(2);
    {
        const FrontendDemandState d = f.frontend.demandState();
        require((d.flags & kDemandPhase7Hauling) != 0 && (d.flags & kDemandPhase7Mechanisms) == 0,
                "Hauling sub-tab sets kDemandPhase7Hauling exclusively");
    }
    phase3Click(f, "##ModernUiConstructionDock", "##M6NewRouteName");
    sendText("OreLine");
    phase3Click(f, "##ModernUiConstructionDock", "新建路线");
    {
        const UiCommand cmd = singleCmd(CommandType::CreateHaulingRoute);
        require(cmd.phase7.route_or_stop_name == "OreLine" && cmd.phase7.assign_free_minecart,
                "CreateHaulingRoute emits exact route name");
    }

    f.snapshot.selected_map_coord = {15, 9, 50};
    f.frame(1);
    phase3Click(f, "##M6HaulingList", "添加当前格站点", {701});
    {
        const UiCommand cmd = singleCmd(CommandType::AddHaulingStop);
        require(cmd.phase7.route_id == 701 &&
                cmd.phase7.route_or_stop_name.empty() &&
                cmd.phase7.assign_free_minecart &&
                cmd.target_coord.x == 15 && cmd.target_coord.y == 9 && cmd.target_coord.z == 50,
                "AddHaulingStop emits exact route_id, blank default name, assign_free_minecart=true, and selected map coordinate");
    }

    // 关闭「自动分配矿车」后，空名称新建路线与添加站点均透传空名且 assign_free_minecart == false
    phase3Click(f, "##ModernUiConstructionDock", "自动分配矿车");
    f.frame(1);
    phase3Click(f, "##ModernUiConstructionDock", "新建路线");
    {
        const UiCommand cmd = singleCmd(CommandType::CreateHaulingRoute);
        require(cmd.phase7.route_or_stop_name.empty() && !cmd.phase7.assign_free_minecart,
                "blank CreateHaulingRoute emits empty name and assign_free_minecart=false");
    }
    phase3Click(f, "##M6HaulingList", "添加当前格站点", {701});
    {
        const UiCommand cmd = singleCmd(CommandType::AddHaulingStop);
        require(cmd.phase7.route_id == 701 &&
                cmd.phase7.route_or_stop_name.empty() &&
                !cmd.phase7.assign_free_minecart,
                "AddHaulingStop propagates assign_free_minecart=false and empty default name");
    }

    // 7. Esc 与右键逐级取消链（关选材弹窗 -> 退激活工具 -> 关建造抽屉）+ ColorStack 平衡
    phase3Click(f, "##ModernUiBottomDock", "建造 [V]");
    f.frame(2);
    phase3Click(f, "##ModernUiConstructionDock", "生产车间");
    phase3Click(f, "##M6BlueprintPane", "石匠坊");
    f.frame(2);
    // 手动选材已关闭，点击地图打开选材弹窗
    require(f.motion(336, 272) && f.button(336, 272, true, SDL_BUTTON_LEFT) && f.button(336, 272, false, SDL_BUTTON_LEFT),
            "open material picker for Esc cancel chain");
    f.frame(2);
    require(activeWin("##ModernUiMaterialPicker"), "material picker open before Esc #1");

    // Esc #1 -> 关闭选材弹窗
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc #1 closes material picker");
    f.frame(2);
    require(!activeWin("##ModernUiMaterialPicker") &&
            f.frontend.demandState().blueprint_query.active &&
            activeWin("##ModernUiConstructionDock"),
            "Esc #1 closes picker only, keeps blueprint tool and drawer");

    // Esc #2 -> 退出激活蓝图工具
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc #2 exits active blueprint tool");
    f.frame(2);
    require(!f.frontend.demandState().blueprint_query.active && activeWin("##ModernUiConstructionDock"),
            "Esc #2 clears active blueprint tool while keeping drawer open");

    // Esc #3 -> 关闭建造抽屉
    require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc #3 closes construction drawer");
    f.frame(2);
    require(!activeWin("##ModernUiConstructionDock") && (f.frontend.demandState().flags & ~kDemandMinimap) == kDemandNone,
            "Esc #3 closes construction drawer and restores panel demand flags to kDemandNone");

    // 右键单击逐级取消链验证
    require(sendKey(SDLK_v, true) && sendKey(SDLK_v, false), "V hotkey opens Blueprint tab");
    f.frame(2);
    phase3Click(f, "##M6BlueprintPane", "石匠坊");
    f.frame(2);
    require(f.motion(336, 272) && f.button(336, 272, true, SDL_BUTTON_LEFT) && f.button(336, 272, false, SDL_BUTTON_LEFT),
            "open material picker for right-click cancel chain");
    f.frame(2);
    require(activeWin("##ModernUiMaterialPicker"), "material picker open before right-click #1");

    auto rightClickMap = [&](int x, int y) {
        require(f.motion(x, y), "rc hover");
        require(f.button(x, y, true, SDL_BUTTON_RIGHT), "rc down");
        require(f.button(x, y, false, SDL_BUTTON_RIGHT), "rc up");
        f.frame(2);
    };
    rightClickMap(80, 120);
    require(!activeWin("##ModernUiMaterialPicker") && f.frontend.demandState().blueprint_query.active,
            "right-click #1 closes material picker");
    rightClickMap(80, 120);
    require(!f.frontend.demandState().blueprint_query.active && activeWin("##ModernUiConstructionDock"),
            "right-click #2 exits active blueprint tool");
    rightClickMap(80, 120);
    require(!activeWin("##ModernUiConstructionDock") && (f.frontend.demandState().flags & ~kDemandMinimap) == kDemandNone,
            "right-click #3 closes construction drawer");

    require(ImGui::GetCurrentContext()->ColorStack.Size == 0, "ColorStack strictly balanced at end of Phase 7 test");

    SDL_SetRenderTarget(f.renderer, nullptr);
    SDL_DestroyTexture(target_texture);
}

void phase8ZonesInspectorStocks() {
    // 1. 验证 Phase 8 词表翻译与新增 UI/词表汉字拼音覆盖无缺失（含全文件汉字扫描校验）
    {
        I18nManager i18n;
        i18n.loadAll(MODERN_UI_SOURCE_DIR, "", MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json");
        require(i18n.translateTerm("Plump Helmet", GlossaryMode::GlossaryLookup) == "肥满菇", "Phase 8 Plump Helmet translation");
        require(i18n.translateTerm("Calcite", GlossaryMode::GlossaryLookup) == "方解石", "Phase 8 Calcite translation");
        require(i18n.translateTerm("Tetrahedrite", GlossaryMode::GlossaryLookup) == "黝铜矿", "Phase 8 Tetrahedrite translation");
        require(i18n.translateTerm("STRENGTH", GlossaryMode::GlossaryLookup) == "力量", "Phase 8 STRENGTH translation");
        require(i18n.translateTerm("PrayOrMeditate", GlossaryMode::GlossaryLookup) == "祈祷冥想", "Phase 8 PrayOrMeditate translation");
        require(i18n.translateTerm("BeCreative", GlossaryMode::GlossaryLookup) == "发挥创造力", "inspector need enum is translated");
        require(i18n.translateTerm("relation chat", GlossaryMode::GlossaryLookup) == "交谈或探访", "inspector thought category is translated");
        require(i18n.translateTerm("relation chat", GlossaryMode::Original) == "relation chat", "original thought category is preserved");
        require(matchesTextOrPinyin("肥满菇", "fmg") && matchesTextOrPinyin("肥满菇", "feimangu"), "Phase 8 pinyin 肥满菇");
        require(matchesTextOrPinyin("黝铜矿", "ytk") && matchesTextOrPinyin("黝铜矿", "youtongkuang"), "Phase 8 pinyin 黝铜矿");
        require(matchesTextOrPinyin("祈祷冥想", "qdmx") && matchesTextOrPinyin("祈祷冥想", "qidaomingxiang"), "Phase 8 pinyin 祈祷冥想");
        require(matchesTextOrPinyin("驱逐离境", "qzlj") && matchesTextOrPinyin("涂刷防区", "tsfq"), "Phase 8 pinyin 驱逐离境/涂刷防区");

        // 扫描 zh_CN_glossary.json 中出现的全部汉字，确保均在 kHanziPinyinTable 中可被拼音匹配
        std::ifstream gfs(MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json", std::ios::binary);
        require(gfs.is_open(), "open zh_CN_glossary.json for pinyin coverage check");
        const std::string gtxt((std::istreambuf_iterator<char>(gfs)), std::istreambuf_iterator<char>());
        size_t checked_hanzi = 0;
        for (size_t i = 0; i + 2 < gtxt.size();) {
            const unsigned char b0 = static_cast<unsigned char>(gtxt[i]);
            if ((b0 & 0xF0u) == 0xE0u) {
                const unsigned char b1 = static_cast<unsigned char>(gtxt[i + 1]);
                const unsigned char b2 = static_cast<unsigned char>(gtxt[i + 2]);
                if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                    const uint32_t cp = (static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
                                        (static_cast<uint32_t>(b1 & 0x3Fu) << 6) |
                                        static_cast<uint32_t>(b2 & 0x3Fu);
                    if (cp >= 0x4E00u && cp <= 0x9FFFu) {
                        const std::string single_char = gtxt.substr(i, 3);
                        bool has_py = false;
                        for (char c = 'a'; c <= 'z'; ++c) {
                            char q[2] = {c, '\0'};
                            if (matchesTextOrPinyin(single_char, q)) {
                                has_py = true;
                                break;
                            }
                        }
                        require(has_py, "every Hanzi in zh_CN_glossary.json must be covered by kHanziPinyinTable");
                        ++checked_hanzi;
                    }
                    i += 3;
                    continue;
                }
            }
            ++i;
        }
        require(checked_hanzi > 500, "glossary Hanzi scan exercised");
    }

    auto runForResolution = [](int width, int height) {
        Fixture f(width, height);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "phase8 raster target");

        f.snapshot.in_fortress_mode = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.target_sim_fps = 100;
        f.snapshot.map_size_x = 128;
        f.snapshot.map_size_y = 128;
        f.snapshot.map_size_z = 80;
        f.snapshot.viewport.window_x = 0;
        f.snapshot.viewport.window_y = 0;
        f.snapshot.viewport.window_z = 50;
        f.snapshot.viewport.origin_x = 0;
        f.snapshot.viewport.origin_y = 0;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 25;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.logical_w = width;
        f.snapshot.viewport.logical_h = height;

        // 构造 M7 储藏区/活动区域/防区快照
        auto zb = std::make_shared<Phase8ZonesBurrowsSnapshot>();
        zb->generation = 1;
        zb->active_emergency_burrow_count = 1;
        {
            StockpileDetailEntry sp{};
            sp.building_id = 301;
            sp.stockpile_number = 1;
            sp.display_name = "食物总仓";
            sp.z = 50;
            sp.center_x = 10;
            sp.center_y = 10;
            sp.total_tiles = 16;
            sp.occupied_tiles = 6;
            sp.category_mask = kStockpileCatFood;
            sp.max_barrels = 4;
            sp.max_bins = 2;
            sp.max_wheelbarrows = 1;
            zb->stockpiles.push_back(sp);

            StockpileDetailEntry sp2{};
            sp2.building_id = 302;
            sp2.stockpile_number = 2;
            sp2.display_name = "原石储藏区";
            sp2.z = 50;
            sp2.center_x = 15;
            sp2.center_y = 10;
            sp2.total_tiles = 12;
            sp2.occupied_tiles = 4;
            sp2.category_mask = kStockpileCatStone;
            sp2.max_barrels = 0;
            sp2.max_bins = 2;
            sp2.max_wheelbarrows = 1;
            sp2.use_links_only = false;
            zb->stockpiles.push_back(sp2);

            LinkableWorkshopEntry ws{};
            ws.building_id = 401;
            ws.display_name = "一号酿酒坊";
            ws.raw_type_key = "Still";
            ws.x = 14;
            ws.y = 10;
            ws.z = 50;
            zb->linkable_workshops.push_back(ws);

            CivzoneDetailEntry hz{};
            hz.building_id = 351;
            hz.zone_num = 1;
            hz.zone_type_key = "MeetingHall";
            hz.display_name = "急救医院";
            hz.z = 50;
            hz.center_x = 18;
            hz.center_y = 10;
            hz.total_tiles = 20;
            hz.location_id = 1;
            hz.location_kind = LocationKind::Hospital;
            hz.location_name = "石心医院";
            hz.hospital_beds = 4;
            hz.desired_splints = 5;
            hz.count_splints = 3;
            zb->zones.push_back(hz);

            BurrowDetailEntry bur{};
            bur.burrow_id = 81;
            bur.display_name = "战时地下避难所";
            bur.raw_name = "Emergency Shelter";
            bur.paused = false;
            bur.total_tiles = 24;
            bur.center_x = 12;
            bur.center_y = 12;
            bur.center_z = 50;
            bur.z_layers.push_back({50, {{12, 10, 14}}});
            zb->burrows.push_back(bur);

            AssignableCitizenBrief cit{};
            cit.unit_id = 901;
            cit.display_name = "Urist McMiner";
            cit.raw_profession = "Miner";
            zb->citizens.push_back(cit);
        }
        f.snapshot.zones_burrows = zb;

        // 构造 M8 单位深度档案快照
        f.snapshot.selected_unit.present = true;
        f.snapshot.selected_unit.unit_id = 901;
        f.snapshot.selected_unit.display_name = "Urist McMiner";
        f.snapshot.selected_unit.raw_profession = "Miner";
        f.snapshot.selected_unit.pos = {10, 10, 50};

        auto ui_snap = std::make_shared<Phase8UnitInspectorSnapshot>();
        ui_snap->generation = 1;
        ui_snap->valid = true;
        ui_snap->unit_id = 901;
        ui_snap->display_name = "Urist McMiner";
        ui_snap->race_name = "Dwarf";
        ui_snap->sex = 1;
        ui_snap->age_years = 48;
        ui_snap->raw_profession = "Miner";
        ui_snap->current_job = "Mine";
        ui_snap->x = 10;
        ui_snap->y = 10;
        ui_snap->z = 50;
        ui_snap->can_expel = true;
        ui_snap->emotions.push_back({"Joy", "Enjoyed a fine drink", 10, 0, 105, 100});
        ui_snap->unmet_needs.push_back({"PrayOrMeditate", "Armok", -200, 400});
        ui_snap->attributes.push_back({false, "STRENGTH", 1450, 2000});
        ui_snap->attributes.push_back({true, "WILLPOWER", 1300, 2000});
        f.snapshot.unit_inspector = ui_snap;

        // 构造 M8 建筑/车间/农田检视快照
        auto bld_snap = std::make_shared<Phase8BuildingInspectorSnapshot>();
        bld_snap->generation = 1;
        bld_snap->valid = true;
        bld_snap->building_id = 401;
        bld_snap->display_name = "石匠工坊 #1";
        bld_snap->raw_type_name = "Masons";
        bld_snap->x = 14;
        bld_snap->y = 10;
        bld_snap->z = 50;
        bld_snap->width = 3;
        bld_snap->height = 3;
        bld_snap->is_constructed = true;
        bld_snap->can_deconstruct = true;
        bld_snap->is_workshop_or_furnace = true;
        bld_snap->is_farm_plot = false;
        {
            WorkshopRecipeOption r1{};
            r1.recipe_id = 11;
            r1.raw_name = "Make Rock Blocks";
            r1.display_name = "切制石砖";
            bld_snap->available_recipes.push_back(r1);

            WorkshopRecipeOption r2{};
            r2.recipe_id = 12;
            r2.raw_name = "Construct Door";
            r2.display_name = "打造房门";
            bld_snap->available_recipes.push_back(r2);
        }
        f.snapshot.building_inspector = bld_snap;

        // 构造 M8 全局库存/厨房/石材快照
        auto sk_snap = std::make_shared<Phase8StocksKitchenSnapshot>();
        sk_snap->generation = 1;
        sk_snap->total_stock_items = 120;
        {
            StockGroupEntry sg{};
            sg.item_type = 5;
            sg.item_subtype = -1;
            sg.mat_type = 0;
            sg.mat_index = 42;
            sg.category_key = "BOULDER";
            sg.item_type_key = "BOULDER";
            sg.raw_name = "granite boulder";
            sg.display_name = "花岗岩原石";
            sg.stack_total = 80;
            sg.item_count = 80;
            sg.can_melt = false;
            sg.sample_x = 8;
            sg.sample_y = 8;
            sg.sample_z = 50;
            sk_snap->stock_groups.push_back(sg);

            KitchenItemEntry ki{};
            ki.is_plant_seed_group = true;
            ki.plant_id = 7;
            ki.raw_name = "Plump Helmet";
            ki.display_name = "肥满菇";
            ki.available_amount = 55;
            ki.seed_amount = 42;
            ki.can_cook = true;
            ki.allow_cook = true;
            ki.can_seed_cook = true;
            ki.allow_seed_cook = false;
            ki.can_brew = true;
            ki.allow_brew = true;
            sk_snap->kitchen_items.push_back(ki);

            EconomicStoneEntry es{};
            es.mat_index = 55;
            es.raw_id = "CALCITE";
            es.raw_name = "Calcite";
            es.display_name = "方解石";
            es.is_flux = true;
            es.available_boulders = 24;
            es.restricted_as_economic = true;
            sk_snap->economic_stones.push_back(es);
        }
        f.snapshot.stocks_kitchen = sk_snap;

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        config.custom_glossary_path = MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json";
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        auto activeWin = [](const char* name) {
            for (auto w : GImGui->Windows) {
                if (w->Active && std::string(w->Name) == name) return true;
            }
            return false;
        };
        auto checkWindowInBounds = [&](const char* name) {
            auto* w = phase3Window(name);
            const ImRect r = w->Rect();
            require(r.Min.x >= -0.5f && r.Min.y >= -0.5f &&
                    r.Max.x <= static_cast<float>(width) + 0.5f &&
                    r.Max.y <= static_cast<float>(height) + 0.5f,
                    (std::string("window out of bounds: ") + name).c_str());
        };
        auto sendKey = [&](SDL_Keycode sym, bool down, Uint16 mod = KMOD_NONE) {
            SDL_Event e{};
            e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
            e.key.windowID = SDL_GetWindowID(f.window);
            e.key.keysym.sym = sym;
            e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
            e.key.keysym.mod = mod;
            e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
            return f.frontend.processSdlEvent(e);
        };
        auto sendText = [&](const char* txt) {
            SDL_Event e{};
            e.type = SDL_TEXTINPUT;
            e.text.windowID = SDL_GetWindowID(f.window);
            std::snprintf(e.text.text, sizeof(e.text.text), "%s", txt);
            require(f.frontend.processSdlEvent(e), "Phase 8 text input consumed");
            f.frame(2);
        };
        auto singleCmd = [&](CommandType type) -> UiCommand {
            f.frame(1);
            require(f.commands.size() == 1 && f.commands[0].type == type,
                    "Phase 8 expected single matching command");
            UiCommand c = f.commands[0];
            f.commands.clear();
            return c;
        };

        // 2. 空闲态非小地图 demandState 精确为 kDemandNone 且 inspected ID 均为 -1
        {
            const FrontendDemandState d = f.frontend.demandState();
            require((d.flags & ~kDemandMinimap) == kDemandNone && d.inspected_unit_id == -1 && d.inspected_building_id == -1,
                    "Phase 8 idle demandState must have no panel demand flags with -1 inspected IDs");
        }

        // 3. M6 与 M7 互斥验证 + M7 储藏区/活动区域/防区拖拽命令发射
        require(sendKey(SDLK_b, true) && sendKey(SDLK_b, false), "B opens M6");
        f.frame(2);
        require(activeWin("##ModernUiConstructionDock"), "M6 open before M7 mutex test");

        // 按 P 打开 M7 储藏区：自动关闭 M6 并置位 kDemandPhase8ZonesBurrows
        require(sendKey(SDLK_p, true) && sendKey(SDLK_p, false), "P opens M7 Stockpiles");
        f.frame(2);
        require(!activeWin("##ModernUiConstructionDock") && activeWin("##ModernUiZonesBurrowsDrawer"),
                "opening M7 automatically closes M6 drawer");
        require((f.frontend.demandState().flags & kDemandPhase8ZonesBurrows) != 0,
                "M7 Stockpiles sets kDemandPhase8ZonesBurrows");
        checkWindowInBounds("##ModernUiZonesBurrowsDrawer");

        // 选择食物酒水预设并拖拽地图 (2,2)->(5,4)（像素 (80,80)->(176,144)）生成 PaintStockpileBox
        phase3Click(f, "##ModernUiZonesBurrowsDrawer", "食物酒水");
        f.frame(1);
        f.commands.clear();
        require(f.motion(80, 80) && f.button(80, 80, true, SDL_BUTTON_LEFT), "M7 stockpile drag down");
        f.frame(1);
        require(f.motion(176, 144), "M7 stockpile drag move");
        f.frame(1);
        require(activeWin("##ModernUiZonesBurrowsPreviewCanvas"), "M7 preview canvas renders during drag");
        require(f.button(176, 144, false, SDL_BUTTON_LEFT), "M7 stockpile drag up");
        {
            const UiCommand cmd = singleCmd(CommandType::PaintStockpileBox);
            require(cmd.phase8.building_id == -1 && !cmd.phase8.erase &&
                    cmd.phase8.stockpile_category_mask == kStockpileCatFood &&
                    cmd.phase8.corner_ax == 2 && cmd.phase8.corner_ay == 2 && cmd.phase8.corner_az == 50 &&
                    cmd.phase8.corner_bx == 5 && cmd.phase8.corner_by == 4 && cmd.phase8.corner_bz == 50,
                    "M7 stockpile drag emits exact PaintStockpileBox");
        }

        // 选中储藏区 B (#302) 后切到「橡皮擦除储藏格」拖拽地图，必须发 erase=true 且 building_id=-1
        phase3Click(f, "##M7StockpileList", "原石储藏区 (4/12格 Z:50)##SpSel", {302});
        f.frame(1);
        phase3Click(f, "##ModernUiZonesBurrowsDrawer", "橡皮擦除储藏格");
        f.frame(1);
        f.commands.clear();
        require(f.motion(80, 80) && f.button(80, 80, true, SDL_BUTTON_LEFT), "M7 stockpile erase drag down");
        f.frame(1);
        require(f.motion(144, 112), "M7 stockpile erase drag move");
        f.frame(1);
        require(f.button(144, 112, false, SDL_BUTTON_LEFT), "M7 stockpile erase drag up");
        {
            const UiCommand cmd = singleCmd(CommandType::PaintStockpileBox);
            require(cmd.phase8.erase && cmd.phase8.building_id == -1 &&
                    cmd.phase8.corner_ax == 2 && cmd.phase8.corner_ay == 2 && cmd.phase8.corner_az == 50 &&
                    cmd.phase8.corner_bx == 4 && cmd.phase8.corner_by == 3 && cmd.phase8.corner_bz == 50,
                    "M7 stockpile erase drag must emit erase=true with building_id=-1 even when stockpile B is selected");
        }

        // 勾选「仅接收链接输入」后后台快照 generation 自增（use_links_only 仍为 false），草稿不得被冲掉
        phase3Click(f, "##M7StockpileDetail", "仅接收链接输入");
        f.frame(1);
        ++zb->generation;
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M7StockpileDetail", "保存储藏配置");
        {
            const UiCommand cmd = singleCmd(CommandType::ConfigureStockpile);
            require(cmd.phase8.building_id == 302 && cmd.phase8.use_links_only,
                    "M7 stockpile dirty draft survives background generation refresh");
        }

        // 切至 M7 活动区域 [Z] 并拖拽新建卧室 -> PaintCivzoneBox
        require(sendKey(SDLK_z, true) && sendKey(SDLK_z, false), "Z switches to M7 Zones");
        f.frame(2);
        phase3Click(f, "##ModernUiZonesBurrowsDrawer", "卧室");
        f.frame(1);
        f.commands.clear();
        require(f.motion(80, 80) && f.button(80, 80, true, SDL_BUTTON_LEFT), "M7 civzone drag down");
        f.frame(1);
        require(f.motion(144, 112), "M7 civzone drag move");
        f.frame(1);
        require(f.button(144, 112, false, SDL_BUTTON_LEFT), "M7 civzone drag up");
        {
            const UiCommand cmd = singleCmd(CommandType::PaintCivzoneBox);
            require(cmd.phase8.building_id == -1 && !cmd.phase8.erase &&
                    cmd.phase8.civzone_kind == CivzoneKind::Bedroom &&
                    cmd.phase8.corner_ax == 2 && cmd.phase8.corner_ay == 2 &&
                    cmd.phase8.corner_bx == 4 && cmd.phase8.corner_by == 3,
                    "M7 civzone drag emits exact PaintCivzoneBox for Bedroom");
        }

        phase3Click(f,"##M7ZoneList","急救医院 [医院] (20格)##ZoneSel",{351});
        f.frame(2);
        auto hospitalText=[&]() {
            ImGuiContextHook hook;
            hook.Type=ImGuiContextHookType_NewFramePost;
            hook.Callback=[](ImGuiContext*,ImGuiContextHook*) {
                ImGui::LogToBuffer(); GImGui->LogWindow=nullptr;
            };
            const auto id=ImGui::AddContextHook(GImGui,&hook);
            f.frame();
            ImGui::RemoveContextHook(GImGui,id);
            const std::string text=GImGui->LogBuffer.c_str();
            ImGui::LogFinish();
            return text;
        };
        require(hospitalText().find("诊断 缺员 · 手术 缺员 · 接骨 缺员")!=std::string::npos,
                "furnished hospital without actual medical occupations reports missing staff");
        zb->zones.front().hospital_medical_roles=0x7u;
        ++zb->generation;
        f.frame(2);
        require(hospitalText().find("诊断 已任命 · 手术 已任命 · 接骨 已任命")!=std::string::npos,
                "hospital staffing updates from the current location snapshot");

        // 切至 M7 防区 [U]，选中防区 #81，启用涂刷画笔并拖拽 -> PaintBurrowBox
        require(sendKey(SDLK_u, true) && sendKey(SDLK_u, false), "U switches to M7 Burrows");
        f.frame(2);
        require(activeWin("##ModernUiZonesBurrowsPreviewCanvas"), "M7 burrow layer highlights on preview canvas");
        phase3Click(f, "##M7BurrowList", "战时地下避难所 (24格 · 0人 · 限行中)##BurSel", {81});
        f.frame(1);
        phase3Click(f, "##M7BurrowDetail", "涂刷防区地块");
        f.frame(1);
        f.commands.clear();
        require(f.motion(80, 80) && f.button(80, 80, true, SDL_BUTTON_LEFT), "M7 burrow drag down");
        f.frame(1);
        require(f.motion(112, 112), "M7 burrow drag move");
        f.frame(1);
        require(f.button(112, 112, false, SDL_BUTTON_LEFT), "M7 burrow drag up");
        {
            const UiCommand cmd = singleCmd(CommandType::PaintBurrowBox);
            require(cmd.phase8.burrow_id == 81 && !cmd.phase8.erase &&
                    cmd.phase8.corner_ax == 2 && cmd.phase8.corner_ay == 2 &&
                    cmd.phase8.corner_bx == 3 && cmd.phase8.corner_by == 3,
                    "M7 burrow drag emits exact PaintBurrowBox for burrow 81");
        }

        // 打开 M6 自动关闭 M7 抽屉与工具
        require(sendKey(SDLK_v, true) && sendKey(SDLK_v, false), "V opens M6 and closes M7");
        f.frame(2);
        require(activeWin("##ModernUiConstructionDock") && !activeWin("##ModernUiZonesBurrowsDrawer") &&
                (f.frontend.demandState().flags & kDemandPhase8ZonesBurrows) == 0,
                "opening M6 closes M7 drawer and clears kDemandPhase8ZonesBurrows");
        require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes M6");
        f.frame(2);
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandNone,
                "demandState returns to no panel flags after closing M6/M7");

        // 4. M8 单位深度档案：从左下速查卡点击「深度档案」打开 -> 校验 demandState 与 bounds -> Esc 关闭归零
        phase3Click(f, "##ModernUiSelectedCard", "深度档案");
        f.frame(2);
        require(activeWin("##ModernUiUnitInspector"), "Unit inspector opens from SelectedCard");
        checkWindowInBounds("##ModernUiUnitInspector");
        {
            const FrontendDemandState d = f.frontend.demandState();
            require((d.flags & kDemandPhase8UnitInspector) != 0 && d.inspected_unit_id == 901,
                    "Unit inspector sets kDemandPhase8UnitInspector and inspected_unit_id=901");
        }
        phase3Click(f, "##ModernUiUnitInspector", "驱逐离境");
        require(singleCmd(CommandType::ExpelUnit).phase8.unit_id == 901, "ExpelUnit emitted for 901");
        require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes Unit inspector");
        f.frame(2);
        require(!activeWin("##ModernUiUnitInspector") &&
                (f.frontend.demandState().flags & kDemandPhase8UnitInspector) == 0 &&
                f.frontend.demandState().inspected_unit_id == -1,
                "closing Unit inspector clears kDemandPhase8UnitInspector and resets inspected_unit_id");

        // 4b. 多条警报开启时，打开动物的 M8 单位深度档案必须自动隐藏右上角警报栈，避免遮挡右侧「标记阉割」按钮
        {
            f.snapshot.alerts.clear();
            for (int i = 0; i < 5; ++i) {
                AlertItem alert{};
                alert.report_id = 9001 + i;
                alert.raw_text = "Fortress alert #" + std::to_string(i + 1) + " occupying top-right stack area";
                f.snapshot.alerts.push_back(std::move(alert));
            }
            f.snapshot.selected_unit.present = true;
            f.snapshot.selected_unit.unit_id = 902;
            f.snapshot.selected_unit.display_name = "Stray Dog";
            f.snapshot.selected_unit.raw_profession = "Animal";
            f.snapshot.selected_unit.pos = {12, 10, 50};

            auto animal_snap = std::make_shared<Phase8UnitInspectorSnapshot>();
            animal_snap->generation = 2;
            animal_snap->valid = true;
            animal_snap->unit_id = 902;
            animal_snap->display_name = "Stray Dog";
            animal_snap->race_name = "Dog";
            animal_snap->sex = 1;
            animal_snap->age_years = 3;
            animal_snap->raw_profession = "Animal";
            animal_snap->current_job = "No Job";
            animal_snap->x = 12;
            animal_snap->y = 10;
            animal_snap->z = 50;
            animal_snap->can_expel = false;
            animal_snap->is_animal = true;
            animal_snap->can_slaughter = true;
            animal_snap->is_geldable = true;
            animal_snap->is_gelded = false;
            animal_snap->marked_for_gelding = false;
            f.snapshot.unit_inspector = animal_snap;
            f.frame(2);
            require(activeWin("##ModernUiAlertStack"), "Alert stack renders when no inspector or main panel is open");

            phase3Click(f, "##ModernUiSelectedCard", "深度档案");
            f.frame(2);
            require(activeWin("##ModernUiUnitInspector"), "Animal unit inspector opens from SelectedCard");
            require(!activeWin("##ModernUiAlertStack"),
                    "Alert stack must yield while M8 unit inspector is open");

            f.commands.clear();
            phase3Click(f, "##ModernUiUnitInspector", "标记阉割");
            {
                const UiCommand cmd = singleCmd(CommandType::SetAnimalGelding);
                require(cmd.phase8.unit_id == 902 && cmd.phase8.enable_flag,
                        "Clicking 标记阉割 emits SetAnimalGelding without alert stack occlusion");
            }

            require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes Animal unit inspector");
            f.frame(2);
            require(!activeWin("##ModernUiUnitInspector") && activeWin("##ModernUiAlertStack"),
                    "Alert stack restores after closing M8 unit inspector");
            f.snapshot.alerts.clear();
            f.frame(1);
        }

        // 5. M8 建筑/车间/农田检视器：打开 -> 拼音搜配方 "sz" -> AddWorkshopJob；农田轮作 -> SetFarmPlotConfig
        f.snapshot.selected_unit.present = false;
        f.snapshot.selected_building.present = true;
        f.snapshot.selected_building.building_id = 401;
        f.snapshot.selected_building.raw_name = "Masons #1";
        f.snapshot.selected_building.raw_type_name = "Masons";
        f.frame(2);

        phase3Click(f, "##ModernUiSelectedCard", "设施管理");
        f.frame(2);
        require(activeWin("##ModernUiBuildingInspector"), "Building inspector opens from SelectedCard");
        checkWindowInBounds("##ModernUiBuildingInspector");
        {
            const FrontendDemandState d = f.frontend.demandState();
            require((d.flags & kDemandPhase8BldInspector) != 0 && d.inspected_building_id == 401,
                    "Building inspector sets kDemandPhase8BldInspector and inspected_building_id=401");
        }

        for(const auto* title:{"Make twenty-five wooden bolts", "Make five bone bolts"}) {
            auto& job=bld_snap->jobs.emplace_back();
            job.job_id=200+static_cast<int>(bld_snap->jobs.size());
            job.queue_index=static_cast<int>(bld_snap->jobs.size())-1;
            job.title=title; job.raw_job_key="MakeAmmo";
        }
        ++bld_snap->generation;
        f.frame(2);
        ImGuiContextHook job_log_hook;
        job_log_hook.Type=ImGuiContextHookType_NewFramePost;
        job_log_hook.Callback=[](ImGuiContext*,ImGuiContextHook*) {
            ImGui::LogToBuffer(); GImGui->LogWindow=nullptr;
        };
        const auto job_hook_id=ImGui::AddContextHook(GImGui,&job_log_hook);
        f.frame();
        ImGui::RemoveContextHook(GImGui,job_hook_id);
        const std::string job_text=GImGui->LogBuffer.c_str();
        ImGui::LogFinish();
        const bool has_wooden =
            job_text.find("Make twenty-five wooden bolts") != std::string::npos ||
            (job_text.find("木") != std::string::npos &&
             (job_text.find("弩矢") != std::string::npos || job_text.find("箭") != std::string::npos));
        const bool has_bone =
            job_text.find("Make five bone bolts") != std::string::npos ||
            (job_text.find("骨") != std::string::npos &&
             (job_text.find("弩矢") != std::string::npos || job_text.find("箭") != std::string::npos));
        require(job_text.find("制造弹药") == std::string::npos && has_wooden && has_bone,
                "workshop queue retains material and product names instead of generic job translations");
        bld_snap->jobs.clear();
        ++bld_snap->generation;
        f.frame(2);

        const auto add_position = phase3Locate(f, "##M8RecipeList", "添加任务", {11});
        for(int n=0;n<8;++n) {
            f.commands.clear();
            f.click(static_cast<int>(add_position.x),static_cast<int>(add_position.y));
            const auto cmd=singleCmd(CommandType::AddWorkshopJob);
            require(cmd.phase8.recipe_id==11, "repeated fixed-position clicks retain the same workshop recipe");
            auto& job=bld_snap->jobs.emplace_back();
            job.job_id=100+n; job.queue_index=n; job.title="Make Rock Blocks";
            ++bld_snap->generation;
            f.frame(2);
            const auto next_position=phase3Locate(f, "##M8RecipeList", "添加任务", {11});
            require(std::abs(next_position.x-add_position.x)<1 && std::abs(next_position.y-add_position.y)<1,
                    "growing workshop queue does not displace recipe buttons");
        }
        bld_snap->jobs.clear();
        ++bld_snap->generation;
        f.frame(2);

        // 拼音搜索车间配方 "sz"（石砖）并添加任务
        phase3Click(f, "##M8BldBody", "##M8RecipeSearch");
        sendText("sz");
        phase3Click(f, "##M8RecipeList", "添加任务", {11});
        {
            const UiCommand cmd = singleCmd(CommandType::AddWorkshopJob);
            require(cmd.phase8.building_id == 401 && cmd.phase8.recipe_id == 11,
                    "workshop recipe pinyin search and AddWorkshopJob emits recipe_id=11");
        }

        // 切至真实农田 #402 验证四季作物选择与季节性施肥 -> SetFarmPlotConfig
        require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes Workshop inspector");
        f.frame(2);
        auto farm_snap = std::make_shared<Phase8BuildingInspectorSnapshot>();
        farm_snap->generation = 2;
        farm_snap->valid = true;
        farm_snap->building_id = 402;
        farm_snap->display_name = "地底农田 #1";
        farm_snap->raw_type_name = "Farm Plot";
        farm_snap->x = 16;
        farm_snap->y = 10;
        farm_snap->z = 50;
        farm_snap->width = 3;
        farm_snap->height = 3;
        farm_snap->is_constructed = true;
        farm_snap->can_deconstruct = true;
        farm_snap->is_farm_plot = true;
        {
            FarmCropOption c1{};
            c1.plant_id = 7;
            c1.raw_name = "Plump Helmet";
            c1.display_name = "肥满菇";
            c1.available_seeds = 42;
            c1.season_allowed = {true, true, true, true};
            farm_snap->available_crops.push_back(c1);
        }
        f.snapshot.building_inspector = farm_snap;
        f.snapshot.selected_building.building_id = 402;
        f.snapshot.selected_building.raw_name = "Farm Plot #1";
        f.snapshot.selected_building.raw_type_name = "Farm Plot";
        f.frame(2);

        phase3Click(f, "##ModernUiSelectedCard", "设施管理");
        f.frame(2);
        require(activeWin("##ModernUiBuildingInspector") &&
                f.frontend.demandState().inspected_building_id == 402,
                "Farm Plot inspector opens with inspected_building_id=402");
        phase3Click(f, "##M8BldBody", "春季作物###FarmCrop", {0});
        phase3Click(f, "##Combo_00", "肥满菇 (种子 42)##Crop7");
        phase3Click(f, "##M8BldBody", "季节性施肥");
        phase3Click(f, "##M8BldBody", "应用农田轮作");
        {
            const UiCommand cmd = singleCmd(CommandType::SetFarmPlotConfig);
            require(cmd.phase8.building_id == 402 &&
                    cmd.phase8.season_plant_ids[0] == 7 &&
                    cmd.phase8.seasonal_fertilize,
                    "SetFarmPlotConfig emits building_id=402 with spring Plump Helmet (7) and seasonal_fertilize=true");
        }

        require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes Building inspector");
        f.frame(2);
        require(!activeWin("##ModernUiBuildingInspector") &&
                (f.frontend.demandState().flags & kDemandPhase8BldInspector) == 0 &&
                f.frontend.demandState().inspected_building_id == -1,
                "closing Building inspector clears kDemandPhase8BldInspector and resets inspected_building_id");

        // 6. M8 全局库存/厨房/石材窗口 [K]：打开 -> 校验 bounds 与 demandState -> 批量禁用 -> 切厨房/石材 -> 关闭零残留
        require(sendKey(SDLK_k, true) && sendKey(SDLK_k, false), "K opens Stocks/Kitchen panel");
        f.frame(2);
        require(activeWin("##ModernUiStocksKitchen"), "Stocks/Kitchen window active");
        checkWindowInBounds("##ModernUiStocksKitchen");
        require((f.frontend.demandState().flags & kDemandPhase8StocksKitchen) != 0,
                "Stocks window sets kDemandPhase8StocksKitchen");

        phase3Click(f, "##M8StocksTable", "禁用", {0});
        {
            const UiCommand cmd = singleCmd(CommandType::ApplyStockGroupAction);
            require(cmd.phase8.stock_action == StockBatchAction::Forbid &&
                    cmd.phase8.item_type == 5 && cmd.phase8.mat_index == 42,
                    "Stocks batch Forbid emits exact ApplyStockGroupAction");
        }

        phase3Click(f, "##ModernUiStocksKitchen", "厨房与酿造");
        f.frame(2);
        phase3Click(f, "##M8KitchenTable", "##AllowCook", {0});
        {
            const UiCommand cmd = singleCmd(CommandType::SetKitchenPermission);
            require(cmd.phase8.is_plant_seed_group && cmd.phase8.plant_id == 7 &&
                    !cmd.phase8.kitchen_toggle_brew && !cmd.phase8.kitchen_toggle_seeds && !cmd.phase8.enable_flag,
                    "Kitchen AllowCook toggle emits exact SetKitchenPermission");
        }

        phase3Click(f, "##ModernUiStocksKitchen", "经济石材");
        f.frame(2);
        phase3Click(f, "##M8StonesTable", "保护##EconChk", {55});
        {
            const UiCommand cmd = singleCmd(CommandType::SetEconomicStone);
            require(cmd.phase8.mat_index == 55 && !cmd.phase8.enable_flag,
                    "Economic stone toggle emits exact SetEconomicStone");
        }

        // 关闭库存窗口并验证零帧交互矩形清理（切至非接管模式核对 hitTest 立即归零）
        f.snapshot.ui_takeover_active = false;
        f.frame(2);
        require(f.motion(width / 2, height / 2) && f.frontend.wantCaptureMouse(),
                "open Stocks window captures interior in non-takeover mode");
        require(sendKey(SDLK_ESCAPE, true) && sendKey(SDLK_ESCAPE, false), "Esc closes Stocks window");
        require(!f.motion(width / 2, height / 2) && !f.frontend.wantCaptureMouse(),
                "zero-frame Stocks close leaves no stale interactive_rects_");
        f.frame(2);
        require(!activeWin("##ModernUiStocksKitchen") && (f.frontend.demandState().flags & ~kDemandMinimap) == kDemandNone,
                "Stocks window closed and panel demandState returns to kDemandNone");
        require(ImGui::GetCurrentContext()->ColorStack.Size == 0, "ColorStack balanced at end of Phase 8 test");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    };

    runForResolution(1280, 800);
    runForResolution(1920, 1080);

    // 7. 真实 zh_CN_glossary.json 下石匠铺配方译名与拼音检索 ("men" -> "制作石门")
    {
        Fixture f(1280, 800);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "Phase 8 recipe glossary test raster target");

        f.snapshot.selected_building.present = true;
        f.snapshot.selected_building.building_id = 403;
        f.snapshot.selected_building.raw_name = "Masons #3";
        f.snapshot.selected_building.raw_type_name = "Masons";

        auto bld_snap = std::make_shared<Phase8BuildingInspectorSnapshot>();
        bld_snap->generation = 1;
        bld_snap->valid = true;
        bld_snap->building_id = 403;
        bld_snap->display_name = "Mason's Workshop";
        bld_snap->raw_type_name = "Masons";
        bld_snap->x = 14;
        bld_snap->y = 10;
        bld_snap->z = 50;
        bld_snap->width = 3;
        bld_snap->height = 3;
        bld_snap->is_constructed = true;
        bld_snap->can_deconstruct = true;
        bld_snap->is_workshop_or_furnace = true;
        bld_snap->is_farm_plot = false;
        {
            WorkshopRecipeOption r_blocks{};
            r_blocks.recipe_id = 21;
            r_blocks.raw_name = "Make rock blocks";
            r_blocks.display_name = "Make rock blocks";
            bld_snap->available_recipes.push_back(r_blocks);

            WorkshopRecipeOption r_door{};
            r_door.recipe_id = 22;
            r_door.raw_name = "Make rock door";
            r_door.display_name = "Make rock door";
            bld_snap->available_recipes.push_back(r_door);
        }
        f.snapshot.building_inspector = bld_snap;

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        config.custom_glossary_path = MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json";
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        phase3Click(f, "##ModernUiSelectedCard", "设施管理");
        f.frame(2);

        phase3Click(f, "##M8BldBody", "##M8RecipeSearch");
        SDL_Event text{};
        text.type = SDL_TEXTINPUT;
        text.text.windowID = SDL_GetWindowID(f.window);
        std::snprintf(text.text.text, sizeof(text.text.text), "%s", "men");
        require(f.frontend.processSdlEvent(text), "Phase 8 recipe pinyin text input consumed");
        f.frame(2);

        ImGuiContextHook log_hook;
        log_hook.Type = ImGuiContextHookType_NewFramePost;
        log_hook.Callback = [](ImGuiContext*, ImGuiContextHook*) {
            ImGui::LogToBuffer();
            GImGui->LogWindow = nullptr;
        };
        const auto hook_id = ImGui::AddContextHook(GImGui, &log_hook);
        f.frame();
        ImGui::RemoveContextHook(GImGui, hook_id);
        const std::string rendered = GImGui->LogBuffer.c_str();
        ImGui::LogFinish();

        require(rendered.find("制作石门") != std::string::npos,
                "Mason inspector renders translated 制作石门 for pinyin query men");
        require(rendered.find("制作石砖") == std::string::npos,
                "Mason inspector excludes 制作石砖 for pinyin query men");

        {
            auto* list_win = phase3Window("##M8RecipeList");
            const int excluded_id = 21;
            const ImGuiID excluded_seed = ImHashData(&excluded_id, sizeof(excluded_id), list_win->ID);
            GImGui->DebugLocateId = ImHashStr("添加任务", 0, excluded_seed);
            GImGui->DebugLocateFrames = 2;
            f.frame();
            require(GImGui->DebugLocateId != 0,
                    "Add button for non-matching recipe Make rock blocks must not be rendered");
            GImGui->DebugLocateId = 0;
        }

        f.commands.clear();
        phase3Click(f, "##M8RecipeList", "添加任务", {22});
        f.frame(1);
        require(f.commands.size() == 1 &&
                f.commands[0].type == CommandType::AddWorkshopJob &&
                f.commands[0].phase8.building_id == 403 &&
                f.commands[0].phase8.recipe_id == 22,
                "Clicking 添加任务 on matched 制作石门 emits AddWorkshopJob for recipe_id=22");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }

    // 8. M7 跨 Z 切层画笔锚点语义（2D 保持按下层 a.z / 3D 防区保留 min_z..max_z）与靶场/兵营军团指派矩阵边界
    {
        Fixture f(1280, 800);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "Phase 8 M7 Z-anchor and barracks regression raster target");

        f.snapshot.in_fortress_mode = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.map_size_x = 128;
        f.snapshot.map_size_y = 128;
        f.snapshot.map_size_z = 80;
        f.snapshot.viewport.window_x = 0;
        f.snapshot.viewport.window_y = 0;
        f.snapshot.viewport.window_z = 5;
        f.snapshot.viewport.origin_x = 0;
        f.snapshot.viewport.origin_y = 0;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 25;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.logical_w = 1280;
        f.snapshot.viewport.logical_h = 800;

        auto zb = std::make_shared<Phase8ZonesBurrowsSnapshot>();
        zb->generation = 1;
        {
            CivzoneDetailEntry ar{};
            ar.building_id = 352;
            ar.zone_num = 2;
            ar.zone_type_key = "ArcheryRange";
            ar.display_name = "西侧靶场";
            ar.z = 5;
            ar.center_x = 10;
            ar.center_y = 10;
            ar.total_tiles = 12;
            zb->zones.push_back(ar);

            CivzoneDetailEntry br{};
            br.building_id = 353;
            br.zone_num = 3;
            br.zone_type_key = "Barracks";
            br.display_name = "北门兵营";
            br.z = 5;
            br.center_x = 16;
            br.center_y = 10;
            br.total_tiles = 16;
            zb->zones.push_back(br);

            CivzoneDetailEntry pen{};
            pen.building_id = 354;
            pen.zone_num = 4;
            pen.zone_type_key = "Pen";
            pen.display_name = "东侧牧场";
            pen.z = 5;
            pen.center_x = 20;
            pen.center_y = 10;
            pen.total_tiles = 9;
            zb->zones.push_back(pen);

            CivzoneDetailEntry pond{};
            pond.building_id = 355;
            pond.zone_num = 5;
            pond.zone_type_key = "Pond";
            pond.display_name = "南侧陷坑";
            pond.z = 5;
            pond.center_x = 24;
            pond.center_y = 10;
            pond.total_tiles = 4;
            pond.assigned_unit_ids.push_back(899);
            zb->zones.push_back(pond);

            CivzoneDetailEntry pond2{};
            pond2.building_id = 356;
            pond2.zone_num = 6;
            pond2.zone_type_key = "Pond";
            pond2.display_name = "北侧陷坑";
            pond2.z = 5;
            pond2.center_x = 28;
            pond2.center_y = 10;
            pond2.total_tiles = 4;
            zb->zones.push_back(pond2);

            CivzoneDetailEntry bedroom{};
            bedroom.building_id = 357;
            bedroom.zone_num = 7;
            bedroom.zone_type_key = "Bedroom";
            bedroom.display_name = "南侧卧室";
            bedroom.z = 5;
            bedroom.center_x = 32;
            bedroom.center_y = 10;
            bedroom.total_tiles = 6;
            bedroom.accepts_owner = true;
            zb->zones.push_back(bedroom);

            ZoneAssignableAnimal tame_sheep{};
            tame_sheep.unit_id = 801;
            tame_sheep.display_name = "驯养绵羊";
            tame_sheep.race_name = "TestSheep";
            tame_sheep.is_male = false;
            tame_sheep.is_adult = true;
            tame_sheep.is_grazer = true;
            tame_sheep.is_caged = false;
            tame_sheep.is_pet = false;
            tame_sheep.is_tame = true;
            zb->animals.push_back(tame_sheep);

            ZoneAssignableAnimal caged_goblin{};
            caged_goblin.unit_id = 802;
            caged_goblin.display_name = "笼中哥布林";
            caged_goblin.race_name = "TestGoblin";
            caged_goblin.is_male = true;
            caged_goblin.is_adult = true;
            caged_goblin.is_grazer = false;
            caged_goblin.is_caged = true;
            caged_goblin.is_pet = false;
            caged_goblin.is_tame = false;
            zb->animals.push_back(caged_goblin);

            ZoneAssignableAnimal stale_animal{};
            stale_animal.unit_id = 899;
            stale_animal.display_name = "#899";
            stale_animal.race_name = "UNKNOWN";
            stale_animal.is_male = false;
            stale_animal.is_adult = true;
            stale_animal.is_grazer = false;
            stale_animal.is_caged = false;
            stale_animal.is_pet = false;
            stale_animal.is_tame = false;
            stale_animal.can_assign_pond = false;
            stale_animal.unit_missing = true;
            zb->animals.push_back(stale_animal);

            AssignableCitizenBrief adult_cit{};
            adult_cit.unit_id = 911;
            adult_cit.display_name = "成年矿工";
            adult_cit.raw_profession = "Miner";
            adult_cit.is_adult = true;
            adult_cit.can_assign_burrow = true;
            zb->citizens.push_back(adult_cit);

            AssignableCitizenBrief child_cit{};
            child_cit.unit_id = 912;
            child_cit.display_name = "幼年矮人";
            child_cit.raw_profession = "Child";
            child_cit.is_adult = false;
            child_cit.can_assign_burrow = true;
            zb->citizens.push_back(child_cit);

            AssignableCitizenBrief stale_cit{};
            stale_cit.unit_id = 999;
            stale_cit.display_name = "#999";
            stale_cit.raw_profession = "UNKNOWN";
            stale_cit.is_adult = false;
            stale_cit.can_assign_burrow = false;
            zb->citizens.push_back(stale_cit);

            BurrowDetailEntry bur{};
            bur.burrow_id = 82;
            bur.display_name = "纵向防线";
            bur.raw_name = "Vertical Burrow";
            bur.total_tiles = 10;
            bur.center_x = 12;
            bur.center_y = 12;
            bur.center_z = 5;
            zb->burrows.push_back(bur);

            BurrowDetailEntry bur2{};
            bur2.burrow_id = 83;
            bur2.display_name = "外围哨站";
            bur2.raw_name = "Outer Post";
            bur2.total_tiles = 6;
            bur2.center_x = 18;
            bur2.center_y = 12;
            bur2.center_z = 5;
            zb->burrows.push_back(bur2);
        }
        f.snapshot.zones_burrows = zb;

        auto mil = std::make_shared<MilitarySnapshot>();
        mil->military_generation = 1;
        {
            auto& sq = mil->squads.emplace_back();
            sq.squad_id = 77;
            sq.display_name = "铁砧卫队";
        }
        f.snapshot.military = mil;

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        config.custom_glossary_path = MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json";
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        auto sendKey = [&](SDL_Keycode sym, bool down) {
            SDL_Event e{};
            e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
            e.key.windowID = SDL_GetWindowID(f.window);
            e.key.keysym.sym = sym;
            e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
            e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
            return f.frontend.processSdlEvent(e);
        };
        auto singleCmd = [&](CommandType type) -> UiCommand {
            f.frame(1);
            require(f.commands.size() == 1 && f.commands[0].type == type,
                    "Phase 8 M7 expected single matching command");
            UiCommand c = f.commands[0];
            f.commands.clear();
            return c;
        };
        auto captureRenderedText = [&]() -> std::string {
            ImGuiContextHook log_hook;
            log_hook.Type = ImGuiContextHookType_NewFramePost;
            log_hook.Callback = [](ImGuiContext*, ImGuiContextHook*) {
                ImGui::LogToBuffer();
                GImGui->LogWindow = nullptr;
            };
            const auto hook_id = ImGui::AddContextHook(GImGui, &log_hook);
            f.frame();
            ImGui::RemoveContextHook(GImGui, hook_id);
            const std::string rendered = GImGui->LogBuffer.c_str();
            ImGui::LogFinish();
            return rendered;
        };

        // 8a. 二维储藏区画笔：Z=5 按下，切至 Z=4 松开 -> corner_az == 5 && corner_bz == 5 && target_coord.z == 5
        require(sendKey(SDLK_p, true) && sendKey(SDLK_p, false), "P opens M7 Stockpiles for Z-anchor test");
        f.frame(2);
        phase3Click(f, "##ModernUiZonesBurrowsDrawer", "食物酒水");
        f.frame(1);
        f.commands.clear();
        f.snapshot.viewport.window_z = 5;
        f.frame(1);
        require(f.motion(80, 80) && f.button(80, 80, true, SDL_BUTTON_LEFT), "2D stockpile drag down at Z=5");
        f.frame(1);
        f.snapshot.viewport.window_z = 4;
        f.frame(1);
        require(f.motion(144, 112), "2D stockpile drag move at Z=4");
        f.frame(1);
        require(f.button(144, 112, false, SDL_BUTTON_LEFT), "2D stockpile drag up at Z=4");
        {
            const UiCommand cmd = singleCmd(CommandType::PaintStockpileBox);
            require(cmd.phase8.corner_az == 5 && cmd.phase8.corner_bz == 5 && cmd.target_coord.z == 5 &&
                    cmd.phase8.corner_ax == 2 && cmd.phase8.corner_ay == 2 &&
                    cmd.phase8.corner_bx == 4 && cmd.phase8.corner_by == 3,
                    "2D PaintStockpileBox must preserve anchor Z=5 when released on Z=4");
        }

        // 8b. 二维活动区域画笔：Z=5 按下，切至 Z=4 松开 -> corner_az == 5 && corner_bz == 5 && target_coord.z == 5
        f.snapshot.viewport.window_z = 5;
        require(sendKey(SDLK_z, true) && sendKey(SDLK_z, false), "Z opens M7 Zones for Z-anchor test");
        f.frame(2);
        phase3Click(f, "##ModernUiZonesBurrowsDrawer", "卧室");
        f.frame(1);
        f.commands.clear();
        require(f.motion(80, 80) && f.button(80, 80, true, SDL_BUTTON_LEFT), "2D civzone drag down at Z=5");
        f.frame(1);
        f.snapshot.viewport.window_z = 4;
        f.frame(1);
        require(f.motion(144, 112), "2D civzone drag move at Z=4");
        f.frame(1);
        require(f.button(144, 112, false, SDL_BUTTON_LEFT), "2D civzone drag up at Z=4");
        {
            const UiCommand cmd = singleCmd(CommandType::PaintCivzoneBox);
            require(cmd.phase8.corner_az == 5 && cmd.phase8.corner_bz == 5 && cmd.target_coord.z == 5 &&
                    cmd.phase8.corner_ax == 2 && cmd.phase8.corner_ay == 2 &&
                    cmd.phase8.corner_bx == 4 && cmd.phase8.corner_by == 3,
                    "2D PaintCivzoneBox must preserve anchor Z=5 when released on Z=4");
        }

        // 8c. 靶场（ArcheryRange）不渲染兵营军团指派矩阵与 SetBarracksSquad 按钮；兵营（Barracks）正常渲染并可提交
        phase3Click(f, "##M7ZoneList", "西侧靶场 [靶场] (12格)##ZoneSel", {352});
        f.frame(2);
        {
            const std::string rendered = captureRenderedText();
            require(rendered.find("兵营军团指派矩阵") == std::string::npos,
                    "ArcheryRange must not render barracks squad matrix header");
            auto* detail_win = phase3Window("##M7ZoneDetail");
            const int row_id = 60077;
            const ImGuiID row_seed = ImHashData(&row_id, sizeof(row_id), detail_win->ID);
            GImGui->DebugLocateId = ImHashStr("应用", 0, row_seed);
            GImGui->DebugLocateFrames = 2;
            f.frame();
            require(GImGui->DebugLocateId != 0,
                    "ArcheryRange must not render SetBarracksSquad apply button");
            GImGui->DebugLocateId = 0;
        }

        phase3Click(f, "##M7ZoneList", "北门兵营 [兵营] (16格)##ZoneSel", {353});
        f.frame(2);
        {
            const std::string rendered = captureRenderedText();
            require(rendered.find("兵营军团指派矩阵") != std::string::npos,
                    "Barracks must render barracks squad matrix header");
        }
        f.commands.clear();
        phase3Click(f, "##M7ZoneDetail", "训练", {60077});
        f.frame(1);
        phase3Click(f, "##M7ZoneDetail", "应用", {60077});
        {
            const UiCommand cmd = singleCmd(CommandType::SetBarracksSquad);
            require(cmd.phase8.building_id == 353 && cmd.phase8.squad_id == 77 && cmd.phase8.squad_train,
                    "Barracks squad matrix emits SetBarracksSquad with building_id=353, squad_id=77, train=true");
        }

        // 8c-2. 牧场（Pen）仅渲染驯养动物复选框；陷坑（Pond）可渲染并勾选/取消勾选笼内未驯服生物
        {
            constexpr const char* kTameChk = "驯养绵羊 [TestSheep · 母 · 成年 · 食草]##AnimChk";
            constexpr const char* kUntamedChk = "笼中哥布林 [TestGoblin · 公 · 成年 · 笼内 · 未驯服]##AnimChk";

            phase3Click(f, "##M7ZoneList", "东侧牧场 [牧场围栏] (9格)##ZoneSel", {354});
            f.frame(2);
            {
                const std::string rendered = captureRenderedText();
                require(rendered.find("驯养绵羊") != std::string::npos,
                        "Pen zone must render tame animal checkbox");
                require(rendered.find("笼中哥布林") == std::string::npos &&
                        rendered.find("未驯服") == std::string::npos,
                        "Pen zone must hide unassigned untamed caged creatures");

                (void)phase3Locate(f, "##M7ZoneDetail", kTameChk, {50801});
                auto* detail_win = phase3Window("##M7ZoneDetail");
                const int untamed_id = 50802;
                const ImGuiID untamed_seed = ImHashData(&untamed_id, sizeof(untamed_id), detail_win->ID);
                GImGui->DebugLocateId = ImHashStr(kUntamedChk, 0, untamed_seed);
                GImGui->DebugLocateFrames = 2;
                f.frame();
                require(GImGui->DebugLocateId != 0,
                        "Pen zone must not render untamed caged creature checkbox");
                GImGui->DebugLocateId = 0;
            }

            phase3Click(f, "##M7ZoneList", "南侧陷坑 [坑塘] (4格)##ZoneSel", {355});
            f.frame(2);
            {
                const std::string rendered = captureRenderedText();
                require(rendered.find("驯养绵羊") != std::string::npos &&
                        rendered.find("笼中哥布林") != std::string::npos &&
                        rendered.find("· 未驯服") != std::string::npos,
                        "Pond zone must render both tame animals and untamed caged creatures with untamed tag");
            }
            f.commands.clear();
            phase3Click(f, "##M7ZoneDetail", kUntamedChk, {50802});
            {
                const UiCommand cmd = singleCmd(CommandType::SetCivzoneAnimal);
                require(cmd.phase8.building_id == 355 && cmd.phase8.unit_id == 802 && cmd.phase8.enable_flag,
                        "Pond zone checking untamed caged creature emits SetCivzoneAnimal with enable_flag=true");
            }

            zb->zones[3].assigned_unit_ids.push_back(802);
            ++zb->generation;
            f.frame(2);
            f.commands.clear();
            phase3Click(f, "##M7ZoneDetail", kUntamedChk, {50802});
            {
                const UiCommand cmd = singleCmd(CommandType::SetCivzoneAnimal);
                require(cmd.phase8.building_id == 355 && cmd.phase8.unit_id == 802 && !cmd.phase8.enable_flag,
                        "Pond zone unchecking untamed caged creature emits SetCivzoneAnimal with enable_flag=false");
            }

            // 8c-3. 残留失效动物 #899 仅在已绑定的南侧陷坑渲染并可取消勾选，切至未绑定的北侧陷坑时隐藏
            const std::string stale_anim_chk = "#899 [单位已失效]##AnimChk";
            {
                const std::string rendered = captureRenderedText();
                require(rendered.find("#899 [单位已失效]") != std::string::npos,
                        "Pond zone with stale assigned unit_id=899 must render '#899 [单位已失效]' checkbox without fabricated attributes");
            }
            if (auto* detail_win = phase3Window("##M7ZoneDetail")) {
                detail_win->Scroll.y = detail_win->ScrollMax.y;
                f.frame(2);
            }
            f.commands.clear();
            phase3Click(f, "##M7ZoneDetail", stale_anim_chk.c_str(), {50899});
            {
                const UiCommand cmd = singleCmd(CommandType::SetCivzoneAnimal);
                require(cmd.phase8.building_id == 355 && cmd.phase8.unit_id == 899 && !cmd.phase8.enable_flag,
                        "Clicking stale animal checkbox emits SetCivzoneAnimal(unit_id=899, enable_flag=false)");
            }

            phase3Click(f, "##M7ZoneList", "北侧陷坑 [坑塘] (4格)##ZoneSel", {356});
            f.frame(2);
            if (auto* detail_win = phase3Window("##M7ZoneDetail")) {
                detail_win->Scroll.y = 0.0f;
                f.frame(2);
            }
            {
                const std::string rendered = captureRenderedText();
                require(rendered.find("#899") == std::string::npos,
                        "Unbound pond zone must hide stale animal #899 (can_assign_pond=false)");
                auto* detail_win = phase3Window("##M7ZoneDetail");
                const int stale_id = 50899;
                const ImGuiID stale_seed = ImHashData(&stale_id, sizeof(stale_id), detail_win->ID);
                GImGui->DebugLocateId = ImHashStr(stale_anim_chk.c_str(), 0, stale_seed);
                GImGui->DebugLocateFrames = 2;
                f.frame();
                require(GImGui->DebugLocateId != 0,
                        "Unbound pond zone must not render stale animal #899 checkbox");
                GImGui->DebugLocateId = 0;
            }

            // 8c-4. 卧室房间归属仅向成年市民开放，过滤儿童与防区残留记录
            phase3Click(f, "##M7ZoneList", "南侧卧室 [卧室] (6格)##ZoneSel", {357});
            f.frame(2);
            {
                const std::string rendered = captureRenderedText();
                require(rendered.find("成年矿工") != std::string::npos,
                        "Room owner list must render adult citizen");
                require(rendered.find("幼年矮人") == std::string::npos &&
                        rendered.find("#999") == std::string::npos,
                        "Room owner list must hide child citizen and stale non-adult record");

                (void)phase3Locate(f, "##M7ZoneDetail", "指派归属: 成年矿工 (矿工)##AssignOwn", {40911});
                auto* detail_win = phase3Window("##M7ZoneDetail");
                for (const auto& [cid, clbl] : std::array<std::pair<int, const char*>, 2>{{
                         {40912, "指派归属: 幼年矮人 (孩童)##AssignOwn"},
                         {40999, "指派归属: #999 (UNKNOWN)##AssignOwn"},
                     }}) {
                    const ImGuiID cseed = ImHashData(&cid, sizeof(cid), detail_win->ID);
                    GImGui->DebugLocateId = ImHashStr(clbl, 0, cseed);
                    GImGui->DebugLocateFrames = 2;
                    f.frame();
                    require(GImGui->DebugLocateId != 0,
                            "Room owner list must not render assign button for non-adult citizen");
                    GImGui->DebugLocateId = 0;
                }
            }
        }

        // 8d. 三维防区画笔：Z=5 按下，切至 Z=3 松开 -> corner_az == 3 && corner_bz == 5 && target_coord.z == 3
        f.snapshot.viewport.window_z = 5;
        require(sendKey(SDLK_u, true) && sendKey(SDLK_u, false), "U opens M7 Burrows for 3D Z-span test");
        f.frame(2);
        phase3Click(f, "##M7BurrowList", "纵向防线 (10格 · 0人 · 限行中)##BurSel", {82});
        f.frame(1);
        phase3Click(f, "##M7BurrowDetail", "涂刷防区地块");
        f.frame(1);
        f.commands.clear();
        require(f.motion(80, 80) && f.button(80, 80, true, SDL_BUTTON_LEFT), "3D burrow drag down at Z=5");
        f.frame(1);
        f.snapshot.viewport.window_z = 3;
        f.frame(1);
        require(f.motion(112, 112), "3D burrow drag move at Z=3");
        f.frame(1);
        require(f.button(112, 112, false, SDL_BUTTON_LEFT), "3D burrow drag up at Z=3");
        {
            const UiCommand cmd = singleCmd(CommandType::PaintBurrowBox);
            require(cmd.phase8.burrow_id == 82 && !cmd.phase8.erase &&
                    cmd.phase8.corner_az == 3 && cmd.phase8.corner_bz == 5 && cmd.target_coord.z == 3 &&
                    cmd.phase8.corner_ax == 2 && cmd.phase8.corner_ay == 2 &&
                    cmd.phase8.corner_bx == 3 && cmd.phase8.corner_by == 3,
                    "3D PaintBurrowBox must preserve full Z span 3..5");
        }

        // 8e. 防区市民分配：儿童市民可勾选/取消勾选；失效残留记录 #999 仅在已绑定防区显示供解绑，且总数仅计可指派市民
        {
            zb->burrows[0].assigned_unit_ids.push_back(999);
            ++zb->generation;
            f.frame(2);

            constexpr const char* kChildBurChk = "幼年矮人 (孩童)##BurCit";
            std::string stale_bur_chk;
            {
                const std::string rendered = captureRenderedText();
                require(rendered.find("防区市民分配 (已指派 1 / 2)") != std::string::npos,
                        "Burrow header total must count only eligible citizens (can_assign_burrow=true)");
                require(rendered.find("成年矿工") != std::string::npos &&
                        rendered.find("幼年矮人") != std::string::npos,
                        "Burrow detail renders adult and child citizens");
                const size_t pos = rendered.find("#999 (");
                require(pos != std::string::npos,
                        "Burrow detail renders bound stale residual citizen #999");
                const size_t end = rendered.find(')', pos);
                require(end != std::string::npos, "Stale burrow citizen label must end with ')'");
                stale_bur_chk = rendered.substr(pos, end - pos + 1) + "##BurCit";
            }

            f.commands.clear();
            phase3Click(f, "##M7BurrowDetail", kChildBurChk, {70912});
            {
                const UiCommand cmd = singleCmd(CommandType::SetBurrowUnit);
                require(cmd.phase8.burrow_id == 82 && cmd.phase8.unit_id == 912 && cmd.phase8.enable_flag,
                        "Checking child citizen in burrow emits SetBurrowUnit(enable_flag=true)");
            }

            zb->burrows[0].assigned_unit_ids.push_back(912);
            ++zb->generation;
            f.frame(2);
            f.commands.clear();
            phase3Click(f, "##M7BurrowDetail", kChildBurChk, {70912});
            {
                const UiCommand cmd = singleCmd(CommandType::SetBurrowUnit);
                require(cmd.phase8.burrow_id == 82 && cmd.phase8.unit_id == 912 && !cmd.phase8.enable_flag,
                        "Unchecking child citizen in burrow emits SetBurrowUnit(enable_flag=false)");
            }

            f.commands.clear();
            phase3Click(f, "##M7BurrowDetail", stale_bur_chk.c_str(), {70999});
            {
                const UiCommand cmd = singleCmd(CommandType::SetBurrowUnit);
                require(cmd.phase8.burrow_id == 82 && cmd.phase8.unit_id == 999 && !cmd.phase8.enable_flag,
                        "Unchecking stale residual citizen in burrow emits SetBurrowUnit(unit_id=999, enable_flag=false)");
            }

            phase3Click(f, "##M7BurrowList", "外围哨站 (6格 · 0人 · 限行中)##BurSel", {83});
            f.frame(2);
            {
                const std::string rendered = captureRenderedText();
                require(rendered.find("#999") == std::string::npos,
                        "Unbound burrow must hide stale residual citizen #999");
                auto* detail_win = phase3Window("##M7BurrowDetail");
                const int stale_id = 70999;
                const ImGuiID stale_seed = ImHashData(&stale_id, sizeof(stale_id), detail_win->ID);
                GImGui->DebugLocateId = ImHashStr(stale_bur_chk.c_str(), 0, stale_seed);
                GImGui->DebugLocateFrames = 2;
                f.frame();
                require(GImGui->DebugLocateId != 0,
                        "Unbound burrow must not render stale residual citizen #999 checkbox");
                GImGui->DebugLocateId = 0;
            }
        }

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }
}

void phase9CivicTradeLedgers() {
    // 1. 构造完整 Phase 9 快照并测试热键 N/T/Y/G/J/H/L、Esc 关闭、互斥、AlertStack 避让、7 页签按需门控位及全链路命令写回
    {
        Fixture f(1280, 800);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "Phase 9 regression raster target");

        f.snapshot.in_fortress_mode = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.map_size_x = 128;
        f.snapshot.map_size_y = 128;
        f.snapshot.map_size_z = 64;
        f.snapshot.viewport.logical_w = 1280;
        f.snapshot.viewport.logical_h = 800;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 25;

        AlertItem alert{};
        alert.report_id = 9001;
        alert.severity = AlertSeverity::Warning;
        alert.raw_text = "Caravan arrived";
        f.snapshot.alerts.push_back(alert);

        // 1a. Nobles snapshot
        auto nobles = std::make_shared<Phase9NoblesSnapshot>();
        nobles->generation = 1;
        nobles->fortress_rank = 3;
        nobles->citizen_count = 42;
        nobles->bookkeeper_precision_level = 2;
        nobles->bookkeeper_accuracy_pct = 50;
        nobles->has_bookkeeper = true;
        nobles->unsatisfied_demand_count = 1;
        nobles->active_mandate_count = 1;
        {
            NoblePositionEntry pos{};
            pos.entity_id = 10;
            pos.is_civ_level = false;
            pos.assignment_id = 101;
            pos.position_id = 201;
            pos.position_code = "BOOKKEEPER";
            pos.raw_title = "BOOKKEEPER";
            pos.display_title = "账房总管";
            pos.holder_unit_id = 501;
            pos.holder_hf_id = 601;
            pos.holder_name = "Urist McBooks";
            pos.holder_on_site = true;
            pos.can_appoint = true;
            pos.req_office = 1;
            pos.cur_office = 0;
            pos.demands_satisfied = false;
            pos.eligible_unit_ids = {501, 502};
            nobles->positions.push_back(pos);

            NoblePositionEntry baron{};
            baron.entity_id = 1;
            baron.is_civ_level = true;
            baron.assignment_id = 102;
            baron.position_id = 202;
            baron.position_code = "BARON";
            baron.raw_title = "Baron";
            baron.display_title = "男爵";
            baron.can_appoint = false;
            baron.cannot_appoint_reason = "由母国君主册封";
            nobles->positions.push_back(baron);

            NobleCandidateEntry c1{};
            c1.unit_id = 501;
            c1.hf_id = 601;
            c1.display_name = "Urist McBooks";
            c1.raw_profession = "Bookkeeper";
            c1.record_keeper_rating = 8;
            nobles->candidates.push_back(c1);

            NobleCandidateEntry c2{};
            c2.unit_id = 502;
            c2.hf_id = 602;
            c2.display_name = "Doren Ledger";
            c2.raw_profession = "Clerk";
            c2.record_keeper_rating = 12;
            c2.organizer_rating = 7;
            nobles->candidates.push_back(c2);

            NobleCandidateEntry ineligible{};
            ineligible.unit_id = 599;
            ineligible.hf_id = 699;
            ineligible.display_name = "Ineligible Visitor";
            ineligible.raw_profession = "Peasant";
            nobles->candidates.push_back(ineligible);

            NobleMandateEntry mand{};
            mand.mandate_index = 0;
            mand.noble_unit_id = 501;
            mand.noble_name = "男爵";
            mand.mode_key = "Export";
            mand.item_summary = "Weapons";
            mand.days_remaining = 90;
            nobles->mandates.push_back(mand);
        }
        f.snapshot.nobles = nobles;

        // 1b. Trade snapshot
        auto trade = std::make_shared<Phase9TradeSnapshot>();
        trade->generation = 1;
        trade->active_depot_id = 701;
        trade->at_depot_caravan_count = 1;
        {
            TradeDepotEntry d1{};
            d1.building_id = 701;
            d1.display_name = "北门贸易站";
            d1.x = 30;
            d1.y = 40;
            d1.z = 10;
            d1.constructed = true;
            d1.trader_requested = false;
            d1.anyone_can_trade = false;
            d1.broker_present = true;
            d1.broker_name = "Broker Urist";
            d1.broker_appraisal_skill = 9;
            d1.appraisal_exact = true;
            d1.in_depot_item_count = 3;
            trade->depots.push_back(d1);

            DepotMarkableItemEntry h1{};
            h1.item_id = 8001;
            h1.category_key = "CRAFTS";
            h1.raw_name = "granite mug";
            h1.display_name = "花岗岩杯";
            h1.stack_size = 1;
            h1.exact_value = 120;
            h1.value_display = "120";
            h1.weight_kg = 2;
            h1.in_depot = false;
            h1.marked_for_depot = false;
            trade->depot_candidates.push_back(h1);

            CaravanSummaryEntry elf{};
            elf.caravan_index = 0;
            elf.entity_id = 22;
            elf.civ_name = "绿林精灵商队";
            elf.trade_state = 2;
            elf.days_remaining = 18;
            elf.total_capacity_kg = 500;
            elf.current_load_kg = 100;
            elf.mood = 72;
            elf.is_mountainhome = false;
            elf.wood_ethics = true;
            elf.ready_to_barter = true;

            BarterGoodEntry mg1{};
            mg1.item_id = 8101;
            mg1.category_key = "FOOD";
            mg1.raw_name = "Sun Berry";
            mg1.display_name = "太阳莓";
            mg1.stack_size = 5;
            mg1.exact_value = 100;
            mg1.value_display = "100";
            mg1.value_exact = true;
            mg1.weight_kg = 5;
            elf.merchant_goods.push_back(mg1);

            BarterGoodEntry fg_ok{};
            fg_ok.item_id = 8201;
            fg_ok.category_key = "CRAFTS";
            fg_ok.raw_name = "stone ring";
            fg_ok.display_name = "石雕指环";
            fg_ok.exact_value = 180;
            fg_ok.value_display = "180";
            fg_ok.value_exact = true;
            fg_ok.weight_kg = 1;
            elf.fortress_depot_goods.push_back(fg_ok);

            BarterGoodEntry fg_wood{};
            fg_wood.item_id = 8202;
            fg_wood.category_key = "FURNITURE";
            fg_wood.raw_name = "oak bed";
            fg_wood.display_name = "橡木床";
            fg_wood.exact_value = 300;
            fg_wood.value_display = "300";
            fg_wood.value_exact = true;
            fg_wood.weight_kg = 15;
            fg_wood.ethical_violation = true;
            elf.fortress_depot_goods.push_back(fg_wood);
            trade->caravans.push_back(elf);

            CaravanSummaryEntry mh{};
            mh.caravan_index = 1;
            mh.entity_id = 1;
            mh.civ_name = "母国群山商队";
            mh.trade_state = 2;
            mh.days_remaining = 20;
            mh.total_capacity_kg = 800;
            mh.current_load_kg = 50;
            mh.is_mountainhome = true;
            mh.ready_to_barter = true;
            BarterGoodEntry mh_item{};
            mh_item.item_id = 8301;
            mh_item.category_key = "BAR";
            mh_item.raw_name = "steel bar";
            mh_item.display_name = "精钢锭";
            mh_item.exact_value = 250;
            mh_item.value_display = "250";
            mh_item.value_exact = true;
            mh_item.weight_kg = 10;
            mh.merchant_goods.push_back(mh_item);
            trade->caravans.push_back(mh);
        }
        f.snapshot.trade = trade;

        // 1c. Diplomacy snapshot
        auto dip = std::make_shared<Phase9DiplomacySnapshot>();
        dip->generation = 1;
        dip->active_meeting = true;
        dip->meeting_index = 0;
        dip->diplomat_civ_id = 1;
        dip->diplomat_civ_name = "母国群山王国";
        dip->diplomat_name = "Liaison Kadol";
        dip->can_edit_import_requests = true;
        dip->can_conclude_meeting = true;
        dip->pending_petition_count = 1;
        {
            ImportRequestItemEntry ir{};
            ir.category_id = 5;
            ir.entry_index = 2;
            ir.raw_name = "Anvils";
            ir.display_name = "铁砧";
            ir.priority = 1;
            ir.price_pct = 125;
            dip->import_requests.push_back(ir);

            ExportQuotaItemEntry eq{};
            eq.entry_index = 0;
            eq.raw_name = "Crafts";
            eq.display_name = "工艺品";
            eq.priority = 3;
            eq.price_pct = 180;
            dip->export_quotas.push_back(eq);

            PetitionEntry pet{};
            pet.agreement_id = 910;
            pet.is_pending = true;
            pet.kind_key = "Temple";
            pet.applicant_name = "祭司尼尔";
            pet.applicant_race = "Dwarf";
            pet.target_detail = "锻造之神殿堂";
            pet.tier = 1;
            pet.year = 105;
            pet.can_approve = true;
            pet.can_reject = true;
            dip->petitions.push_back(pet);

            CivRelationEntry rel{};
            rel.entity_id = 1;
            rel.civ_name = "母国群山王国";
            rel.race_name = "Dwarf";
            rel.relation_key = "Motherland";
            rel.is_mountainhome = true;
            dip->relations.push_back(rel);
        }
        f.snapshot.diplomacy = dip;

        // 1d. Missions snapshot
        auto mis = std::make_shared<Phase9MissionsSnapshot>();
        mis->generation = 1;
        mis->fort_site_id = 50;
        mis->fort_site_name = "铁砧堡";
        mis->active_mission_count = 1;
        {
            MissionSquadStatusEntry sq1{};
            sq1.squad_id = 401;
            sq1.display_name = "铜锤先锋队";
            sq1.soldier_count = 8;
            sq1.on_mission = false;
            sq1.can_dispatch = true;
            mis->squads.push_back(sq1);

            MissionSquadStatusEntry sq2{};
            sq2.squad_id = 402;
            sq2.display_name = "黑曜突击队";
            sq2.soldier_count = 6;
            sq2.on_mission = true;
            sq2.off_map_traveling = false;
            sq2.mission_kind_key = "Raid";
            sq2.target_site_id = 51;
            sq2.target_site_name = "暗影深坑";
            sq2.can_dispatch = false;
            sq2.can_cancel_pre_departure = true;
            mis->squads.push_back(sq2);

            WorldSiteTargetEntry site{};
            site.site_id = 51;
            site.raw_name = "Shadow Pits";
            site.display_name = "暗影深坑";
            site.site_type_key = "DarkPits";
            site.owner_civ_name = "哥布林暗影帮";
            site.at_war = true;
            site.distance_tiles = 14;
            site.known_artifact_count = 1;
            mis->target_sites.push_back(site);

            RecoverableArtifactTarget rart{};
            rart.artifact_id = 950;
            rart.display_name = "晨光战斧";
            rart.item_summary = "精钢战斧";
            rart.site_id = 51;
            rart.site_name = "暗影深坑";
            rart.distance_tiles = 14;
            mis->remote_artifacts.push_back(rart);
        }
        f.snapshot.missions = mis;

        // 1e. Justice snapshot
        auto jus = std::make_shared<Phase9JusticeSnapshot>();
        jus->generation = 1;
        jus->justice_active = true;
        jus->sheriff_unit_id = 505;
        jus->sheriff_name = "警长索林";
        jus->sheriff_role_title = "SHERIFF";
        jus->open_case_count = 1;
        jus->dungeon_zone_count = 1;
        jus->total_prison_cages = 4;
        jus->free_prison_cages = 3;
        jus->total_prison_chains = 2;
        jus->free_prison_chains = 1;
        {
            CrimeCaseEntry cc{};
            cc.crime_id = 3001;
            cc.crime_type_key = "Theft";
            cc.crime_caption = "Theft";
            cc.discovered = true;
            cc.needs_trial = true;
            cc.sentenced = false;
            cc.event_year = 105;
            cc.victim_name = "铁匠巴林";
            cc.accused_name = "可疑访客";
            cc.stolen_item_name = "晨光战斧";

            CrimeWitnessEntry wit{};
            wit.witness_unit_id = 510;
            wit.witness_hf_id = 710;
            wit.witness_name = "目击者葛洛因";
            wit.accused_name = "可疑访客";
            wit.reported_year = 105;
            cc.witnesses.push_back(wit);

            CrimeSuspectOption sus{};
            sus.unit_id = 520;
            sus.hf_id = 720;
            sus.display_name = "可疑访客";
            sus.raw_profession = "Merchant";
            sus.is_accused = true;
            cc.suspect_options.push_back(sus);
            jus->crimes.push_back(cc);

            ActiveSentenceEntry as{};
            as.criminal_unit_id = 521;
            as.criminal_name = "闹事醉汉";
            as.officer_name = "警长索林";
            as.beating_strikes = 3;
            as.prison_days_remaining = 30;
            as.x = 12;
            as.y = 18;
            as.z = 5;
            jus->active_sentences.push_back(as);
        }
        f.snapshot.justice = jus;

        // 1f. Artifacts & Logs snapshot
        auto la = std::make_shared<Phase9LogsArtifactsSnapshot>();
        la->generation = 1;
        la->local_artifact_count = 1;
        la->combat_report_count = 1;
        {
            DisplayPedestalOption ped{};
            ped.building_id = 901;
            ped.display_name = "大理石展示台 #1";
            ped.location_name = "中央餐厅";
            ped.displayed_count = 0;
            ped.x = 22;
            ped.y = 24;
            ped.z = 9;
            la->pedestals.push_back(ped);

            ArtifactLedgerEntry art{};
            art.artifact_id = 951;
            art.item_id = 9501;
            art.display_name = "星辰王冠";
            art.item_description = "纯金宝石王冠";
            art.creator_name = "大师匠人";
            art.value = 48000;
            art.on_local_map = true;
            art.x = 20;
            art.y = 22;
            art.z = 9;
            art.assigned_pedestal_id = -1;
            la->artifacts.push_back(art);

            LogReportEntry rep1{};
            rep1.report_id = 1001;
            rep1.category_key = "Combat";
            rep1.type_key = "COMBAT_STRIKE_DETAILS";
            rep1.raw_text = "矮人战斧劈砍哥布林先锋";
            rep1.year = 105;
            rep1.repeat_count = 3;
            rep1.pos_x = 15;
            rep1.pos_y = 16;
            rep1.pos_z = 8;
            rep1.pos2_x = 17;
            rep1.pos2_y = 18;
            rep1.pos2_z = 8;
            la->reports.push_back(rep1);

            LogReportEntry rep2{};
            rep2.report_id = 1002;
            rep2.category_key = "TradeDiplomacy";
            rep2.type_key = "CARAVAN_ARRIVAL";
            rep2.raw_text = "春季精灵商队抵达贸易站";
            rep2.year = 105;
            rep2.repeat_count = 1;
            la->reports.push_back(rep2);
        }
        f.snapshot.logs_artifacts = la;

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        config.custom_glossary_path = MODERN_UI_SOURCE_DIR "/data/i18n/zh_CN_glossary.json";
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        auto sendKey = [&](SDL_Keycode sym, bool down) {
            SDL_Event e{};
            e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
            e.key.windowID = SDL_GetWindowID(f.window);
            e.key.keysym.sym = sym;
            e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
            e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
            return f.frontend.processSdlEvent(e);
        };
        auto tapKey = [&](SDL_Keycode sym) {
            require(sendKey(sym, true) && sendKey(sym, false), "Phase 9 key press/release consumed");
            f.frame(2);
        };
        auto singleCmd = [&](CommandType type) -> UiCommand {
            f.frame(1);
            require(f.commands.size() == 1 && f.commands[0].type == type,
                    "Phase 9 expected single matching UiCommand");
            UiCommand c = f.commands[0];
            f.commands.clear();
            return c;
        };
        auto activeWin = [](const char* name) {
            ImGuiWindow* w = ImGui::FindWindowByName(name);
            return w != nullptr && w->WasActive;
        };

        // 校验初始态关闭，无任何 Phase 9 门控位，且 1280x800 底坞无横向溢出
        constexpr uint32_t kAllP9Flags =
            kDemandPhase9Nobles | kDemandPhase9Trade | kDemandPhase9Diplomacy |
            kDemandPhase9Missions | kDemandPhase9Justice | kDemandPhase9LogsArtifacts;
        require((f.frontend.demandState().flags & kAllP9Flags) == 0u,
                "Phase 9 demand flags must be 0 when M9 is closed");
        require(activeWin("##ModernUiAlertStack"), "AlertStack visible when M9 is closed");
        {
            auto* dock_win = phase3Window("##ModernUiBottomDock");
            require(dock_win != nullptr && dock_win->ScrollMax.x <= 1.0f,
                    "1280x800 bottom dock must fit all 7 M9 buttons on a single row without horizontal scroll");
        }

        // 2. 热键 N/T/Y/G/J/H/L 切换与按需门控位校验 + AlertStack 避让
        tapKey(SDLK_n);
        require(activeWin("##ModernUiM9CivicTrade") && !activeWin("##ModernUiAlertStack"),
                "N opens M9 Nobles and hides AlertStack");
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandPhase9Nobles,
                "Nobles tab sets only kDemandPhase9Nobles");

        // 2a. 账房精度写回
        f.commands.clear();
        phase3Click(f, "##ModernUiM9CivicTrade", "最高精确##BkPrec4");
        {
            const UiCommand cmd = singleCmd(CommandType::SetBookkeeperPrecision);
            require(cmd.phase9.precision_level == 4, "SetBookkeeperPrecision emits precision_level=4");
        }

        // 2b. 贵族卸任 + 合法候选人任命（校验不合法候选人 599 被过滤）
        f.commands.clear();
        phase3Click(f, "##M9NoblesPosTable", "卸任##NobleVacate", {0});
        {
            const UiCommand cmd = singleCmd(CommandType::AppointNoblePosition);
            require(cmd.phase9.entity_id == 10 && cmd.phase9.assignment_id == 101 &&
                    cmd.phase9.position_id == 201 && cmd.phase9.unit_id == -1,
                    "Vacate emits AppointNoblePosition(unit_id=-1)");
        }
        phase3Click(f, "##M9NoblesPosTable", "更换##NobleAppoint", {0});
        f.frame(2);
        {
            ImGuiContextHook log_hook;
            log_hook.Type = ImGuiContextHookType_NewFramePost;
            log_hook.Callback = [](ImGuiContext*, ImGuiContextHook*) {
                ImGui::LogToBuffer();
                GImGui->LogWindow = nullptr;
            };
            const auto hook_id = ImGui::AddContextHook(GImGui, &log_hook);
            f.frame();
            ImGui::RemoveContextHook(GImGui, hook_id);
            const std::string rendered = GImGui->LogBuffer.c_str();
            ImGui::LogFinish();
            require(rendered.find("Doren Ledger") != std::string::npos &&
                    rendered.find("Ineligible Visitor") == std::string::npos,
                    "Noble appoint popup must filter strictly by eligible_unit_ids");
        }
        f.commands.clear();
        phase3Click(f, "##NobleCandList", "任命##PickCand", {502});
        {
            const UiCommand cmd = singleCmd(CommandType::AppointNoblePosition);
            require(cmd.phase9.unit_id == 502 && cmd.phase9.position_id == 201,
                    "Appoint popup emits AppointNoblePosition(unit_id=502)");
        }

        // 3. 贸易商队 [T]：门控位 + 贸易站标志 + 搬运标记 + 易物禁忌拦截/盈利成交/赠礼/扣押
        tapKey(SDLK_n);
        f.snapshot.selected_building.present = true;
        f.snapshot.selected_building.building_id = 401;
        f.snapshot.selected_building.raw_name = "Carpenters";
        f.frame(2);
        require(activeWin("##ModernUiSelectedCard"), "selected workshop card is visible on the map");
        tapKey(SDLK_t);
        require(!activeWin("##ModernUiSelectedCard"), "selected workshop card yields to trade haul controls");
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandPhase9Trade &&
                f.frontend.demandState().selected_trade_depot_id == 701,
                "Trade tab sets kDemandPhase9Trade and selected_trade_depot_id=701");

        f.commands.clear();
        phase3Click(f, "##ModernUiM9CivicTrade", "请求贸易总管驻场##M9ReqTrader");
        {
            const UiCommand cmd = singleCmd(CommandType::SetTradeDepotFlags);
            require(cmd.phase9.depot_building_id == 701 && cmd.phase9.trader_requested && !cmd.phase9.anyone_can_trade,
                    "Toggling trader_requested emits SetTradeDepotFlags");
        }

        f.commands.clear();
        phase3Click(f, "##M9HaulTable", "##HaulChk", {8001});
        {
            const UiCommand cmd = singleCmd(CommandType::SetItemTradeMark);
            require(cmd.phase9.depot_building_id == 701 && cmd.phase9.mark_for_trade &&
                    cmd.phase9.fortress_item_ids.size() == 1 && cmd.phase9.fortress_item_ids[0] == 8001,
                    "Checking haul item emits SetItemTradeMark(8001)");
        }

        // 已退回但物理仍停留在站内的物品 (in_depot=true, marked_for_depot=false) 点击复选框立即重新勾选 (mark_for_trade=true)
        {
            auto haul_trade = std::make_shared<Phase9TradeSnapshot>(*trade);
            DepotMarkableItemEntry withdrawn{};
            withdrawn.item_id = 8002;
            withdrawn.category_key = "CRAFTS";
            withdrawn.raw_name = "marble goblet";
            withdrawn.display_name = "大理石酒杯";
            withdrawn.stack_size = 1;
            withdrawn.exact_value = 90;
            withdrawn.value_display = "90";
            withdrawn.weight_kg = 1;
            withdrawn.in_depot = true;
            withdrawn.marked_for_depot = false;
            haul_trade->depot_candidates.push_back(withdrawn);
            f.snapshot.trade = haul_trade;
            f.frame(2);

            const auto first_position = phase3Locate(f, "##M9HaulTable", "##HaulChk", {8001});
            const auto second_position = phase3Locate(f, "##M9HaulTable", "##HaulChk", {8002});
            f.commands.clear();
            phase3Click(f, "##M9HaulTable", "##HaulChk", {8002});
            {
                const UiCommand cmd = singleCmd(CommandType::SetItemTradeMark);
                require(cmd.phase9.depot_building_id == 701 && cmd.phase9.mark_for_trade &&
                        cmd.phase9.fortress_item_ids == std::vector<int32_t>{8002},
                        "Withdrawn in-depot item checkbox emits SetItemTradeMark(mark_for_trade=true)");
            }
            haul_trade->depot_candidates.back().marked_for_depot = true;
            std::swap(haul_trade->depot_candidates.front(), haul_trade->depot_candidates.back());
            ++haul_trade->generation;
            f.frame(2);
            const auto marked_position = phase3Locate(f, "##M9HaulTable", "##HaulChk", {8002});
            require(std::abs(marked_position.y - second_position.y) < 1,
                    "marking trade goods does not move their checkbox when snapshot prioritizes selected items");
            f.commands.clear();
            f.click(static_cast<int>(first_position.x), static_cast<int>(first_position.y));
            require(singleCmd(CommandType::SetItemTradeMark).phase9.fortress_item_ids == std::vector<int32_t>{8001},
                    "consecutive trade selections at existing positions retain the intended goods");
            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 切入易物视图
        phase3Click(f, "##ModernUiM9CivicTrade", "商队已驻站就绪 · 一键切入易物##M9QuickBarter");
        f.frame(2);

        // 勾选商队货物 8101 (val=100) + 触犯精灵木禁忌的本塞货物 8202 (val=300) -> 达成交易被禁用拦截
        phase3Click(f, "##M9BarterMerchTable", "##MerchChk", {8101});
        phase3Click(f, "##M9BarterFortTable", "##FortChk", {8202});
        f.frame(1);
        f.commands.clear();
        phase3Click(f, "##M9BarterFooter", "达成交易##M9ExecTrade");
        f.frame(1);
        require(f.commands.empty(), "Ethical violation item must disable and block Trade execution");

        // 取消 8202，勾选合法石雕指环 8201 (val=180 > 100) -> 达成交易成功发令
        phase3Click(f, "##M9BarterFortTable", "##FortChk", {8202});
        phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
        f.frame(1);
        f.commands.clear();
        phase3Click(f, "##M9BarterFooter", "达成交易##M9ExecTrade");
        {
            const UiCommand cmd = singleCmd(CommandType::ExecuteCaravanTrade);
            require(cmd.phase9.trade_action == CaravanTradeAction::Trade &&
                    cmd.phase9.caravan_index == 0 &&
                    cmd.phase9.caravan_entity_id == 22 &&
                    cmd.phase9.merchant_item_ids == std::vector<int32_t>{8101} &&
                    cmd.phase9.fortress_item_ids == std::vector<int32_t>{8201},
                    "Profitable ethical trade emits ExecuteCaravanTrade::Trade with caravan_entity_id");
        }

        // 无偿赠礼（仅选 8201）：同时验证仅选单侧货物时「达成交易」被禁用
        phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
        f.frame(1);
        f.commands.clear();
        phase3Click(f, "##M9BarterFooter", "达成交易##M9ExecTrade");
        f.frame(1);
        require(f.commands.empty(), "Trade must be disabled when only fortress goods are selected");

        f.commands.clear();
        phase3Click(f, "##M9BarterFooter", "无偿赠礼##M9ExecGift");
        {
            const UiCommand cmd = singleCmd(CommandType::ExecuteCaravanTrade);
            require(cmd.phase9.trade_action == CaravanTradeAction::OfferGift &&
                    cmd.phase9.merchant_item_ids.empty() &&
                    cmd.phase9.fortress_item_ids == std::vector<int32_t>{8201},
                    "OfferGift emits ExecuteCaravanTrade::OfferGift with fortress_item_ids only");
        }

        // 强行扣押非母国商队货物 8101：同时验证仅选商队单侧货物时「达成交易」被禁用
        phase3Click(f, "##M9BarterMerchTable", "##MerchChk", {8101});
        f.frame(1);
        f.commands.clear();
        phase3Click(f, "##M9BarterFooter", "达成交易##M9ExecTrade");
        f.frame(1);
        require(f.commands.empty(), "Trade must be disabled when only merchant goods are selected");

        f.commands.clear();
        phase3Click(f, "##M9BarterFooter", "强行扣押##M9ExecSeize");
        {
            const UiCommand cmd = singleCmd(CommandType::ExecuteCaravanTrade);
            require(cmd.phase9.trade_action == CaravanTradeAction::SeizeGoods &&
                    cmd.phase9.merchant_item_ids == std::vector<int32_t>{8101} &&
                    cmd.phase9.fortress_item_ids.empty(),
                    "SeizeGoods emits ExecuteCaravanTrade::SeizeGoods on non-mountainhome caravan");
        }

        // 无估价技能（appraisal_exact == false，后端 exact_value=0 / value_display="???"）：
        // 双侧选货未超重无禁忌时，允许盲出价并发出 ExecuteCaravanTrade::Trade
        {
            auto blind_trade = std::make_shared<Phase9TradeSnapshot>(*trade);
            blind_trade->depots[0].appraisal_exact = false;
            blind_trade->depots[0].broker_appraisal_skill = 0;
            blind_trade->caravans[0].merchant_goods[0].exact_value = 0;
            blind_trade->caravans[0].merchant_goods[0].value_display = "???";
            blind_trade->caravans[0].merchant_goods[0].value_exact = false;
            blind_trade->caravans[0].fortress_depot_goods[0].exact_value = 0;
            blind_trade->caravans[0].fortress_depot_goods[0].value_display = "???";
            blind_trade->caravans[0].fortress_depot_goods[0].value_exact = false;
            f.snapshot.trade = blind_trade;
            f.frame(2);

            phase3Click(f, "##M9BarterMerchTable", "##MerchChk", {8101});
            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "达成交易##M9ExecTrade");
            {
                const UiCommand cmd = singleCmd(CommandType::ExecuteCaravanTrade);
                require(cmd.phase9.trade_action == CaravanTradeAction::Trade &&
                        cmd.phase9.caravan_index == 0 &&
                        cmd.phase9.caravan_entity_id == 22 &&
                        cmd.phase9.merchant_item_ids == std::vector<int32_t>{8101} &&
                        cmd.phase9.fortress_item_ids == std::vector<int32_t>{8201},
                        "Blind trade with appraisal_exact=false emits ExecuteCaravanTrade::Trade");
            }
            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 初级估价模糊项（appraisal_exact == true 但选中物品 value_exact == false 且模糊值相等）：
        // 不得误锁「达成交易」，且下发命令携带 caravan_entity_id
        {
            auto fuzzy_trade = std::make_shared<Phase9TradeSnapshot>(*trade);
            fuzzy_trade->depots[0].appraisal_exact = true;
            fuzzy_trade->depots[0].broker_appraisal_skill = 1;
            fuzzy_trade->caravans[0].merchant_goods[0].exact_value = 100;
            fuzzy_trade->caravans[0].merchant_goods[0].value_display = "~100";
            fuzzy_trade->caravans[0].merchant_goods[0].value_exact = false;
            fuzzy_trade->caravans[0].fortress_depot_goods[0].exact_value = 100;
            fuzzy_trade->caravans[0].fortress_depot_goods[0].value_display = "~100";
            fuzzy_trade->caravans[0].fortress_depot_goods[0].value_exact = false;
            f.snapshot.trade = fuzzy_trade;
            f.frame(2);

            phase3Click(f, "##M9BarterMerchTable", "##MerchChk", {8101});
            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "达成交易##M9ExecTrade");
            {
                const UiCommand cmd = singleCmd(CommandType::ExecuteCaravanTrade);
                require(cmd.phase9.trade_action == CaravanTradeAction::Trade &&
                        cmd.phase9.caravan_index == 0 &&
                        cmd.phase9.caravan_entity_id == 22 &&
                        cmd.phase9.merchant_item_ids == std::vector<int32_t>{8101} &&
                        cmd.phase9.fortress_item_ids == std::vector<int32_t>{8201},
                        "Fuzzy appraisal trade with equal rough values stays enabled and carries caravan_entity_id");
            }
            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 毫克级超重校验：2kg 上限 + 2kg 当前载重 + 500000mg 赠礼必须禁用「无偿赠礼」
        {
            auto mg_trade = std::make_shared<Phase9TradeSnapshot>(*trade);
            mg_trade->caravans[0].total_capacity_kg = 2;
            mg_trade->caravans[0].current_load_kg = 2;
            mg_trade->caravans[0].total_capacity_mg = 2000000;
            mg_trade->caravans[0].current_load_mg = 2000000;
            mg_trade->caravans[0].fortress_depot_goods[0].weight_kg = 0;
            mg_trade->caravans[0].fortress_depot_goods[0].weight_mg = 500000;
            f.snapshot.trade = mg_trade;
            f.frame(2);

            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "无偿赠礼##M9ExecGift");
            f.frame(1);
            require(f.commands.empty(), "Milligram overweight gift must disable and block OfferGift");
            phase3Click(f, "##M9BarterFooter", "清空已选##M9ClearBarter");
            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 零运力商队（total_capacity_mg=0, total_capacity_kg=0）勾选 1kg 或 500000mg 物品时，禁用「无偿赠礼」且不发令
        {
            auto zero_cap_trade = std::make_shared<Phase9TradeSnapshot>(*trade);
            zero_cap_trade->caravans[0].total_capacity_kg = 0;
            zero_cap_trade->caravans[0].current_load_kg = 0;
            zero_cap_trade->caravans[0].total_capacity_mg = 0;
            zero_cap_trade->caravans[0].current_load_mg = 0;
            zero_cap_trade->caravans[0].fortress_depot_goods[0].weight_kg = 0;
            zero_cap_trade->caravans[0].fortress_depot_goods[0].weight_mg = 500000;
            f.snapshot.trade = zero_cap_trade;
            f.frame(2);

            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "无偿赠礼##M9ExecGift");
            f.frame(1);
            require(f.commands.empty(), "Zero-capacity caravan must disable and block OfferGift for 500000mg item");
            phase3Click(f, "##M9BarterFooter", "清空已选##M9ClearBarter");
            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 商队换位防误赠：商队 A (index=0, entity_id=100) 勾选本塞赠礼后离场，
        // 下一帧商队 B 占据 index=0 (entity_id=200)，界面自动清空勾选，点击「无偿赠礼」不产生任何命令
        {
            auto swap_a = std::make_shared<Phase9TradeSnapshot>(*trade);
            swap_a->caravans.resize(1);
            swap_a->caravans[0].caravan_index = 0;
            swap_a->caravans[0].entity_id = 100;
            swap_a->caravans[0].civ_name = "商队甲";
            f.snapshot.trade = swap_a;
            f.frame(2);

            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);

            auto swap_b = std::make_shared<Phase9TradeSnapshot>(*swap_a);
            swap_b->caravans[0].caravan_index = 0;
            swap_b->caravans[0].entity_id = 200;
            swap_b->caravans[0].civ_name = "商队乙";
            f.snapshot.trade = swap_b;
            f.frame(2);

            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "无偿赠礼##M9ExecGift");
            f.frame(1);
            require(f.commands.empty(),
                    "Replacing caravan at same index with different entity_id must clear selected fortress items and block OfferGift");

            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 同文明二次到访防误赠（caravan_token 变化 + 离开易物子视图清空勾选 + 正常赠礼携带 caravan_token）
        {
            auto visit_a = std::make_shared<Phase9TradeSnapshot>(*trade);
            visit_a->caravans.resize(1);
            visit_a->caravans[0].caravan_index = 0;
            visit_a->caravans[0].entity_id = 100;
            visit_a->caravans[0].caravan_token = 11;
            visit_a->caravans[0].civ_name = "同文明商队";
            f.snapshot.trade = visit_a;
            f.frame(2);

            // 1) 切离易物视图至备货搬运再切回，必须清空旧勾选
            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);
            phase3Click(f, "##ModernUiM9CivicTrade", "贸易站备货搬运##M9TradeSub0");
            f.frame(1);
            phase3Click(f, "##ModernUiM9CivicTrade", "商队以物易物 (1)##M9TradeSub1");
            f.frame(2);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "无偿赠礼##M9ExecGift");
            f.frame(1);
            require(f.commands.empty(),
                    "Leaving CaravanBarter subview to DepotHaul must clear selected items and block OfferGift");

            // 2) 同帧替换为同文明新批次商队 B (index=0, entity_id=100, caravan_token=22)，必须清空旧勾选
            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);
            auto visit_b = std::make_shared<Phase9TradeSnapshot>(*visit_a);
            visit_b->caravans[0].caravan_token = 22;
            f.snapshot.trade = visit_b;
            f.frame(2);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "无偿赠礼##M9ExecGift");
            f.frame(1);
            require(f.commands.empty(),
                    "Same-civ second visit with different caravan_token must clear selected items and block OfferGift");

            // 3) 针对商队 B 重新勾选并赠礼，命令必须携带 caravan_token=22
            phase3Click(f, "##M9BarterFortTable", "##FortChk", {8201});
            f.frame(1);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "无偿赠礼##M9ExecGift");
            {
                const UiCommand cmd = singleCmd(CommandType::ExecuteCaravanTrade);
                require(cmd.phase9.trade_action == CaravanTradeAction::OfferGift &&
                        cmd.phase9.caravan_index == 0 &&
                        cmd.phase9.caravan_entity_id == 100 &&
                        cmd.phase9.caravan_token == 22 &&
                        cmd.phase9.fortress_item_ids == std::vector<int32_t>{8201},
                        "OfferGift on caravan B must carry matching caravan_token=22");
            }

            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 正在卸货的商队（trade_state=2 但 ready_to_barter=false, still_unloading=true）禁用「强行扣押」
        {
            auto unloading_trade = std::make_shared<Phase9TradeSnapshot>(*trade);
            unloading_trade->caravans[0].trade_state = 2;
            unloading_trade->caravans[0].still_unloading = true;
            unloading_trade->caravans[0].ready_to_barter = false;
            f.snapshot.trade = unloading_trade;
            f.frame(2);

            phase3Click(f, "##M9BarterMerchTable", "##MerchChk", {8101});
            f.frame(1);
            f.commands.clear();
            phase3Click(f, "##M9BarterFooter", "强行扣押##M9ExecSeize");
            f.frame(1);
            require(f.commands.empty(), "Unloading caravan must disable and block SeizeGoods");
            phase3Click(f, "##M9BarterFooter", "清空已选##M9ClearBarter");
            f.snapshot.trade = trade;
            f.frame(1);
        }

        // 切至母国商队，选中 8301 后强行扣押必须禁用拦截
        phase3Click(f, "##ModernUiM9CivicTrade", "母国群山商队 [驻站待命 · 剩20天]##CaravanBtn1");
        f.frame(2);
        phase3Click(f, "##M9BarterMerchTable", "##MerchChk", {8301});
        f.frame(1);
        f.commands.clear();
        phase3Click(f, "##M9BarterFooter", "强行扣押##M9ExecSeize");
        f.frame(1);
        require(f.commands.empty(), "Mountainhome caravan must block SeizeGoods");

        // 4. 外交请愿 [Y]：门控位 + 进口优先级 + 结束会谈 + 批复请愿
        tapKey(SDLK_y);
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandPhase9Diplomacy,
                "Diplomacy tab sets only kDemandPhase9Diplomacy");

        f.commands.clear();
        phase3Click(f, "##M9DipImportsTable", "4##Pri4", {0});
        {
            const UiCommand cmd = singleCmd(CommandType::SetDiplomacyImportPriority);
            require(cmd.phase9.meeting_index == 0 && cmd.phase9.sell_category_id == 5 &&
                    cmd.phase9.sell_entry_index == 2 && cmd.phase9.import_priority == 4,
                    "Clicking priority 4 emits SetDiplomacyImportPriority");
        }

        f.commands.clear();
        phase3Click(f, "##M9DipMeeting", "结束外交会谈##M9ConcludeMeeting");
        {
            const UiCommand cmd = singleCmd(CommandType::ConcludeDiplomacyMeeting);
            require(cmd.phase9.meeting_index == 0, "ConcludeDiplomacyMeeting emits meeting_index=0");
        }

        f.commands.clear();
        phase3Click(f, "##M9PetitionsTable", "批准##PetApprove", {910});
        {
            const UiCommand cmd = singleCmd(CommandType::ResolvePetition);
            require(cmd.phase9.agreement_id == 910 && cmd.phase9.approve_petition,
                    "Approve petition emits ResolvePetition(910, true)");
        }

        // 5. 世界远征 [G]：门控位 + 派遣劫掠 + 派遣寻回神器 + 出发前取消远征
        tapKey(SDLK_g);
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandPhase9Missions,
                "Missions tab sets only kDemandPhase9Missions");

        phase3Click(f, "##M9MissionTargets", "劫掠物资##MisKindPillage");
        f.frame(1);
        f.commands.clear();
        phase3Click(f, "##M9SitesTable", "派遣远征##DispatchSite", {51});
        {
            const UiCommand cmd = singleCmd(CommandType::DispatchSquadMission);
            require(cmd.phase9.squad_id == 401 && cmd.phase9.mission_kind == SquadMissionKind::Pillage &&
                    cmd.phase9.target_site_id == 51,
                    "Dispatch site pillage emits DispatchSquadMission");
        }

        phase3Click(f, "##M9MissionTargets", "流落神器寻回 (1)##M9MisMode1");
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M9RemoteArtsTable", "派遣寻回##DispatchArt", {950});
        {
            const UiCommand cmd = singleCmd(CommandType::DispatchSquadMission);
            require(cmd.phase9.squad_id == 401 &&
                    cmd.phase9.mission_kind == SquadMissionKind::RecoverArtifact &&
                    cmd.phase9.target_site_id == 51 &&
                    cmd.phase9.target_artifact_id == 950,
                    "Dispatch artifact recovery emits DispatchSquadMission::RecoverArtifact");
        }

        f.commands.clear();
        phase3Click(f, "##M9MissionSquads", "取消远征##CancelMission", {402});
        {
            const UiCommand cmd = singleCmd(CommandType::CancelSquadMission);
            require(cmd.phase9.squad_id == 402, "Pre-departure cancel emits CancelSquadMission(402)");
        }

        // 6. 司法地牢 [J]：门控位 + 传唤审讯 + 宣判定罪 + 刑罚定位
        tapKey(SDLK_j);
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandPhase9Justice,
                "Justice tab sets only kDemandPhase9Justice");

        f.commands.clear();
        phase3Click(f, "##M9JusticeDetail", "传唤审讯##IntWit", {710});
        {
            const UiCommand cmd = singleCmd(CommandType::ScheduleInterrogation);
            require(cmd.phase9.crime_id == 3001 && cmd.phase9.target_hf_id == 710 && cmd.phase9.queue_interrogation,
                    "ScheduleInterrogation emits crime_id=3001, target_hf_id=710, queue=true");
        }

        f.commands.clear();
        phase3Click(f, "##M9JusticeDetail", "宣判定罪##ConvictBtn");
        {
            const UiCommand cmd = singleCmd(CommandType::ConvictCrimeSuspect);
            require(cmd.phase9.crime_id == 3001 && cmd.phase9.unit_id == 520 && cmd.phase9.target_hf_id == 720,
                    "ConvictCrimeSuspect emits crime_id=3001, unit_id=520, hf_id=720");
        }

        // needs_trial == false 的案件必须禁用「宣判定罪」按钮
        {
            auto no_trial_jus = std::make_shared<Phase9JusticeSnapshot>(*jus);
            no_trial_jus->crimes[0].needs_trial = false;
            no_trial_jus->crimes[0].sentenced = false;
            f.snapshot.justice = no_trial_jus;
            f.frame(2);

            f.commands.clear();
            phase3Click(f, "##M9JusticeDetail", "宣判定罪##ConvictBtn");
            f.frame(1);
            require(f.commands.empty(), "Case with needs_trial=false must disable and block ConvictBtn");
            f.snapshot.justice = jus;
            f.frame(1);
        }

        f.commands.clear();
        phase3Click(f, "##M9SentencesTable", "定位##SentLoc", {0});
        {
            const UiCommand cmd = singleCmd(CommandType::FocusCoord);
            require(cmd.target_coord.x == 12 && cmd.target_coord.y == 18 && cmd.target_coord.z == 5,
                    "Sentence Focus button emits FocusCoord(12,18,5)");
        }

        // 6b. 260 名嫌疑人（被指控者位于末尾）独立滚动与 ImGuiListClipper 裁剪验证
        {
            auto big_jus = std::make_shared<Phase9JusticeSnapshot>(*jus);
            auto& cc = big_jus->crimes[0];
            cc.suspect_options.clear();
            cc.suspect_options.reserve(260);
            for (int i = 0; i < 259; ++i) {
                CrimeSuspectOption s{};
                s.unit_id = 6000 + i;
                s.hf_id = 7000 + i;
                s.display_name = "平民矮人 #" + std::to_string(i);
                s.raw_profession = "Peasant";
                s.is_accused = false;
                cc.suspect_options.push_back(std::move(s));
            }
            CrimeSuspectOption tail_accused{};
            tail_accused.unit_id = 520;
            tail_accused.hf_id = 720;
            tail_accused.display_name = "可疑访客";
            tail_accused.raw_profession = "Merchant";
            tail_accused.is_accused = true;
            cc.suspect_options.push_back(std::move(tail_accused));

            f.snapshot.justice = big_jus;
            f.commands.clear();
            f.frame(2);
            require(f.commands.empty(), "260-suspect Justice render must not leak commands");

            auto* sus_win = phase3Window("##M9SuspectList");
            require(sus_win != nullptr && sus_win->WasActive && sus_win->ScrollMax.y > 0.0f &&
                    sus_win->ContentSize.y > sus_win->Size.y * 5.0f,
                    "260-suspect list must render in independent scrollable child ##M9SuspectList");

            // 验证被指控者从末尾置顶至首位（排在 平民矮人 #0 之前）
            ImGuiContextHook log_hook;
            log_hook.Type = ImGuiContextHookType_NewFramePost;
            log_hook.Callback = [](ImGuiContext*, ImGuiContextHook*) {
                ImGui::LogToBuffer();
                GImGui->LogWindow = nullptr;
            };
            const auto hook_id = ImGui::AddContextHook(GImGui, &log_hook);
            f.frame();
            ImGui::RemoveContextHook(GImGui, hook_id);
            const std::string rendered = GImGui->LogBuffer.c_str();
            ImGui::LogFinish();
            const size_t accused_pos = rendered.find("[被指控]");
            const size_t first_peasant_pos = rendered.find("平民矮人 #0");
            require(accused_pos != std::string::npos &&
                    first_peasant_pos != std::string::npos &&
                    accused_pos < first_peasant_pos,
                    "Accused suspect at tail must be stably partitioned to the top of ##M9SuspectList");
            require(f.commands.empty(), "260-suspect Justice render must not leak commands");

            // 验证置顶被指控者的行首「传唤审讯」按钮无需滚动即可点击，且底部定罪按钮始终固定可点
            phase3Click(f, "##M9SuspectList", "传唤审讯##IntSus", {200720});
            {
                const UiCommand cmd = singleCmd(CommandType::ScheduleInterrogation);
                require(cmd.phase9.crime_id == 3001 && cmd.phase9.target_hf_id == 720 && cmd.phase9.queue_interrogation,
                        "Top-pinned accused suspect interrogate button is directly clickable");
            }
            phase3Click(f, "##M9JusticeDetail", "宣判定罪##ConvictBtn");
            {
                const UiCommand cmd = singleCmd(CommandType::ConvictCrimeSuspect);
                require(cmd.phase9.crime_id == 3001 && cmd.phase9.unit_id == 520 && cmd.phase9.target_hf_id == 720,
                        "260-suspect pinned ConvictBtn emits ConvictCrimeSuspect for accused suspect");
            }

            f.snapshot.justice = jus;
            f.frame(1);
        }

        // 7. 传世神器 [H]：门控位 + 展示台陈列绑定
        tapKey(SDLK_h);
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandPhase9LogsArtifacts,
                "Artifacts tab sets only kDemandPhase9LogsArtifacts");

        phase3Click(f, "##M9ArtifactsTable", "##ArtPedCombo", {951});
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##Combo_00", "大理石展示台 #1 · 中央餐厅 (已展0)##Ped901");
        {
            const UiCommand cmd = singleCmd(CommandType::AssignArtifactPedestal);
            require(cmd.phase9.artifact_item_id == 9501 && cmd.phase9.pedestal_building_id == 901,
                    "AssignArtifactPedestal binds item 9501 to pedestal 901");
        }

        // 8. 战报日志 [L]：门控位 + 拼音检索 + 定位/对端跳转
        tapKey(SDLK_l);
        require((f.frontend.demandState().flags & ~kDemandMinimap) == kDemandPhase9LogsArtifacts,
                "Logs tab sets only kDemandPhase9LogsArtifacts");

        phase3Click(f, "##ModernUiM9CivicTrade", "##M9LogSearch");
        {
            SDL_Event text{};
            text.type = SDL_TEXTINPUT;
            text.text.windowID = SDL_GetWindowID(f.window);
            std::snprintf(text.text.text, sizeof(text.text.text), "%s", "gebulin");
            require(f.frontend.processSdlEvent(text), "Phase 9 log pinyin text input consumed");
            f.frame(2);
        }
        {
            ImGuiContextHook log_hook;
            log_hook.Type = ImGuiContextHookType_NewFramePost;
            log_hook.Callback = [](ImGuiContext*, ImGuiContextHook*) {
                ImGui::LogToBuffer();
                GImGui->LogWindow = nullptr;
            };
            const auto hook_id = ImGui::AddContextHook(GImGui, &log_hook);
            f.frame();
            ImGui::RemoveContextHook(GImGui, hook_id);
            const std::string rendered = GImGui->LogBuffer.c_str();
            ImGui::LogFinish();
            require(rendered.find("矮人战斧劈砍哥布林先锋") != std::string::npos &&
                    rendered.find("春季精灵商队抵达贸易站") == std::string::npos,
                    "Logs tab pinyin search 'gebulin' matches 哥布林 report and excludes non-matching report");
        }
        f.commands.clear();
        phase3Click(f, "##M9LogsTable", "定位##LogPos1", {1001});
        {
            const UiCommand cmd = singleCmd(CommandType::FocusCoord);
            require(cmd.target_coord.x == 15 && cmd.target_coord.y == 16 && cmd.target_coord.z == 8,
                    "Log pos1 Focus emits FocusCoord(15,16,8)");
        }
        f.commands.clear();
        phase3Click(f, "##M9LogsTable", "对端##LogPos2", {1001});
        {
            const UiCommand cmd = singleCmd(CommandType::FocusCoord);
            require(cmd.target_coord.x == 17 && cmd.target_coord.y == 18 && cmd.target_coord.z == 8,
                    "Log pos2 Focus emits FocusCoord(17,18,8)");
        }

        phase3Click(f, "##ModernUiM9CivicTrade", "×##M9LogClear");
        LogReportEntry death_report{};
        death_report.report_id=1003;
        death_report.type_key="CITIZEN_DEATH";
        death_report.category_key="DeathMissing";
        death_report.raw_text="Vucar has been found dead.";
        la->reports.push_back(death_report);
        ++la->generation;
        f.frame(2);
        phase3Click(f, "##ModernUiM9CivicTrade", "死亡失踪##LogCat2");
        {
            ImGuiContextHook hook;
            hook.Type=ImGuiContextHookType_NewFramePost;
            hook.Callback=[](ImGuiContext*,ImGuiContextHook*) {
                ImGui::LogToBuffer(); GImGui->LogWindow=nullptr;
            };
            const auto id=ImGui::AddContextHook(GImGui,&hook);
            f.frame();
            ImGui::RemoveContextHook(GImGui,id);
            const std::string text=GImGui->LogBuffer.c_str();
            ImGui::LogFinish();
            const bool has_death =
                text.find("Vucar has been found dead.") != std::string::npos ||
                text.find("沃卡尔的尸体被发现了") != std::string::npos;
            require(text.find("日志条数: 1 / 3") != std::string::npos &&
                    has_death &&
                    text.find("矮人战斧劈砍哥布林先锋") == std::string::npos &&
                    text.find("春季精灵商队抵达贸易站") == std::string::npos,
                    "death/missing filter retains death notices and excludes combat and trade reports");
        }

        // 9. Esc 关闭 M9 后门控位归零、AlertStack 恢复；再按 L 切换开/关及与 K 互斥
        tapKey(SDLK_ESCAPE);
        require(!activeWin("##ModernUiM9CivicTrade") && activeWin("##ModernUiAlertStack"),
                "Esc closes M9 and restores AlertStack");
        require(activeWin("##ModernUiSelectedCard"), "closing M9 restores the existing workshop selection");
        require((f.frontend.demandState().flags & kAllP9Flags) == 0u,
                "Closing M9 clears all Phase 9 demand flags");

        tapKey(SDLK_n);
        require(activeWin("##ModernUiM9CivicTrade"), "N reopens M9");
        tapKey(SDLK_k);
        require(!activeWin("##ModernUiM9CivicTrade") && activeWin("##ModernUiStocksKitchen"),
                "Opening M8 Stocks closes M9 mutually exclusively");
        require(!activeWin("##ModernUiSelectedCard"), "selected workshop card yields to inventory controls");
        tapKey(SDLK_t);
        require(activeWin("##ModernUiM9CivicTrade") && !activeWin("##ModernUiStocksKitchen"),
                "Opening M9 Trade closes M8 Stocks mutually exclusively");
        tapKey(SDLK_t);
        require(!activeWin("##ModernUiM9CivicTrade"), "Second T toggles M9 closed");

        // 10. 原版透传模式下顶栏「政务」按钮可打开 M9
        f.snapshot.ui_takeover_active = false;
        f.snapshot.takeover_scope = TakeoverScope::None;
        f.frame(2);
        phase3Click(f, "##ModernUiTopBar", "政务");
        f.frame(2);
        require(activeWin("##ModernUiM9CivicTrade"),
                "Non-takeover top bar 政务 button opens M9");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }

    // 2. 多分辨率 (1024x768 .. 3840x2160) 与 ui_scale (0.85 .. 2.0) 布局不越界校验
    struct ResScaleCase {
        int w;
        int h;
        float scale;
        bool english_ui;
    };
    for (const auto& tc : std::array<ResScaleCase, 5>{{
             {1024, 768, 2.0f, true},
             {1280, 800, 0.85f, false},
             {1280, 800, 2.0f, false},
             {1920, 1080, 1.0f, false},
             {3840, 2160, 2.0f, false},
         }}) {
        Fixture f(tc.w, tc.h);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "Phase 9 multi-res raster target");

        f.snapshot.in_fortress_mode = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.nobles = std::make_shared<Phase9NoblesSnapshot>();
        auto multi_dip = std::make_shared<Phase9DiplomacySnapshot>();
        multi_dip->generation = 1;
        multi_dip->active_meeting = true;
        multi_dip->meeting_index = 0;
        multi_dip->diplomat_civ_id = 1;
        multi_dip->diplomat_civ_name = tc.english_ui ? "The Mountainhome" : "母国群山王国";
        multi_dip->diplomat_name = "Liaison Kadol";
        multi_dip->can_edit_import_requests = true;
        multi_dip->can_conclude_meeting = true;
        multi_dip->pending_petition_count = 1;
        {
            PetitionEntry pet{};
            pet.agreement_id = 910;
            pet.is_pending = true;
            pet.kind_key = "Temple";
            pet.applicant_name = tc.english_ui ? "Priest Nil" : "祭司尼尔";
            pet.applicant_race = "Dwarf";
            pet.target_detail = tc.english_ui ? "Temple of the Forge" : "锻造之神殿堂";
            pet.tier = 1;
            pet.year = 105;
            pet.can_approve = true;
            pet.can_reject = true;
            multi_dip->petitions.push_back(pet);
        }
        f.snapshot.diplomacy = multi_dip;

        ModConfig config;
        config.ui_scale = tc.scale;
        config.ui_language = tc.english_ui ? UiLanguage::EnUs : UiLanguage::ZhCn;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(2);

        SDL_Event down{};
        down.type = SDL_KEYDOWN;
        down.key.windowID = SDL_GetWindowID(f.window);
        down.key.keysym.sym = SDLK_n;
        down.key.keysym.scancode = SDL_SCANCODE_N;
        down.key.state = SDL_PRESSED;
        SDL_Event up = down;
        up.type = SDL_KEYUP;
        up.key.state = SDL_RELEASED;
        require(f.frontend.processSdlEvent(down) && f.frontend.processSdlEvent(up),
                "Multi-res N opens M9");
        f.frame(2);

        ImGuiWindow* m9 = phase3Window("##ModernUiM9CivicTrade");
        const float top_h = M1Hud::topBarHeight(ImVec2(static_cast<float>(tc.w), static_cast<float>(tc.h)), tc.scale);
        const float bot_h = M1Hud::bottomDockHeight(tc.scale, true, true);
        const ImRect r = m9->Rect();
        require(r.Min.x >= -0.5f && r.Max.x <= static_cast<float>(tc.w) + 0.5f &&
                r.Min.y >= top_h - 0.5f && r.Max.y <= static_cast<float>(tc.h) - bot_h + 0.5f,
                "M9 panel bounds must remain strictly within [0,W] x [top_bar_h, H-bottom_reserve]");

        // 切换至外交页签（含活跃会谈与待批请愿），逐一滚动至三个子区并实证每个子区均完整落入视口且不越界
        SDL_Event y_down = down;
        y_down.key.keysym.sym = SDLK_y;
        y_down.key.keysym.scancode = SDL_SCANCODE_Y;
        SDL_Event y_up = y_down;
        y_up.type = SDL_KEYUP;
        y_up.key.state = SDL_RELEASED;
        require(f.frontend.processSdlEvent(y_down) && f.frontend.processSdlEvent(y_up),
                "Multi-res Y switches M9 to Diplomacy");
        f.frame(2);

        m9 = phase3Window("##ModernUiM9CivicTrade");
        const ImRect m9_clip = m9->InnerClipRect;
        ImGuiWindow* dip_scroll = phase3Window("##M9DipScroll");
        require(dip_scroll != nullptr, "Diplomacy tab must render ##M9DipScroll container");
        const ImRect sr = dip_scroll->Rect();
        require(sr.GetHeight() > 0.0f &&
                sr.Min.x >= m9_clip.Min.x - 0.5f && sr.Max.x <= m9_clip.Max.x + 0.5f &&
                sr.Min.y >= m9_clip.Min.y - 0.5f && sr.Max.y <= m9_clip.Max.y + 0.5f,
                "Diplomacy ##M9DipScroll must stay strictly within ##ModernUiM9CivicTrade bounds");

        auto scrollDipToChild = [&](const char* child_name) {
            ImGuiWindow* sc = phase3Window("##M9DipScroll");
            ImGuiWindow* ch = phase3Window(child_name);
            const float target_y = std::clamp(
                sc->Scroll.y + (ch->Pos.y - sc->InnerClipRect.Min.y),
                0.0f,
                sc->ScrollMax.y);
            sc->Scroll.y = target_y;
            sc->ScrollTarget.y = FLT_MAX;
            f.frame(2);
        };

        for (const char* child_name : {"##M9DipMeeting", "##M9DipPetitions", "##M9DipRelations"}) {
            scrollDipToChild(child_name);
            m9 = phase3Window("##ModernUiM9CivicTrade");
            const ImRect cur_m9_clip = m9->InnerClipRect;
            dip_scroll = phase3Window("##M9DipScroll");
            const ImRect cur_s_clip = dip_scroll->InnerClipRect;
            ImGuiWindow* child = phase3Window(child_name);
            const ImRect cr = child->Rect();
            const ImRect clipped = child->OuterRectClipped;
            require(cr.GetHeight() > 0.0f &&
                    clipped.GetHeight() > 0.0f &&
                    cr.GetHeight() <= cur_s_clip.GetHeight() + 0.5f &&
                    cr.Min.x >= cur_s_clip.Min.x - 0.5f && cr.Max.x <= cur_s_clip.Max.x + 0.5f &&
                    cr.Min.y >= cur_s_clip.Min.y - 0.5f && cr.Max.y <= cur_s_clip.Max.y + 0.5f &&
                    clipped.Min.y >= cur_m9_clip.Min.y - 0.5f && clipped.Max.y <= cur_m9_clip.Max.y + 0.5f,
                    "Diplomacy child pane must be fully visible within ##M9DipScroll and ##ModernUiM9CivicTrade bounds when scrolled into view");
        }

        // 1024x768 @ 2.0 英文外交页：滚入请愿子窗并横向滚至操作列，验证 Approve/Reject 完整矩形与真实点击派发
        if (tc.w == 1024 && tc.h == 768 && tc.english_ui) {
            scrollDipToChild("##M9DipPetitions");
            ImGuiWindow* pet_win = phase3Window("##M9DipPetitions");
            ImGuiWindow* pet_tbl = phase3Window("##M9PetitionsTable");
            ImGuiWindow* sc_dbg = phase3Window("##M9DipScroll");
            if (pet_win->ScrollMax.y > 0.5f) {
                char buf[256];
                std::snprintf(buf, sizeof(buf),
                              "1024x768@2.0 ##M9DipPetitions nested scroll: scroll_h=%.1f pet_h=%.1f pet_scroll_max=%.1f tbl_h=%.1f",
                              sc_dbg->InnerClipRect.GetHeight(), pet_win->Size.y, pet_win->ScrollMax.y, pet_tbl->Size.y);
                throw std::runtime_error(buf);
            }
            pet_tbl->Scroll.x = pet_tbl->ScrollMax.x;
            pet_tbl->ScrollTarget.x = FLT_MAX;
            f.frame(2);

            m9 = phase3Window("##ModernUiM9CivicTrade");
            const ImRect cur_m9_clip = m9->InnerClipRect;
            pet_tbl = phase3Window("##M9PetitionsTable");
            const ImRect tbl_clip = pet_tbl->InnerClipRect;
            ImGuiTable* tbl = ImGui::TableFindByID(pet_tbl->ChildId);
            require(tbl != nullptr && tbl->ColumnsCount == 6,
                    "1024x768@2.0 ##M9PetitionsTable must resolve 6 columns");
            const ImRect action_col_clip = tbl->Columns[5].ClipRect;

            auto locateItemRect = [&](const char* window, const char* label, std::initializer_list<int> ids) -> ImRect {
                ImGuiWindow* w = phase3Window(window);
                ImGuiID seed = w->ChildId && (std::string(window).find("Table") != std::string::npos ||
                                              std::string(window).find("Grid") != std::string::npos ||
                                              std::string(window).find("Matrix") != std::string::npos)
                                   ? w->ChildId
                                   : w->ID;
                for (int id : ids) seed = ImHashData(&id, sizeof(id), seed);
                f.motion(0, 0);
                GImGui->DebugLocateId = ImHashStr(label, 0, seed);
                GImGui->DebugLocateFrames = 2;
                f.frame();
                if (GImGui->DebugLocateId != 0) {
                    throw std::runtime_error(std::string("missing widget: ") + window + " / " + label);
                }
                auto* dl = ImGui::GetForegroundDrawList();
                require(dl->VtxBuffer.Size >= 8, "locator must draw its rectangle");
                ImVec2 lo = dl->VtxBuffer[0].pos, hi = lo;
                for (int i = 1; i < 8; ++i) {
                    const auto p = dl->VtxBuffer[i].pos;
                    lo.x = std::min(lo.x, p.x);
                    lo.y = std::min(lo.y, p.y);
                    hi.x = std::max(hi.x, p.x);
                    hi.y = std::max(hi.y, p.y);
                }
                // DebugLocateItemResolveWithLastItem expands item_data.Rect by 3.0f and AddRect adds 0.5f stroke
                ImRect item_rect(lo, hi);
                item_rect.Expand(-3.5f);
                return item_rect;
            };

            const ImRect approve_rect = locateItemRect("##M9PetitionsTable", "Approve##PetApprove", {910});
            const ImRect reject_rect = locateItemRect("##M9PetitionsTable", "Reject##PetReject", {910});
            require(approve_rect.GetWidth() > 10.0f && approve_rect.GetHeight() > 10.0f &&
                    approve_rect.Min.x >= action_col_clip.Min.x - 0.5f &&
                    approve_rect.Max.x <= action_col_clip.Max.x + 0.5f &&
                    approve_rect.Min.x >= tbl_clip.Min.x - 0.5f &&
                    approve_rect.Max.x <= tbl_clip.Max.x + 0.5f &&
                    approve_rect.Min.y >= tbl_clip.Min.y - 0.5f &&
                    approve_rect.Max.y <= tbl_clip.Max.y + 0.5f &&
                    approve_rect.Min.x >= cur_m9_clip.Min.x - 0.5f &&
                    approve_rect.Max.x <= cur_m9_clip.Max.x + 0.5f &&
                    approve_rect.Min.y >= cur_m9_clip.Min.y - 0.5f &&
                    approve_rect.Max.y <= cur_m9_clip.Max.y + 0.5f,
                    "1024x768@2.0 English Approve##PetApprove full rect must stay within Action column, table clip, and m9_clip");
            require(reject_rect.GetWidth() > 10.0f && reject_rect.GetHeight() > 10.0f &&
                    reject_rect.Min.x >= action_col_clip.Min.x - 0.5f &&
                    reject_rect.Max.x <= action_col_clip.Max.x + 0.5f &&
                    reject_rect.Min.x >= tbl_clip.Min.x - 0.5f &&
                    reject_rect.Max.x <= tbl_clip.Max.x + 0.5f &&
                    reject_rect.Min.y >= tbl_clip.Min.y - 0.5f &&
                    reject_rect.Max.y <= tbl_clip.Max.y + 0.5f &&
                    reject_rect.Min.x >= cur_m9_clip.Min.x - 0.5f &&
                    reject_rect.Max.x <= cur_m9_clip.Max.x + 0.5f &&
                    reject_rect.Min.y >= cur_m9_clip.Min.y - 0.5f &&
                    reject_rect.Max.y <= cur_m9_clip.Max.y + 0.5f,
                    "1024x768@2.0 English Reject##PetReject full rect must stay within Action column, table clip, and m9_clip");

            // 真实鼠标点击 Approve##PetApprove -> ResolvePetition(910, true)
            f.commands.clear();
            {
                const ImVec2 center = approve_rect.GetCenter();
                f.click(static_cast<int>(center.x), static_cast<int>(center.y));
                require(f.commands.size() == 1 &&
                        f.commands[0].type == CommandType::ResolvePetition &&
                        f.commands[0].phase9.agreement_id == 910 &&
                        f.commands[0].phase9.approve_petition,
                        "1024x768@2.0 English mouse click on Approve##PetApprove emits ResolvePetition(910, true)");
            }

            // 真实鼠标点击 Reject##PetReject -> ResolvePetition(910, false)
            f.commands.clear();
            {
                const ImVec2 center = reject_rect.GetCenter();
                f.click(static_cast<int>(center.x), static_cast<int>(center.y));
                require(f.commands.size() == 1 &&
                        f.commands[0].type == CommandType::ResolvePetition &&
                        f.commands[0].phase9.agreement_id == 910 &&
                        !f.commands[0].phase9.approve_petition,
                        "1024x768@2.0 English mouse click on Reject##PetReject emits ResolvePetition(910, false)");
            }
        }

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }
}

void phase10LifecycleFlow() {
    // 1. 验证 Phase 10 新增汉字拼音检索命中
    require(matchesTextOrPinyin("光复旧寨", "zhai") && matchesTextOrPinyin("寨", "zhai"),
            "Phase 10 pinyin covers 寨 (zhai)");
    require(matchesTextOrPinyin("确认选址", "zhi") && matchesTextOrPinyin("址", "zhi"),
            "Phase 10 pinyin covers 址 (zhi)");
    require(matchesTextOrPinyin("蔬菜", "shu") && matchesTextOrPinyin("蔬", "shu"),
            "Phase 10 pinyin covers 蔬 (shu)");
    require(matchesTextOrPinyin("黏土", "nian") && matchesTextOrPinyin("衰落", "shuai") &&
            matchesTextOrPinyin("邪恶", "xie") && matchesTextOrPinyin("陆地", "lu"),
            "Phase 10 pinyin covers 黏/衰/邪/陆");
    require(matchesTextOrPinyin("缺少灰烬", "huijin"),
            "Phase 10 pinyin covers 缺少灰烬 (huijin)");

    // 2. Title -> ChooseGameType -> ChooseStartSite -> SetupDwarfGame 全流程交互回归
    {
        Fixture f(1280, 800);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "Phase 10 flow raster target");

        auto lc = std::make_shared<Phase10LifecycleSnapshot>();
        lc->generation = 1;
        lc->screen = LifecycleScreenKind::Title;
        lc->title.version_text = "v53.17";
        lc->title.can_continue = true;
        lc->title.can_start_world = true;
        lc->title.can_new_world = true;
        lc->title.can_mods = true;
        lc->title.can_settings = true;
        lc->title.timelines.push_back(SaveTimelineEntry{2, "铁砧山脉", "region2", 105, 1});
        lc->title.saves.push_back(SaveSlotEntry{0, 2, "熔炉旧寨", "铁砧山脉", "region2-001", 105, 0});
        lc->title.regions.push_back(WorldRegionEntry{3, "霜峰大陆", "region3"});

        lc->choose_game_type.options.push_back(GameTypeOptionEntry{0, 0, "DWARF_MAIN"});
        lc->choose_game_type.options.push_back(GameTypeOptionEntry{1, 1, "ADVENTURE_MAIN"});
        lc->choose_game_type.options.push_back(GameTypeOptionEntry{2, 2, "VIEW_LEGENDS"});

        lc->site_select.world_width = 32;
        lc->site_select.world_height = 32;
        lc->site_select.world_map_rgba.assign(32u * 32u, IM_COL32(48, 120, 68, 255));
        lc->site_select.sites.push_back(WorldSiteMarkerEntry{10, 12, 14, "母国主堡", 1, true});
        lc->site_select.region_x = 10;
        lc->site_select.region_y = 12;
        lc->site_select.embark_min_x = 0;
        lc->site_select.embark_min_y = 0;
        lc->site_select.embark_max_x = 3;
        lc->site_select.embark_max_y = 3;
        lc->site_select.selected_civ_index = 0;
        lc->site_select.start_civs.push_back(EmbarkStartCivEntry{0, 100, "山岳联盟", 420, 8});
        lc->site_select.is_ocean = true;
        lc->site_select.has_site_overlap = false;
        lc->site_select.max_embark_dim = 6;
        lc->site_select.embark_location_valid = false;

        lc->embark_setup.initial_selection = true;
        lc->embark_setup.points_remaining = 50;
        lc->embark_setup.total_skill_picks_left = 4;
        lc->embark_setup.fort_name = "UristFort";
        lc->embark_setup.group_name = "IronBand";
        lc->embark_setup.available_skills.push_back(EmbarkSkillDefEntry{10, "MINING", "Mining", 0});
        lc->embark_setup.available_skills.push_back(EmbarkSkillDefEntry{11, "CARPENTRY", "Carpentry", 1});
        {
            EmbarkDwarfEntry d0{};
            d0.index = 0;
            d0.first_name = "Urist";
            d0.nickname = "Miner";
            d0.display_name = "Urist";
            d0.skill_picks_left = 4;
            d0.skills.emplace_back(10, 2);
            lc->embark_setup.dwarves.push_back(std::move(d0));
        }
        lc->embark_setup.supplies.push_back(EmbarkSupplyEntry{1, 0, 8001, 0, "Drinks", "Dwarven Ale", "Dwarven Ale", 2, 10});
        lc->embark_setup.supplies.push_back(EmbarkSupplyEntry{2, 1, 9001, -1, "Anvils", "Iron Anvil", "Iron Anvil", 1, 100});
        lc->embark_setup.supplies.push_back(EmbarkSupplyEntry{3, 0, 8002, 7, "Seeds", "Plump Helmet Spawn", "Plump Helmet Spawn", 1, 5});
        lc->embark_setup.supply_catalog.push_back(EmbarkCatalogEntry{1, 0, "Drinks", "Dwarven Ale", "Dwarven Ale", 10, 2});
        lc->embark_setup.supply_catalog.push_back(EmbarkCatalogEntry{3, 7, "Seeds", "Plump Helmet Spawn", "Plump Helmet Spawn", 5, 1});
        lc->embark_setup.supply_catalog.push_back(EmbarkCatalogEntry{4, 12, "DiggingImplements", "Copper Pick", "Copper Pick", 24, 0});
        lc->embark_setup.animals.push_back(EmbarkAnimalEntry{5, 10, 0, -1, "Dog", "Dog", "female", 15, 1});
        lc->embark_setup.animals.push_back(EmbarkAnimalEntry{6, 11, 1, -1, "Yak", "Yak", "male", 80, 0});

        f.snapshot.world_loaded = false;
        f.snapshot.in_dwarfmode_default = false;
        f.snapshot.in_fortress_mode = false;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::SystemLifecycle;
        f.snapshot.viewport.origin_x = 0.0f;
        f.snapshot.viewport.origin_y = 0.0f;
        f.snapshot.viewport.window_x = 10;
        f.snapshot.viewport.window_y = 10;
        f.snapshot.viewport.window_z = 5;
        f.snapshot.viewport.map_dim_x = 48;
        f.snapshot.viewport.map_dim_y = 48;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.lifecycle = lc;

        ModConfig config;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(2);

        auto singleCmd = [&](CommandType expected) -> UiCommand {
            if (f.commands.size() != 1 || f.commands.front().type != expected) {
                throw std::runtime_error("Phase10 command mismatch: expected " +
                                         std::to_string(static_cast<int>(expected)) +
                                         " got count=" + std::to_string(f.commands.size()));
            }
            UiCommand out = f.commands.front();
            f.commands.clear();
            return out;
        };

        // 2a. Title 视图
        f.commands.clear();
        phase3Click(f, "##M10SaveList", "载入存档##LoadSave", {0});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleTitleLoadSave);
            require(cmd.phase10.world_index == 2 && cmd.phase10.save_folder == "region2-001",
                    "Title LoadSave emits exact world_index and save_folder");
        }

        phase3Click(f, "##M10TitleNav", "开始新游戏##M10TitleStartWorld");
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10RegionList", "进入世界##StartWorld", {3});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleTitleStartWorld);
            require(cmd.phase10.region_index == 3,
                    "Title StartWorld emits exact region_index");
        }

        f.commands.clear();
        phase3Click(f, "##M10TitleNav", "创建新世界##M10TitleNewWorld");
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleTitleOpenNative);
            require(cmd.phase10.title_choice_id == 2,
                    "Title NewWorld emits LifecycleTitleOpenNative(title_choice_id=2)");
        }

        f.commands.clear();
        phase3Click(f, "##M10TitleNav", "退出游戏##M10TitleQuit");
        singleCmd(CommandType::LifecycleTitleQuit);

        // 2b. ChooseGameType 视图
        lc->screen = LifecycleScreenKind::ChooseGameType;
        ++lc->generation;
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10GameTypeList", "要塞模式##ChooseMode", {0});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleChooseGameType);
            require(cmd.phase10.game_type_index == 0,
                    "ChooseGameType fortress card emits game_type_index=0");
        }

        // 2c. ChooseStartSite 视图
        lc->screen = LifecycleScreenKind::ChooseStartSite;
        ++lc->generation;
        f.frame(2);

        f.commands.clear();
        phase3Click(f, "##M10SiteMapPane", "##M10WorldMapCanvas");
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleSiteSetLocation);
            require(cmd.phase10.region_x >= 0 && cmd.phase10.region_x < 32 &&
                    cmd.phase10.region_y >= 0 && cmd.phase10.region_y < 32,
                    "World map canvas click emits LifecycleSiteSetLocation with valid region coords");
        }

        f.commands.clear();
        phase3Click(f, "##M10SiteInfoScroll", "3×3##SitePreset3");
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleSiteSetLocation);
            require(cmd.phase10.embark_w == 3 && cmd.phase10.embark_h == 3,
                    "Site 3x3 preset emits embark_w=3, embark_h=3");
        }

        f.commands.clear();
        phase3Click(f, "##M10SiteInfoScroll", "6×6##SitePreset6");
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleSiteSetLocation);
            require(cmd.phase10.embark_w == 6 && cmd.phase10.embark_h == 6,
                    "Site 6x6 preset emits embark_w=6, embark_h=6");
        }

        // max_embark_dim = 6 时，已处于 6x6 无法通过 + 按钮加到 7
        lc->site_select.embark_min_x = 0;
        lc->site_select.embark_min_y = 0;
        lc->site_select.embark_max_x = 5;
        lc->site_select.embark_max_y = 5;
        lc->site_select.max_embark_dim = 6;
        ++lc->generation;
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10SiteInfoScroll", "+##EmbarkWInc");
        phase3Click(f, "##M10SiteInfoScroll", "+##EmbarkHInc");
        f.frame(1);
        require(f.commands.empty(),
                "Site max_embark_dim=6 must disable width/height + buttons at 6x6");

        // 海洋（embark_location_valid == false）禁用确认按钮
        f.commands.clear();
        phase3Click(f, "##M10SiteFooter", "确认选址 · 整备出发##M10SiteConfirm");
        f.frame(1);
        require(f.commands.empty(),
                "Ocean site (embark_location_valid=false) must disable confirm button and emit no command");

        // 与已有据点重叠（has_site_overlap == true）禁用确认按钮
        lc->site_select.is_ocean = false;
        lc->site_select.embark_location_valid = true;
        lc->site_select.has_site_overlap = true;
        ++lc->generation;
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10SiteFooter", "确认选址 · 整备出发##M10SiteConfirm");
        f.frame(1);
        require(f.commands.empty(),
                "Overlapping site (has_site_overlap=true) must disable confirm button and emit no command");

        // 陆地无重叠（embark_location_valid == true && !has_site_overlap）可确认出发
        lc->site_select.has_site_overlap = false;
        ++lc->generation;
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10SiteFooter", "确认选址 · 整备出发##M10SiteConfirm");
        singleCmd(CommandType::LifecycleSiteConfirmEmbark);

        // 混合海岸等场景：即便 is_ocean == true，只要 embark_location_valid == true 且无重叠/未在准备中，前端不得额外拦截
        lc->site_select.is_ocean = true;
        lc->site_select.embark_location_valid = true;
        lc->site_select.has_site_overlap = false;
        lc->site_select.setting_up_embark = false;
        ++lc->generation;
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10SiteFooter", "确认选址 · 整备出发##M10SiteConfirm");
        singleCmd(CommandType::LifecycleSiteConfirmEmbark);
        lc->site_select.is_ocean = false;

        // 2d. SetupDwarfGame 视图：initial_selection == true
        lc->screen = LifecycleScreenKind::SetupDwarfGame;
        lc->embark_setup.initial_selection = true;
        ++lc->generation;
        f.frame(2);

        f.commands.clear();
        phase3Click(f, "##M10EmbarkGuideBody", "精心筹备（自定义队伍与补给）##M10EmbarkCustom");
        singleCmd(CommandType::LifecycleEmbarkEnterCustom);

        f.commands.clear();
        phase3Click(f, "##M10EmbarkGuideBody", "快速启程（默认配置）##M10EmbarkQuickStart");
        singleCmd(CommandType::LifecycleEmbarkQuickStart);

        // 2e. SetupDwarfGame 视图：initial_selection == false
        lc->embark_setup.initial_selection = false;
        ++lc->generation;
        f.frame(2);

        // 修改矮人姓名并保存
        phase3Click(f, "##M10DwarfDetail", "##M10DwarfFirstName");
        {
            SDL_Event text{};
            text.type = SDL_TEXTINPUT;
            text.text.windowID = SDL_GetWindowID(f.window);
            std::snprintf(text.text.text, sizeof(text.text.text), "%s", "Z");
            require(f.frontend.processSdlEvent(text), "Dwarf name input consumes SDL_TEXTINPUT");
            f.frame(2);
        }
        f.commands.clear();
        phase3Click(f, "##M10DwarfDetail", "保存姓名##M10SaveDwarfName");
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkSetDwarfName);
            require(cmd.phase10.dwarf_index == 0 && cmd.phase10.text_primary.find('Z') != std::string::npos,
                    "Save dwarf name emits LifecycleEmbarkSetDwarfName with edited first name");
        }

        // 调整矮人技能
        f.commands.clear();
        phase3Click(f, "##M10DwarfDetail", "+##AssignedSkillInc", {10});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustSkill);
            require(cmd.phase10.dwarf_index == 0 && cmd.phase10.skill_id == 10 && cmd.phase10.delta == 1,
                    "Skill + emits LifecycleEmbarkAdjustSkill(dwarf=0, skill=10, delta=+1)");
        }

        // 补给采购增减与边界禁用
        phase3Click(f, "##M10EmbarkWorkbench", "补给采购##M10EmbarkTab1");
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10SuppliesTable", "-##SupDec", {10000});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustSupply);
            require(cmd.phase10.category_id == 1 && cmd.phase10.item_index == 0 &&
                    cmd.phase10.item_id == 8001 && cmd.phase10.catalog_list_index == 0 && cmd.phase10.delta == -1,
                    "Supply - emits LifecycleEmbarkAdjustSupply(cat=1, item=0, item_id=8001, catalog=0, delta=-1)");
        }
        f.commands.clear();
        phase3Click(f, "##M10SuppliesTable", "+##SupInc", {10000});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustSupply);
            require(cmd.phase10.category_id == 1 && cmd.phase10.item_index == 0 &&
                    cmd.phase10.item_id == 8001 && cmd.phase10.catalog_list_index == 0 && cmd.phase10.delta == 1,
                    "Supply + emits LifecycleEmbarkAdjustSupply(cat=1, item=0, item_id=8001, catalog=0, delta=+1)");
        }
        // catalog_list_index < 0 且 stack_size == 1 允许点击 '-' 退至 0 并透传 item_id；points_remaining (50) < unit_cost (100) 仍禁用 '+'
        f.commands.clear();
        phase3Click(f, "##M10SuppliesTable", "-##SupDec", {20001});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustSupply);
            require(cmd.phase10.category_id == 2 && cmd.phase10.item_index == 1 &&
                    cmd.phase10.item_id == 9001 && cmd.phase10.catalog_list_index == -1 && cmd.phase10.delta == -1,
                    "Supply item with catalog_list_index<0 allows '-' at stack_size==1 and forwards item_id");
        }
        f.commands.clear();
        phase3Click(f, "##M10SuppliesTable", "+##SupInc", {20001});
        f.frame(1);
        require(f.commands.empty(),
                "Supply item with points_remaining<unit_cost still disables '+'");

        // catalog_list_index >= 0 且 stack_size == 1 允许点击 '-' 退至 0 移除该项
        f.commands.clear();
        phase3Click(f, "##M10SuppliesTable", "-##SupDec", {30000});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustSupply);
            require(cmd.phase10.category_id == 3 && cmd.phase10.item_index == 0 &&
                    cmd.phase10.item_id == 8002 && cmd.phase10.catalog_list_index == 7 && cmd.phase10.delta == -1,
                    "Supply item with catalog_list_index>=0 allows '-' at stack_size==1 and forwards item_id");
        }

        // 切换至「可购目录」，验证从目录增减补给发射带 catalog_list_index 的命令
        phase3Click(f, "##M10SuppliesPane", "可购目录##M10SupplyModeCatalog");
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10SupplyCatalogTable", "-##CatSupDec", {4, 12});
        f.frame(1);
        require(f.commands.empty(),
                "Catalog supply with chosen_count==0 must disable '-'");
        f.commands.clear();
        phase3Click(f, "##M10SupplyCatalogTable", "+##CatSupInc", {4, 12});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustSupply);
            require(cmd.phase10.category_id == 4 && cmd.phase10.item_index == -1 &&
                    cmd.phase10.catalog_list_index == 12 && cmd.phase10.delta == 1,
                    "Catalog supply + emits LifecycleEmbarkAdjustSupply(cat=4, item=-1, catalog=12, delta=+1)");
        }
        f.commands.clear();
        phase3Click(f, "##M10SupplyCatalogTable", "-##CatSupDec", {1, 0});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustSupply);
            require(cmd.phase10.category_id == 1 && cmd.phase10.item_index == -1 &&
                    cmd.phase10.catalog_list_index == 0 && cmd.phase10.delta == -1,
                    "Catalog supply - emits LifecycleEmbarkAdjustSupply(cat=1, item=-1, catalog=0, delta=-1)");
        }
        phase3Click(f, "##M10SuppliesPane", "已选补给##M10SupplyModeChosen");
        f.frame(2);

        // 随行牲畜增减与边界禁用
        phase3Click(f, "##M10EmbarkWorkbench", "随行牲畜##M10EmbarkTab2");
        f.frame(2);
        f.commands.clear();
        phase3Click(f, "##M10AnimalsTable", "-##AniDec", {5});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustAnimal);
            require(cmd.phase10.animal_etl_index == 5 && cmd.phase10.delta == -1,
                    "Animal - emits LifecycleEmbarkAdjustAnimal(etl=5, delta=-1)");
        }
        f.commands.clear();
        phase3Click(f, "##M10AnimalsTable", "+##AniInc", {5});
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkAdjustAnimal);
            require(cmd.phase10.animal_etl_index == 5 && cmd.phase10.delta == 1,
                    "Animal + emits LifecycleEmbarkAdjustAnimal(etl=5, delta=+1)");
        }
        // chosen_count == 0 禁用 -；points_remaining (50) < unit_cost (80) 禁用 +
        f.commands.clear();
        phase3Click(f, "##M10AnimalsTable", "-##AniDec", {6});
        phase3Click(f, "##M10AnimalsTable", "+##AniInc", {6});
        f.frame(1);
        require(f.commands.empty(),
                "Animal with chosen_count==0 disables '-' and points_remaining<unit_cost disables '+'");

        // 保存要塞名
        phase3Click(f, "##M10EmbarkWorkbench", "##M10FortName");
        {
            SDL_Event text{};
            text.type = SDL_TEXTINPUT;
            text.text.windowID = SDL_GetWindowID(f.window);
            std::snprintf(text.text.text, sizeof(text.text.text), "%s", "2");
            require(f.frontend.processSdlEvent(text), "Fortress name input consumes SDL_TEXTINPUT");
            f.frame(2);
        }
        f.commands.clear();
        phase3Click(f, "##M10EmbarkWorkbench", "保存名称##M10SaveNames");
        {
            const UiCommand cmd = singleCmd(CommandType::LifecycleEmbarkSetNames);
            require(cmd.phase10.text_primary.find('2') != std::string::npos &&
                    cmd.phase10.text_secondary == "IronBand",
                    "Save fort/group names emits LifecycleEmbarkSetNames");
        }

        // 点击出发 -> 打开确认弹窗 -> 确认直接出发
        f.commands.clear();
        phase3Click(f, "##M10EmbarkFooter", "踏上征途 · 正式出发##M10EmbarkLaunch");
        f.frame(2);
        require(f.commands.empty(),
                "Launch with remaining budget opens confirm popup before emitting LifecycleEmbarkLaunch");
        phase3Click(f, "##M10EmbarkConfirmPopup", "确认直接出发##M10ConfirmLaunch");
        singleCmd(CommandType::LifecycleEmbarkLaunch);

        // 3. SystemLifecycle 输入路由隔离：鼠标左击/右键拖拽与 WASD 全部消费且绝不发要塞命令；Shift+F1 放行
        f.commands.clear();
        require(f.motion(640, 400), "SystemLifecycle consumes mouse motion");
        require(f.button(640, 400, true, SDL_BUTTON_LEFT), "SystemLifecycle consumes left mouse down");
        require(f.button(640, 400, false, SDL_BUTTON_LEFT), "SystemLifecycle consumes left mouse up");
        require(f.button(640, 400, true, SDL_BUTTON_RIGHT), "SystemLifecycle consumes right mouse down");
        require(f.motion(720, 460), "SystemLifecycle consumes right drag motion");
        require(f.button(720, 460, false, SDL_BUTTON_RIGHT), "SystemLifecycle consumes right mouse up");
        for (const SDL_Keycode sym : {SDLK_w, SDLK_a, SDLK_s, SDLK_d}) {
            SDL_Event down{};
            down.type = SDL_KEYDOWN;
            down.key.windowID = SDL_GetWindowID(f.window);
            down.key.keysym.sym = sym;
            down.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
            down.key.state = SDL_PRESSED;
            SDL_Event up = down;
            up.type = SDL_KEYUP;
            up.key.state = SDL_RELEASED;
            require(f.frontend.processSdlEvent(down), "SystemLifecycle consumes WASD keydown");
            require(f.frontend.processSdlEvent(up), "SystemLifecycle consumes WASD keyup");
        }
        // DFCN 保留热键 Shift+F1 必须放行
        {
            SDL_Event down{};
            down.type = SDL_KEYDOWN;
            down.key.windowID = SDL_GetWindowID(f.window);
            down.key.keysym.sym = SDLK_F1;
            down.key.keysym.scancode = SDL_SCANCODE_F1;
            down.key.keysym.mod = KMOD_LSHIFT;
            down.key.state = SDL_PRESSED;
            SDL_Event up = down;
            up.type = SDL_KEYUP;
            up.key.state = SDL_RELEASED;
            require(!f.frontend.processSdlEvent(down), "SystemLifecycle passes through DFCN Shift+F1 keydown");
            require(!f.frontend.processSdlEvent(up), "SystemLifecycle passes through DFCN Shift+F1 keyup");
        }
        f.frame(1);
        require(!f.has(CommandType::SelectMapTile) &&
                !f.has(CommandType::PanCamera) &&
                !f.has(CommandType::StepZLevel),
                "SystemLifecycle never emits fortress SelectMapTile/PanCamera/StepZLevel commands");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }

    // 4. 高缩放边界校验：1280x800 @ scale = 2.0 下 Title / ChooseStartSite / SetupDwarfGame 无越界
    {
        constexpr int kW = 1280;
        constexpr int kH = 800;
        Fixture f(kW, kH);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "Phase 10 high-scale raster target");

        auto lc = std::make_shared<Phase10LifecycleSnapshot>();
        lc->generation = 1;
        lc->screen = LifecycleScreenKind::Title;
        lc->title.can_continue = true;
        lc->title.can_start_world = true;
        lc->title.can_new_world = true;
        lc->title.saves.push_back(SaveSlotEntry{0, 1, "高缩放要塞", "测试世界", "region1", 101, 0});
        lc->site_select.world_width = 16;
        lc->site_select.world_height = 16;
        lc->site_select.world_map_rgba.assign(16u * 16u, IM_COL32(60, 120, 70, 255));
        lc->site_select.embark_location_valid = true;
        lc->embark_setup.initial_selection = false;
        lc->embark_setup.points_remaining = 100;
        lc->embark_setup.fort_name = "ScaleFort";
        lc->embark_setup.group_name = "ScaleGroup";
        lc->embark_setup.dwarves.push_back(EmbarkDwarfEntry{0, "Urist", "", "Urist", 5, {{10, 1}}});
        lc->embark_setup.available_skills.push_back(EmbarkSkillDefEntry{10, "MINING", "Mining", 0});

        f.snapshot.world_loaded = false;
        f.snapshot.in_dwarfmode_default = false;
        f.snapshot.in_fortress_mode = false;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::SystemLifecycle;
        f.snapshot.lifecycle = lc;

        ModConfig config;
        config.ui_scale = 2.0f;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);

        auto checkBounds = [&](const char* win_name) {
            ImGuiWindow* w = phase3Window(win_name);
            const ImRect r = w->Rect();
            require(r.GetWidth() > 0.0f && r.GetHeight() > 0.0f &&
                    r.Min.x >= -0.5f && r.Max.x <= static_cast<float>(kW) + 0.5f &&
                    r.Min.y >= -0.5f && r.Max.y <= static_cast<float>(kH) + 0.5f,
                    "M10Lifecycle window/child must stay within 1280x800 @ 2.0x bounds");
        };

        lc->screen = LifecycleScreenKind::Title;
        ++lc->generation;
        f.frame(2);
        checkBounds("##ModernUiM10Lifecycle");
        checkBounds("##M10TitleNav");
        checkBounds("##M10TitleContent");

        lc->screen = LifecycleScreenKind::ChooseStartSite;
        ++lc->generation;
        f.frame(2);
        checkBounds("##ModernUiM10Lifecycle");
        checkBounds("##M10SiteMapPane");
        checkBounds("##M10SiteSidePane");

        lc->screen = LifecycleScreenKind::SetupDwarfGame;
        lc->embark_setup.initial_selection = false;
        ++lc->generation;
        f.frame(2);
        checkBounds("##ModernUiM10Lifecycle");
        checkBounds("##M10EmbarkBody");
        checkBounds("##M10EmbarkFooter");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
    }
}

void settingsAvoidance(Fixture& f) {
    require(f.snapshot.in_dwarfmode_default,"settings opens in default fortress mode");
    const auto previous=ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(phase3Context);
    // Arial, Noto and the Windows CJK fallback have different advances.
    // Locate the actual control instead of clicking a Linux-specific x offset.
    phase3Click(f,"##ModernUiTopBar","设置[F10]");
    f.frame(2);
    phase3Window("##ModernUiSettingsDrawer");
    require(f.motion(900,120)&&f.frontend.wantCaptureMouse(),"open settings drawer owns its interior");
    f.snapshot.in_dwarfmode_default=false;f.frame(2);
    require(!f.motion(900,120)&&!f.frontend.wantCaptureMouse(),"submenu closes settings drawer and releases mouse");
    ImGui::SetCurrentContext(previous);
}
void chineseGlyphs(Fixture& f) {
    const auto config=f.frontend.currentConfig();
    const auto latin_font=testLatinFontPath();
#if defined(_WIN32)
    std::error_code ec;
    if(config.custom_font_path.empty()||!std::filesystem::is_regular_file(config.custom_font_path,ec)||ec||
       latin_font.empty()||!std::filesystem::is_regular_file(latin_font,ec)||ec) {
        return;
    }
#endif
    require(std::filesystem::is_regular_file(config.custom_font_path),"NotoSansCJK fixture exists");
    require(f.frontend.localizationStatus().active_font_path==config.custom_font_path,"use NotoSansCJK for glyph regression");
    // Render both labels at precisely the same origin through each font. No
    // preceding controls or label widths can shift this comparison. A font
    // missing CJK must render the identical ??[F9] bitmap in both states.
    for(const bool cjk:{false,true}) {
        ImGuiContext* previous=ImGui::GetCurrentContext();
        ImGuiContext* context=ImGui::CreateContext();
        ImGuiIO& io=ImGui::GetIO();io.IniFilename=nullptr;
        io.DisplaySize=ImVec2(1024,768);io.DeltaTime=1.0f/60;
        require(ImGui_ImplSDLRenderer2_Init(f.renderer),"init fixed-origin glyph renderer");
        FontManager fonts;
        const auto path=cjk?config.custom_font_path:latin_font;
        require(fonts.rebuild(2,path,"",true),"build glyph comparison font");
        require(fonts.activeFontPath()==path,"use requested glyph comparison font");
        ImFont* font=io.FontDefault;
        for(const ImWchar ch:{0x8bcd,0x8868,0x539f,0x6587})
            require((font->FindGlyphNoFallback(ch)!=nullptr)==cjk,"CJK glyph coverage matches the positive/negative control");
        if(cjk) for(const ImWchar ch:{0x2190,0x2191,0x2192,0x2193,0x2264,0x2265,0x263c,0x2640,0x2642})
            require(font->FindGlyphNoFallback(ch)!=nullptr,"UI arrows, comparisons, quality and sex symbols are loaded into the font atlas");
        std::vector<Uint32> bitmaps[2];
        for(int i=0;i<2;++i) {
            SDL_SetRenderDrawColor(f.renderer,0,0,0,255);SDL_RenderClear(f.renderer);
            ImGui_ImplSDLRenderer2_NewFrame();ImGui::NewFrame();
            ImGui::GetBackgroundDrawList()->AddText(font,font->FontSize,ImVec2(20,20),IM_COL32_WHITE,
                                                   i==0?"词表[F9]":"原文[F9]");
            ImGui::Render();ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(),f.renderer);
            const SDL_Rect region{20,20,220,40};bitmaps[i].resize(region.w*region.h);
            require(SDL_RenderReadPixels(f.renderer,&region,SDL_PIXELFORMAT_ARGB8888,bitmaps[i].data(),region.w*4)==0,
                    "read fixed-origin mode label");
            for(auto& pixel:bitmaps[i]) pixel=(pixel&0xffffff)>0;
            require(std::count(bitmaps[i].begin(),bitmaps[i].end(),1u)>30,"mode label contains glyph pixels");
        }
        require((bitmaps[0]!=bitmaps[1])==cjk,"same-origin mode labels differ only with real CJK glyphs");
        if(cjk) {
            size_t differences=0;
            for(size_t i=0;i<bitmaps[0].size();++i) differences+=bitmaps[0][i]!=bitmaps[1][i];
            require(differences>30,"real CJK mode labels have substantially different glyph masks");
        }
        ImGui_ImplSDLRenderer2_Shutdown();ImGui::DestroyContext(context);ImGui::SetCurrentContext(previous);
    }

}
void logicalCanvas() {
    Fixture f(1280,720);require(SDL_RenderSetLogicalSize(f.renderer,1024,768)==0,"logical canvas");
    ImGuiMemFreeFunc free_fn;
    ImGui::GetAllocatorFunctions(&phase3Allocator,&free_fn,&phase3AllocatorData);
    ImGui::SetAllocatorFunctions(phase3Alloc,free_fn,phase3AllocatorData);
    f.init();
    ImGui::SetAllocatorFunctions(phase3Allocator,free_fn,phase3AllocatorData);
    ImGui::SetCurrentContext(phase3Context);
    for(int i=0;i<5;++i) {
        int ox,oy;SDL_RenderLogicalToWindow(f.renderer,0,0,&ox,&oy);require(ox==160&&oy==0,"initial logical origin");
        f.frame();SDL_RenderLogicalToWindow(f.renderer,0,0,&ox,&oy);require(ox==160&&oy==0,"five-frame logical origin stable");
        // Read in physical coordinates with logical mapping temporarily disabled.
        SDL_RenderSetLogicalSize(f.renderer,0,0);
        Uint32 pixels[2]{};const SDL_Rect left{40,18,1,1},bar{180,18,1,1};
        require(SDL_RenderReadPixels(f.renderer,&left,SDL_PIXELFORMAT_ARGB8888,&pixels[0],4)==0,"read black border");
        require(SDL_RenderReadPixels(f.renderer,&bar,SDL_PIXELFORMAT_ARGB8888,&pixels[1],4)==0,"read HUD");
        SDL_RenderSetLogicalSize(f.renderer,1024,768);
        require((pixels[0]&0xffffff)==0,"letterbox stays pure black");
        require((pixels[1]&0xffffff)!=0,"logical top bar is visible");
    }
    f.commands.clear();
    const ImVec2 pause_pt=phase3Locate(f,"##ModernUiTopBar","运行中###TopPause");
    float lx=pause_pt.x,ly=pause_pt.y;
    SDL_RenderWindowToLogical(f.renderer,static_cast<int>(pause_pt.x),static_cast<int>(pause_pt.y),&lx,&ly);
    f.click(static_cast<int>(lx),static_cast<int>(ly));
    require(f.has(CommandType::TogglePause),"logical pause click emits command");
    ImGui::SetCurrentContext(nullptr);
}
void avoidance() {
    Fixture f;AlertItem alert;alert.report_id=1;alert.raw_text="Short alert";f.snapshot.alerts.push_back(alert);f.init();f.frame(2);
    require(!f.motion(930,550)&&!f.frontend.wantCaptureMouse(),"short alert leaves map below usable");
    f.snapshot.in_dwarfmode_default=false;f.snapshot.selected_unit.present=true;f.frame(2);
    require(!f.motion(930,100)&&!f.frontend.wantCaptureMouse(),"submenu hides alerts");
    require(!f.motion(100,650)&&!f.frontend.wantCaptureMouse(),"submenu hides selected card");
}
void doubleRow() {
    Fixture f;ModConfig config;config.ui_scale=2;config.custom_font_path=testCjkFontPath();
    ImGuiMemFreeFunc free_fn;
    ImGui::GetAllocatorFunctions(&phase3Allocator,&free_fn,&phase3AllocatorData);
    ImGui::SetAllocatorFunctions(phase3Alloc,free_fn,phase3AllocatorData);
    f.init(config);
    ImGui::SetAllocatorFunctions(phase3Allocator,free_fn,phase3AllocatorData);
    f.frame(2);
    ImGui::SetCurrentContext(nullptr);
    chineseGlyphs(f);
    ImGui::SetCurrentContext(phase3Context);
    require(M1Hud::topBarHeight(ImVec2(1024,768),2)==176,"double-row height");
    f.commands.clear();
    phase3Click(f,"##ModernUiTopBar","运行中###TopPause");
    require(f.has(CommandType::TogglePause),"double-row pause on screen");
    const auto before=f.frontend.currentConfig().glossary_mode;
    phase3Click(f,"##ModernUiTopBar","词表[F9]");
    require(f.frontend.currentConfig().glossary_mode!=before,"double-row glossary on screen");
    ImGui::SetCurrentContext(nullptr);
}

void modernHudFloatingIslandsAndMinimap() {
    // 1. IconAtlas 从 MODERN_UI_SOURCE_DIR/data/assets 真实加载 56 枚图标与 title_hero.png
    {
        Fixture f(1280, 800);
        ImGuiContext* prev_ctx = ImGui::GetCurrentContext();
        ImGuiContext* ctx = ImGui::CreateContext();
        ImGui::SetCurrentContext(ctx);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280.0f, 800.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.Fonts->AddFontDefault();
        io.Fonts->Build();

        // 校验唯一「做旧暖黄卷轴」主题：暖黄中明度纸面 (R > G > B 且亮度受控) + 深铁胆墨高对比度 (>= 9:1) + 硬朗古籍切角
        {
            const ThemePalette p = applyTheme(ThemeId::AgedParchment, 1.0f);
            const ImVec4 surf = p.surface_container_low;
            const ImVec4 ink = p.text_primary;
            require(surf.x > surf.y && surf.y > surf.z,
                    "AgedParchment primary surface must be warm parchment (R > G > B)");
            const auto relLuma = [](const ImVec4& c) {
                auto lin = [](float v) { return (v <= 0.03928f) ? (v / 12.92f) : std::pow((v + 0.055f) / 1.055f, 2.4f); };
                return 0.2126f * lin(c.x) + 0.7152f * lin(c.y) + 0.0722f * lin(c.z);
            };
            const float l_bg = relLuma(surf);
            const float l_fg = relLuma(ink);
            require(l_bg >= 0.45f && l_bg <= 0.72f,
                    "AgedParchment surface luminance stays controlled (warm mid-light, never glaring white)");
            require(l_fg < 0.05f && l_bg > l_fg,
                    "AgedParchment primary ink must be deep iron-gall dark on light parchment");
            const float contrast = (l_bg + 0.05f) / (l_fg + 0.05f);
            require(contrast >= 9.0f,
                    "AgedParchment iron-gall ink on parchment surface must meet >= 9:1 contrast");
            require(p.radius_island <= 4.0f && p.radius_control <= 3.0f &&
                    p.col_seal_bg != 0 && p.col_on_seal != 0 && p.col_brass_rim != 0,
                    "AgedParchment uses crisp ledger corner radii and wax-seal/brass semantic colors");
        }

        IconAtlas atlas;
        require(static_cast<size_t>(IconId::Count) == 56u, "IconId::Count must be exactly 56");
        require(atlas.init(f.renderer, "/nonexistent/game_root", "/nonexistent/hack_root"),
                "IconAtlas loads real atlas assets from MODERN_UI_SOURCE_DIR/data/assets");
        require(atlas.hasAtlas(), "IconAtlas has loaded ui_atlas.png texture");
        require(atlas.hasIconMips(), "IconAtlas generates 32px and 16px per-cell mipmap textures");
        require(atlas.hasParchmentTexture() && atlas.parchmentTexture() != 0,
                "IconAtlas generates seamless procedural parchment micro-texture");
        require(atlas.hasTitleHero() && atlas.titleHeroTexture() != 0 &&
                atlas.titleHeroSize().x > 0.0f && atlas.titleHeroSize().y > 0.0f,
                "IconAtlas has loaded title_hero.png with valid dimensions");

        ImGui::NewFrame();
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        for (size_t i = 0; i < static_cast<size_t>(IconId::Count); ++i) {
            const float x = static_cast<float>((i % 14u) * 28u);
            const float y = static_cast<float>((i / 14u) * 28u);
            atlas.drawIcon(dl, static_cast<IconId>(i), ImVec2(x, y), ImVec2(x + 24.0f, y + 24.0f));
        }
        unsigned int textured_indices = 0;
        for (int i = 0; i < dl->CmdBuffer.Size; ++i) {
            const ImDrawCmd& cmd = dl->CmdBuffer[i];
            if (cmd.ElemCount > 0 && cmd.GetTexID() != 0) {
                textured_indices += cmd.ElemCount;
            }
        }
        require(textured_indices == 56u * 6u,
                "drawing all 56 icons emits exactly 56 textured quads from ui_atlas.png");

        // 校验 16/32/64 三级 Mip 按目标像素尺寸独立选用不同纹理
        ImDrawList* fg_dl = ImGui::GetForegroundDrawList();
        atlas.drawIcon(fg_dl, IconId::Dig, ImVec2(0.0f, 0.0f), ImVec2(16.0f, 16.0f));
        atlas.drawIcon(fg_dl, IconId::Dig, ImVec2(24.0f, 0.0f), ImVec2(56.0f, 32.0f));
        atlas.drawIcon(fg_dl, IconId::Dig, ImVec2(64.0f, 0.0f), ImVec2(120.0f, 56.0f));
        std::vector<ImTextureID> mip_tids;
        for (int i = 0; i < fg_dl->CmdBuffer.Size; ++i) {
            const ImDrawCmd& cmd = fg_dl->CmdBuffer[i];
            if (cmd.ElemCount > 0 && cmd.GetTexID() != 0) {
                if (std::find(mip_tids.begin(), mip_tids.end(), cmd.GetTexID()) == mip_tids.end()) {
                    mip_tids.push_back(cmd.GetTexID());
                }
            }
        }
        require(mip_tids.size() == 3u,
                "IconAtlas selects distinct 16/32/64 mip textures based on icon draw size");
        ImGui::EndFrame();

        MinimapSnapshot mm{};
        mm.generation = 7;
        mm.z = 42;
        mm.map_size_x = 128;
        mm.map_size_y = 96;
        mm.width = 64;
        mm.height = 48;
        mm.rgba.assign(static_cast<size_t>(mm.width) * static_cast<size_t>(mm.height) * 4u, 0xCCu);
        atlas.updateMinimap(f.renderer, &mm);
        require(atlas.minimapTexture() != 0 &&
                std::fabs(atlas.minimapSize().x - 64.0f) < 0.01f &&
                std::fabs(atlas.minimapSize().y - 48.0f) < 0.01f,
                "IconAtlas uploads MinimapSnapshot RGBA texture with exact dimensions");

        atlas.shutdown();
        require(!atlas.hasAtlas() && !atlas.hasIconMips() &&
                !atlas.hasParchmentTexture() && atlas.parchmentTexture() == 0 &&
                !atlas.hasTitleHero() && atlas.minimapTexture() == 0,
                "IconAtlas shutdown releases all SDL textures cleanly");
        ImGui::DestroyContext(ctx);
        ImGui::SetCurrentContext(prev_ctx);
    }

    auto makeRichTakeoverSnapshot = [](int w, int h) {
        FortressSnapshot s{};
        s.world_loaded = true;
        s.map_loaded = true;
        s.in_fortress_mode = true;
        s.in_dwarfmode_default = true;
        s.ui_takeover_active = true;
        s.takeover_scope = TakeoverScope::Fortress;
        s.fortress_name = "铜锤堡";
        s.fortress_translated_name = "Copperhammer";
        s.target_sim_fps = 100;
        s.map_size_x = 128;
        s.map_size_y = 96;
        s.map_size_z = 80;
        s.survival.citizens = 42;
        s.survival.children = 6;
        s.survival.visitors = 4;
        s.survival.pets_livestock = 18;
        s.survival.drinks = 140;
        s.survival.food = 185;
        s.survival.logs = 64;
        s.survival.fuel_coal = 32;
        s.survival.free_beds = 5;
        s.survival.wounded_citizens = 1;
        s.stress.happy_count = 16;
        s.stress.neutral_count = 20;
        s.stress.high_count = 5;
        s.stress.crisis_count = 1;
        s.calendar.year = 106;
        s.calendar.month = 4;
        s.calendar.day = 15;
        s.calendar.season_key = "summer";
        s.calendar.season_progress = 0.62f;
        s.calendar.fps = 96;
        s.calendar.gfps = 60;
        s.viewport.window_x = 20;
        s.viewport.window_y = 16;
        s.viewport.window_z = 42;
        s.viewport.origin_x = 0;
        s.viewport.origin_y = 0;
        s.viewport.map_dim_x = (w + 31) / 32;
        s.viewport.map_dim_y = (h + 31) / 32;
        s.viewport.viewport_zoom_factor = 128;
        s.viewport.logical_w = w;
        s.viewport.logical_h = h;
        s.selected_map_coord = {40, 30, 42};
        s.selected_tile_summary = "Stone Floor";

        s.selected_unit.present = true;
        s.selected_unit.unit_id = 4201;
        s.selected_unit.display_name = "乌里斯特·铁砧";
        s.selected_unit.raw_profession = "Miner";
        s.selected_unit.current_job = "Mine";
        s.selected_unit.stress = -1200;
        s.selected_unit.stress_tier = 0;
        s.selected_unit.pos = {40, 30, 42};
        s.selected_unit.top_skills = {{"MINING", 11}, {"MASONRY", 8}};

        for (int i = 0; i < 3; ++i) {
            AlertItem al{};
            al.report_id = 900 + i;
            al.severity = (i == 0) ? AlertSeverity::Crisis : ((i == 1) ? AlertSeverity::Warning : AlertSeverity::Info);
            al.repeat_count = (i == 0) ? 3 : 1;
            al.year = 106;
            al.raw_text = "Fortress alert #" + std::to_string(i);
            al.pos = {30 + i * 5, 25 + i * 3, 42};
            s.alerts.push_back(std::move(al));
        }

        auto mm = std::make_shared<MinimapSnapshot>();
        mm->generation = 1;
        mm->z = 42;
        mm->map_size_x = 128;
        mm->map_size_y = 96;
        mm->width = 64;
        mm->height = 48;
        mm->rgba.resize(static_cast<size_t>(mm->width) * static_cast<size_t>(mm->height) * 4u, 0xFFu);
        for (int y = 0; y < mm->height; ++y) {
            for (int x = 0; x < mm->width; ++x) {
                const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(mm->width) + static_cast<size_t>(x)) * 4u;
                mm->rgba[idx + 0] = static_cast<uint8_t>(40 + (x * 2) % 120);
                mm->rgba[idx + 1] = static_cast<uint8_t>(60 + (y * 2) % 120);
                mm->rgba[idx + 2] = 90;
                mm->rgba[idx + 3] = 255;
            }
        }
        s.minimap = std::move(mm);
        s.labor = std::make_shared<LaborMatrixSnapshot>();
        s.orders = std::make_shared<WorkOrdersSnapshot>();
        s.military = std::make_shared<MilitarySnapshot>();
        s.overlay = std::make_shared<OverlaySnapshot>();
        return s;
    };

    // 2. 右上小地图渲染 MinimapSnapshot、点击小地图发射正确 FocusCoord、折叠切换 minimap_visible + SaveConfig、
    //    以及在设置抽屉切换 compact_icon_dock 发射 SaveConfig 并改变底栏尺寸
    {
        Fixture f(1280, 800);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "Step4 minimap target");
        f.snapshot = makeRichTakeoverSnapshot(1280, 800);

        ModConfig config{};
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        auto activeWin = [](const char* name) {
            for (auto w : GImGui->Windows) {
                if (w->Active && std::string(w->Name) == name) return true;
            }
            return false;
        };

        require((f.frontend.demandState().flags & kDemandMinimap) != 0,
                "demandState sets kDemandMinimap when hud_visible && minimap_visible");
        require(activeWin("##ModernUiMinimapIsland"), "Minimap island active in takeover mode");

        // 点击小地图中心发射精确世界坐标 FocusCoord (~64, ~48, 42)
        f.commands.clear();
        const ImVec2 mm_center = phase3Locate(f, "##ModernUiMinimapIsland", "##MinimapCanvas");
        f.click(static_cast<int>(mm_center.x), static_cast<int>(mm_center.y));
        {
            auto it = std::find_if(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                return c.type == CommandType::FocusCoord;
            });
            require(it != f.commands.end(), "clicking minimap canvas emits FocusCoord");
            require(std::abs(it->target_coord.x - 64) <= 2 &&
                    std::abs(it->target_coord.y - 48) <= 2 &&
                    it->target_coord.z == 42,
                    "clicking minimap center maps to world center (64, 48, 42)");
        }

        // 点击小地图左上角四分之一处 (u ≈ 0.25, v ≈ 0.25) -> (~32, ~24, 42)
        {
            const ImRect mm_win = phase3Window("##ModernUiMinimapIsland")->Rect();
            const float canvas_w = mm_win.GetWidth() - 16.0f;
            const float canvas_h = canvas_w * (96.0f / 128.0f);
            const int qx = static_cast<int>(mm_center.x - canvas_w * 0.25f);
            const int qy = static_cast<int>(mm_center.y - canvas_h * 0.25f);
            f.commands.clear();
            f.click(qx, qy);
            auto it = std::find_if(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                return c.type == CommandType::FocusCoord;
            });
            require(it != f.commands.end() &&
                    std::abs(it->target_coord.x - 32) <= 3 &&
                    std::abs(it->target_coord.y - 24) <= 3 &&
                    it->target_coord.z == 42,
                    "clicking minimap top-left quadrant maps proportionally to (32, 24, 42)");
        }

        // 点击折叠按钮切换 config.minimap_visible = false 并发射 SaveConfig，高度显著缩小且清除 kDemandMinimap
        const float expanded_h = phase3Window("##ModernUiMinimapIsland")->Rect().GetHeight();
        f.commands.clear();
        phase3Click(f, "##ModernUiMinimapIsland", "###MinimapToggle");
        f.frame(2);
        require(!f.frontend.currentConfig().minimap_visible, "minimap toggle collapses minimap_visible");
        require((f.frontend.demandState().flags & kDemandMinimap) == 0,
                "collapsed minimap clears kDemandMinimap demand flag");
        require(std::any_of(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                    return c.type == CommandType::SaveConfig && !c.config_payload.minimap_visible;
                }),
                "collapsing minimap emits SaveConfig with minimap_visible=false");
        const float collapsed_h = phase3Window("##ModernUiMinimapIsland")->Rect().GetHeight();
        require(collapsed_h < expanded_h - 60.0f && collapsed_h < 48.0f,
                "collapsed minimap renders as compact single-row capsule");

        // 再次点击展开按钮恢复展开态
        f.commands.clear();
        phase3Click(f, "##ModernUiMinimapIsland", "###MinimapToggle");
        f.frame(2);
        require(f.frontend.currentConfig().minimap_visible &&
                (f.frontend.demandState().flags & kDemandMinimap) != 0,
                "clicking toggle again expands minimap and restores kDemandMinimap");
        require(std::any_of(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                    return c.type == CommandType::SaveConfig && c.config_payload.minimap_visible;
                }),
                "expanding minimap emits SaveConfig with minimap_visible=true");

        // 记录全尺寸底栏几何，打开设置抽屉切换 compact_icon_dock 并校验 SaveConfig 与底栏尺寸缩小
        const ImRect dock_full = phase3Window("##ModernUiBottomDock")->Rect();
        phase3Click(f, "##ModernUiTopBar", "设置[F10]");
        f.frame(2);
        require(activeWin("##ModernUiSettingsDrawer") && !activeWin("##ModernUiMinimapIsland"),
                "opening settings drawer hides minimap island to avoid right-edge overlap");

        f.commands.clear();
        phase3Click(f, "##ModernUiSettingsDrawer", "##CompactIconDockToggle");
        f.frame(2);
        require(f.frontend.currentConfig().compact_icon_dock,
                "settings drawer toggle sets compact_icon_dock=true");
        require(std::any_of(f.commands.begin(), f.commands.end(), [](const UiCommand& c) {
                    return c.type == CommandType::SaveConfig && c.config_payload.compact_icon_dock;
                }),
                "toggling compact_icon_dock emits SaveConfig");

        const ImRect dock_compact = phase3Window("##ModernUiBottomDock")->Rect();
        require(dock_compact.GetWidth() < dock_full.GetWidth() - 120.0f &&
                dock_compact.GetHeight() < dock_full.GetHeight() - 8.0f,
                "compact_icon_dock reduces bottom dock width and height");
        require(std::fabs(dock_compact.Max.y - (800.0f - 10.0f)) < 1.0f,
                "compact bottom dock remains floating 10px above bottom");

        // 关闭设置抽屉后验证左侧紧凑告警栏「一键清空」按钮生效
        phase3Click(f, "##ModernUiTopBar", "设置[F10]");
        f.frame(2);
        require(activeWin("##ModernUiAlertStack"), "left compact alert rail visible after closing settings");
        phase3Click(f, "##ModernUiAlertStack", "##AlertClearAll");
        f.frame(2);
        require(!activeWin("##ModernUiAlertStack"), "clicking AlertClearAll clears all visible alerts");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }

    // 3. 多分辨率（1280×800 / 1920×1080 / 2560×1440）浮岛越界、无横向滚动、缝隙穿透与互不重叠检查
    for (const auto& [w, h] : std::array<std::pair<int, int>, 3>{{
             {1280, 800},
             {1920, 1080},
             {2560, 1440},
         }}) {
        Fixture f(w, h);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0, "Step4 multi-res target");
        f.snapshot = makeRichTakeoverSnapshot(w, h);

        ModConfig config{};
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        const float top_h = M1Hud::topBarHeight(ImVec2(static_cast<float>(w), static_cast<float>(h)), 1.0f);
        const ImRect top_r = phase3Window("##ModernUiTopBar")->Rect();
        const ImRect mm_r = phase3Window("##ModernUiMinimapIsland")->Rect();
        const ImRect alert_r = phase3Window("##ModernUiAlertStack")->Rect();
        const ImRect card_r = phase3Window("##ModernUiSelectedCard")->Rect();
        const ImGuiWindow* dock_w = phase3Window("##ModernUiBottomDock");
        const ImRect dock_r = dock_w->Rect();
        const ImRect tile_r = phase3Window("##ModernUiSelectedTileCapsule")->Rect();

        auto inCanvas = [&](const ImRect& r, const char* msg) {
            require(r.GetWidth() > 0.0f && r.GetHeight() > 0.0f &&
                    r.Min.x >= -0.5f && r.Max.x <= static_cast<float>(w) + 0.5f &&
                    r.Min.y >= -0.5f && r.Max.y <= static_cast<float>(h) + 0.5f,
                    msg);
        };
        auto overlap = [](const ImRect& a, const ImRect& b) {
            return a.Min.x < b.Max.x - 0.5f && a.Max.x > b.Min.x + 0.5f &&
                   a.Min.y < b.Max.y - 0.5f && a.Max.y > b.Min.y + 0.5f;
        };

        inCanvas(top_r, "top floating bar stays within canvas");
        inCanvas(mm_r, "minimap island stays within canvas");
        inCanvas(alert_r, "left alert rail stays within canvas");
        inCanvas(card_r, "selected entity card stays within canvas");
        inCanvas(dock_r, "bottom 3-island dock stays within canvas");
        inCanvas(tile_r, "selected tile capsule stays within canvas");

        require(dock_w->ScrollMax.x <= 1.0f,
                "bottom 3-island dock fits centered with zero horizontal scrollbar at 1280/1920/2560");
        require(alert_r.Min.x >= 10.0f && alert_r.Max.x <= 80.0f,
                "compact icon alert rail resides on left edge without blocking center canvas");
        require(mm_r.Min.y >= top_h - 0.5f && alert_r.Min.y >= top_h - 0.5f,
                "minimap island and alert rail start cleanly below top floating islands");

        const std::array<ImRect, 5> islands = {mm_r, alert_r, card_r, dock_r, tile_r};
        for (size_t i = 0; i < islands.size(); ++i) {
            for (size_t j = i + 1; j < islands.size(); ++j) {
                require(!overlap(islands[i], islands[j]),
                        "all floating HUD islands must have zero pairwise overlap");
            }
        }

        // 验证顶部两浮岛之间缝隙与底部三岛之间缝隙均穿透点击到地图（发射 SelectMapTile）
        {
            const int top_gap_x = static_cast<int>(static_cast<float>(w) * 0.58f);
            const int top_gap_y = 24;
            f.commands.clear();
            f.click(top_gap_x, top_gap_y);
            require(f.has(CommandType::SelectMapTile),
                    "gap between top floating islands passes clicks through to world map");

            const int dock_gap_x = static_cast<int>(dock_r.Min.x + 332.0f);
            const int dock_gap_y = static_cast<int>((dock_r.Min.y + dock_r.Max.y) * 0.5f);
            f.commands.clear();
            f.click(dock_gap_x, dock_gap_y);
            require(f.has(CommandType::SelectMapTile),
                    "gap between bottom dock islands passes clicks through to world map");
        }

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }
}

void m10HeroAndM6CategoryIconsVisualCheck() {
    // 1. M10 标题页加载 title_hero.png，绘制全屏等比 aspect-cover 纹理图元且窗口/浮岛无越界
    {
        constexpr int kW = 1280;
        constexpr int kH = 800;
        Fixture f(kW, kH);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "M10 hero visual check raster target");

        auto lc = std::make_shared<Phase10LifecycleSnapshot>();
        lc->generation = 1;
        lc->screen = LifecycleScreenKind::Title;
        lc->title.version_text = "v53.17";
        lc->title.can_continue = true;
        lc->title.can_start_world = true;
        lc->title.can_new_world = true;
        lc->title.can_mods = true;
        lc->title.can_settings = true;
        lc->title.saves.push_back(SaveSlotEntry{0, 1, "地下柱厅要塞", "黑曜世界", "region1-001", 108, 0});

        f.snapshot.world_loaded = false;
        f.snapshot.in_dwarfmode_default = false;
        f.snapshot.in_fortress_mode = false;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::SystemLifecycle;
        f.snapshot.lifecycle = lc;

        ModConfig config{};
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(2);

        const ImTextureID font_tex = ImGui::GetIO().Fonts->TexID;
        bool found_fullscreen_hero_quad = false;
        const ImDrawData* dd = ImGui::GetDrawData();
        require(dd != nullptr && dd->CmdListsCount > 0, "M10 title produces valid ImDrawData");
        for (int i = 0; i < dd->CmdListsCount; ++i) {
            const ImDrawList* dl = dd->CmdLists[i];
            for (int c = 0; c < dl->CmdBuffer.Size; ++c) {
                const ImDrawCmd& cmd = dl->CmdBuffer[c];
                const ImTextureID tid = cmd.GetTexID();
                if (tid == 0 || tid == font_tex || cmd.ElemCount < 6) {
                    continue;
                }
                float min_x = 1e9f, min_y = 1e9f, max_x = -1e9f, max_y = -1e9f;
                bool uvs_valid = true;
                for (unsigned int e = 0; e < cmd.ElemCount; ++e) {
                    const ImDrawIdx idx = dl->IdxBuffer[static_cast<int>(cmd.IdxOffset + e)];
                    const ImDrawVert& v = dl->VtxBuffer[static_cast<int>(cmd.VtxOffset + idx)];
                    min_x = std::min(min_x, v.pos.x);
                    min_y = std::min(min_y, v.pos.y);
                    max_x = std::max(max_x, v.pos.x);
                    max_y = std::max(max_y, v.pos.y);
                    if (v.uv.x < -1e-4f || v.uv.x > 1.0001f || v.uv.y < -1e-4f || v.uv.y > 1.0001f) {
                        uvs_valid = false;
                    }
                }
                if (uvs_valid &&
                    std::fabs(min_x) < 1.0f && std::fabs(min_y) < 1.0f &&
                    std::fabs(max_x - static_cast<float>(kW)) < 1.0f &&
                    std::fabs(max_y - static_cast<float>(kH)) < 1.0f) {
                    found_fullscreen_hero_quad = true;
                }
            }
        }
        require(found_fullscreen_hero_quad,
                "M10 title screen must render full-screen aspect-cover title_hero.png texture quad");

        for (const char* wname : {"##ModernUiM10Lifecycle", "##M10TitleNav", "##M10TitleContent"}) {
            const ImRect r = phase3Window(wname)->Rect();
            require(r.Min.x >= -0.5f && r.Max.x <= static_cast<float>(kW) + 0.5f &&
                    r.Min.y >= -0.5f && r.Max.y <= static_cast<float>(kH) + 0.5f,
                    "M10 title floating islands stay strictly within viewport");
        }
        {
            const ImRect content_r = phase3Window("##M10TitleContent")->Rect();
            require(content_r.Max.x <= static_cast<float>(kW) * 0.75f,
                    "M10 title widescreen content island leaves right hero art clearly visible");
        }
        require(ImGui::GetCurrentContext()->ColorStack.Size == 0,
                "M10 title ColorStack balanced");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }

    // 2. M6 建造抽屉渲染 3 主页签与 8 大建筑分类图标，且纹理图元与 ColorStack 正常
    {
        constexpr int kW = 1280;
        constexpr int kH = 800;
        Fixture f(kW, kH);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "M6 category icons visual check raster target");

        f.snapshot.in_fortress_mode = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.viewport.logical_w = kW;
        f.snapshot.viewport.logical_h = kH;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 25;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.construction = std::make_shared<Phase7ConstructionSnapshot>();

        ModConfig config{};
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(2);

        phase3Click(f, "##ModernUiBottomDock", "建造 [V]");
        f.frame(2);

        const ImGuiWindow* dock = phase3Window("##ModernUiConstructionDock");
        const ImRect dock_r = dock->Rect();
        require(dock_r.Min.x >= -0.5f && dock_r.Max.x <= static_cast<float>(kW) + 0.5f &&
                dock_r.Min.y >= -0.5f && dock_r.Max.y <= static_cast<float>(kH) + 0.5f,
                "M6 floating construction drawer stays within viewport");

        static constexpr const char* kAllEightCategories[] = {
            "地形墙地", "生产车间", "冶炼熔炉", "生活家具",
            "门窗格栅", "农田道路桥梁", "陷阱攻城", "机械动力",
        };
        for (const char* cat : kAllEightCategories) {
            const ImVec2 pt = phase3Locate(f, "##ModernUiConstructionDock", cat);
            require(dock_r.Contains(pt), "M6 blueprint category chip lies inside construction drawer");
        }

        const ImTextureID font_tex = ImGui::GetIO().Fonts->TexID;
        int icon_quads_in_drawer = 0;
        const ImDrawData* dd = ImGui::GetDrawData();
        for (int i = 0; i < dd->CmdListsCount; ++i) {
            const ImDrawList* dl = dd->CmdLists[i];
            for (int c = 0; c < dl->CmdBuffer.Size; ++c) {
                const ImDrawCmd& cmd = dl->CmdBuffer[c];
                const ImTextureID tid = cmd.GetTexID();
                if (tid == 0 || tid == font_tex || cmd.ElemCount < 6) {
                    continue;
                }
                const ImDrawIdx idx = dl->IdxBuffer[static_cast<int>(cmd.IdxOffset)];
                const ImVec2 pos = dl->VtxBuffer[static_cast<int>(cmd.VtxOffset + idx)].pos;
                if (dock_r.Contains(pos)) {
                    icon_quads_in_drawer += static_cast<int>(cmd.ElemCount / 6);
                }
            }
        }
        require(icon_quads_in_drawer >= 11,
                "M6 blueprint tab must render >= 11 atlas icon quads (3 main tabs + 8 blueprint categories)");
        require(ImGui::GetCurrentContext()->ColorStack.Size == 0,
                "M6 blueprint tab ColorStack balanced");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }
}

void astraHighFixesAndDeviceResetRegression() {
    // (a) 1280x800 @ 200% 缩放下，##ModernUiBottomDock 存在横向滚动条时，
    //     点击/拖动滚动条（含浮岛缝隙正下方轨道）被 UI 消费且绝不发射 SelectMapTile / ApplyDesignationBox
    {
        constexpr int kW = 1280;
        constexpr int kH = 800;
        Fixture f(kW, kH);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "bottom dock hscroll regression target");

        f.snapshot.in_fortress_mode = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.viewport.window_x = 10;
        f.snapshot.viewport.window_y = 10;
        f.snapshot.viewport.window_z = 42;
        f.snapshot.viewport.origin_x = 0;
        f.snapshot.viewport.origin_y = 0;
        f.snapshot.viewport.map_dim_x = 40;
        f.snapshot.viewport.map_dim_y = 25;
        f.snapshot.viewport.viewport_zoom_factor = 128;
        f.snapshot.viewport.logical_w = kW;
        f.snapshot.viewport.logical_h = kH;
        f.snapshot.construction = std::make_shared<Phase7ConstructionSnapshot>();

        ModConfig config{};
        config.ui_scale = 2.0f;
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        ImGuiWindow* dock_w = phase3Window("##ModernUiBottomDock");
        const ImRect dock_r = dock_w->Rect();
        require(dock_w->ScrollMax.x > 0.5f,
                "1280x800 @ 200% bottom dock must have horizontal scrollbar");

        const float sb_h = ImGui::GetStyle().ScrollbarSize;
        const int sb_y = static_cast<int>(dock_r.Max.y - sb_h * 0.5f);
        const int sb_x0 = static_cast<int>(dock_r.Min.x + 80.0f);
        const int sb_x1 = static_cast<int>(dock_r.Min.x + 320.0f);

        // 普通态：拖动横向滚动条滑块必须滚动底栏且不触发 SelectMapTile
        f.commands.clear();
        require(f.motion(sb_x0, sb_y) && f.frontend.wantCaptureMouse(),
                "hovering bottom dock horizontal scrollbar captured by UI");
        require(f.button(sb_x0, sb_y, true), "scrollbar press captured by UI");
        f.frame(1);
        require(f.motion(sb_x1, sb_y), "scrollbar drag captured by UI");
        f.frame(1);
        require(f.button(sb_x1, sb_y, false), "scrollbar release captured by UI");
        f.frame(2);
        require(dock_w->Scroll.x > 1.0f, "dragging bottom dock scrollbar updates Scroll.x");
        require(!f.has(CommandType::SelectMapTile) && !f.has(CommandType::ApplyDesignationBox),
                "dragging bottom dock scrollbar must not emit map selection or designation commands");

        // 激活 M6 挖掘框选工具后，在岛1/岛2缝隙正下方的滚动条轨道处点击与拖动仍不得触发地图施工
        require(phase3Key(f, SDLK_b, true) && phase3Key(f, SDLK_b, false), "open M6 designation tab via B");
        f.frame(2);
        phase3Click(f, "##M6DesigPane", "挖矿");
        f.frame(2);

        const int gap_sb_x0 = static_cast<int>(std::clamp(dock_r.Min.x + 528.0f - dock_w->Scroll.x,
                                                          dock_r.Min.x + 16.0f,
                                                          dock_r.Max.x - 120.0f));
        const int gap_sb_x1 = gap_sb_x0 + 80;
        f.commands.clear();
        require(f.motion(gap_sb_x0, sb_y), "scrollbar track motion captured while M6 tool active");
        require(f.button(gap_sb_x0, sb_y, true), "scrollbar track down captured while M6 tool active");
        f.frame(1);
        require(f.motion(gap_sb_x1, sb_y), "scrollbar track drag captured while M6 tool active");
        f.frame(1);
        require(f.button(gap_sb_x1, sb_y, false), "scrollbar track up captured while M6 tool active");
        f.frame(2);
        require(!f.has(CommandType::SelectMapTile) && !f.has(CommandType::ApplyDesignationBox),
                "dragging bottom dock scrollbar while M6 tool active must not emit map selection or construction commands");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }

    // (b) 先 SDL_DestroyRenderer(renderer) 再调用 frontend.shutdownDetached() 不崩溃
    {
        SDL_Window* win = SDL_CreateWindow("Detached shutdown regression", 0, 0, 1024, 768, SDL_WINDOW_HIDDEN);
        require(win != nullptr, "create detached shutdown window");
        SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
        require(ren != nullptr, "create detached shutdown renderer");

        UiFrontend frontend;
        ModConfig config{};
        config.custom_font_path = testLatinFontPath();
        require(frontend.init(win, ren, "/nonexistent/detached", "/nonexistent/detached/hack", config),
                "detached shutdown frontend init");

        FortressSnapshot snap{};
        snap.world_loaded = true;
        snap.map_loaded = true;
        snap.in_fortress_mode = true;
        snap.in_dwarfmode_default = true;
        snap.ui_takeover_active = true;
        snap.takeover_scope = TakeoverScope::Fortress;
        snap.map_size_x = 64;
        snap.map_size_y = 64;
        snap.viewport.logical_w = 1024;
        snap.viewport.logical_h = 768;
        auto mm = std::make_shared<MinimapSnapshot>();
        mm->generation = 1;
        mm->z = 40;
        mm->map_size_x = 64;
        mm->map_size_y = 64;
        mm->width = 32;
        mm->height = 32;
        mm->rgba.assign(32u * 32u * 4u, 0xAAu);
        snap.minimap = mm;

        std::vector<UiCommand> cmds;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        frontend.renderFrame(win, ren, snap, {}, cmds);
        frontend.renderFrame(win, ren, snap, {}, cmds);

        // 模拟宿主先行销毁 SDL_Renderer，释放其管理的全部纹理后再通知前端做分离清理
        SDL_DestroyRenderer(ren);
        ren = nullptr;

        frontend.shutdownDetached();
        // 二次调用与析构阶段均应安全无副作用
        frontend.shutdownDetached();
        frontend.shutdown();

        SDL_DestroyWindow(win);
    }

    // (c) 发送 SDL_RENDER_DEVICE_RESET 事件返回 false，且下一帧自动重建 IconAtlas 纹理并正常渲染 56 枚图标与标题图
    {
        constexpr int kW = 1280;
        constexpr int kH = 800;
        Fixture f(kW, kH);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "device reset regression target");

        auto lc = std::make_shared<Phase10LifecycleSnapshot>();
        lc->generation = 1;
        lc->screen = LifecycleScreenKind::Title;
        lc->title.version_text = "v53.17";
        lc->title.can_continue = true;
        lc->title.can_start_world = true;
        lc->title.saves.push_back(SaveSlotEntry{0, 1, "铁砧要塞", "山脉世界", "region1-001", 105, 0});

        f.snapshot.world_loaded = false;
        f.snapshot.in_dwarfmode_default = false;
        f.snapshot.in_fortress_mode = false;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::SystemLifecycle;
        f.snapshot.lifecycle = lc;

        ModConfig config{};
        config.custom_font_path = testLatinFontPath();
        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config);
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(2);

        auto findFullscreenHeroTex = [&](int w, int h) -> ImTextureID {
            const ImTextureID font_tex = ImGui::GetIO().Fonts->TexID;
            const ImDrawData* dd = ImGui::GetDrawData();
            if (dd == nullptr) return 0;
            for (int i = 0; i < dd->CmdListsCount; ++i) {
                const ImDrawList* dl = dd->CmdLists[i];
                for (int c = 0; c < dl->CmdBuffer.Size; ++c) {
                    const ImDrawCmd& cmd = dl->CmdBuffer[c];
                    const ImTextureID tid = cmd.GetTexID();
                    if (tid == 0 || tid == font_tex || cmd.ElemCount < 6) continue;
                    float min_x = 1e9f, min_y = 1e9f, max_x = -1e9f, max_y = -1e9f;
                    for (unsigned int e = 0; e < cmd.ElemCount; ++e) {
                        const ImDrawIdx idx = dl->IdxBuffer[static_cast<int>(cmd.IdxOffset + e)];
                        const ImDrawVert& v = dl->VtxBuffer[static_cast<int>(cmd.VtxOffset + idx)];
                        min_x = std::min(min_x, v.pos.x);
                        min_y = std::min(min_y, v.pos.y);
                        max_x = std::max(max_x, v.pos.x);
                        max_y = std::max(max_y, v.pos.y);
                    }
                    if (std::fabs(min_x) < 1.0f && std::fabs(min_y) < 1.0f &&
                        std::fabs(max_x - static_cast<float>(w)) < 1.0f &&
                        std::fabs(max_y - static_cast<float>(h)) < 1.0f) {
                        return tid;
                    }
                }
            }
            return 0;
        };

        require(findFullscreenHeroTex(kW, kH) != 0,
                "title hero texture rendered before SDL_RENDER_DEVICE_RESET");

        // 发送 SDL_RENDER_DEVICE_RESET：必须返回 false 透传给游戏引擎
        SDL_Event reset_ev{};
        reset_ev.type = SDL_RENDER_DEVICE_RESET;
        require(!f.frontend.processSdlEvent(reset_ev),
                "SDL_RENDER_DEVICE_RESET must return false to pass through to host engine");

        // 下一帧自动重建字体纹理与 IconAtlas（含 title_hero.png 与全部图标）
        f.frame(2);
        require(ImGui::GetIO().Fonts->TexID != 0,
                "font texture rebuilt after SDL_RENDER_DEVICE_RESET");
        require(findFullscreenHeroTex(kW, kH) != 0,
                "title hero texture rebuilt and rendered after SDL_RENDER_DEVICE_RESET");

        // 切至要塞接管态并附带固定 generation=1 的小地图快照，校验小地图与图标图集均可正常重建绘制
        f.snapshot.world_loaded = true;
        f.snapshot.map_loaded = true;
        f.snapshot.in_fortress_mode = true;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.map_size_x = 128;
        f.snapshot.map_size_y = 96;
        f.snapshot.viewport = {20, 16, 42, 128, 0, 0, 40, 25, kW, kH};
        auto mm = std::make_shared<MinimapSnapshot>();
        mm->generation = 1;
        mm->z = 42;
        mm->map_size_x = 128;
        mm->map_size_y = 96;
        mm->width = 64;
        mm->height = 48;
        mm->rgba.assign(64u * 48u * 4u, 0xCCu);
        f.snapshot.minimap = mm;
        f.frame(2);

        // 再发一次 SDL_RENDER_DEVICE_RESET（同一小地图 generation=1 不变），验证小地图缓存被清空并立即重传
        require(!f.frontend.processSdlEvent(reset_ev),
                "second SDL_RENDER_DEVICE_RESET returns false");
        f.frame(2);

        const ImTextureID font_tex = ImGui::GetIO().Fonts->TexID;
        const ImRect dock_r = phase3Window("##ModernUiBottomDock")->Rect();
        const ImRect mm_r = phase3Window("##ModernUiMinimapIsland")->Rect();
        int dock_icon_quads = 0;
        int minimap_tex_quads = 0;
        const ImDrawData* dd = ImGui::GetDrawData();
        require(dd != nullptr && dd->CmdListsCount > 0, "valid ImDrawData after device reset");
        for (int i = 0; i < dd->CmdListsCount; ++i) {
            const ImDrawList* dl = dd->CmdLists[i];
            for (int c = 0; c < dl->CmdBuffer.Size; ++c) {
                const ImDrawCmd& cmd = dl->CmdBuffer[c];
                const ImTextureID tid = cmd.GetTexID();
                if (tid == 0 || tid == font_tex || cmd.ElemCount < 6) continue;
                const ImDrawIdx idx = dl->IdxBuffer[static_cast<int>(cmd.IdxOffset)];
                const ImVec2 pos = dl->VtxBuffer[static_cast<int>(cmd.VtxOffset + idx)].pos;
                if (dock_r.Contains(pos)) {
                    dock_icon_quads += static_cast<int>(cmd.ElemCount / 6);
                }
                if (mm_r.Contains(pos)) {
                    minimap_tex_quads += static_cast<int>(cmd.ElemCount / 6);
                }
            }
        }
        require(dock_icon_quads >= 19,
                "bottom dock renders rebuilt atlas icon quads after SDL_RENDER_DEVICE_RESET");
        require(minimap_tex_quads >= 1,
                "minimap texture is re-uploaded and rendered after SDL_RENDER_DEVICE_RESET");

        // 同步校验 IconAtlas 经历 shutdown(true) -> init() 重建后全部 56 枚图标与标题图完整可用
        IconAtlas atlas;
        require(atlas.init(f.renderer, "/nonexistent/reset", "/nonexistent/reset/hack"),
                "IconAtlas initial load succeeds");
        atlas.shutdown(true);
        require(!atlas.hasAtlas() && !atlas.hasIconMips() && !atlas.hasParchmentTexture() && !atlas.hasTitleHero(),
                "IconAtlas cleared before rebuild");
        require(atlas.init(f.renderer, "/nonexistent/reset", "/nonexistent/reset/hack"),
                "IconAtlas rebuild after shutdown(true) succeeds");
        require(atlas.hasAtlas() && atlas.hasIconMips() &&
                atlas.hasParchmentTexture() && atlas.parchmentTexture() != 0 &&
                atlas.hasTitleHero() && atlas.titleHeroTexture() != 0,
                "rebuilt IconAtlas restores atlas, mips, parchment and title hero textures");
        {
            ImGuiContext* prev_ctx = ImGui::GetCurrentContext();
            ImGuiContext* scratch_ctx = ImGui::CreateContext();
            ImGui::SetCurrentContext(scratch_ctx);
            ImGui::GetIO().DisplaySize = ImVec2(512.0f, 512.0f);
            unsigned char* px = nullptr;
            int pw = 0, ph = 0;
            ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&px, &pw, &ph);
            ImGui::NewFrame();
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            for (size_t i = 0; i < static_cast<size_t>(IconId::Count); ++i) {
                const float x = static_cast<float>((i % 14u) * 28u);
                const float y = static_cast<float>((i / 14u) * 28u);
                atlas.drawIcon(dl, static_cast<IconId>(i), ImVec2(x, y), ImVec2(x + 24.0f, y + 24.0f));
            }
            unsigned int rebuilt_indices = 0;
            for (int i = 0; i < dl->CmdBuffer.Size; ++i) {
                const ImDrawCmd& cmd = dl->CmdBuffer[i];
                if (cmd.ElemCount > 0 && cmd.GetTexID() != 0) {
                    rebuilt_indices += cmd.ElemCount;
                }
            }
            require(rebuilt_indices == 56u * 6u,
                    "rebuilt IconAtlas renders all 56 icons as textured atlas quads");
            ImGui::EndFrame();
            ImGui::DestroyContext(scratch_ctx);
            ImGui::SetCurrentContext(prev_ctx);
        }

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }
}

void fontAtlas200ScaleAndCompactGlyphs() {
    SDL_Window* win = SDL_CreateWindow("FontAtlas200", 0, 0, 1280, 800, SDL_WINDOW_HIDDEN);
    require(win != nullptr, "create window for 200% font atlas regression");
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    require(ren != nullptr, "create renderer for 200% font atlas regression");

    ImGuiContext* ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx);
    require(ImGui_ImplSDLRenderer2_Init(ren), "init SDLRenderer2 backend for font atlas regression");

    FontManager fm;
    for (const float sc : {1.0f, 1.5f, 2.0f}) {
        require(fm.rebuild(sc, "", "", true), "FontManager::rebuild succeeds across 100%/150%/200%");
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        require(atlas != nullptr && atlas->TexWidth > 0 && atlas->TexWidth <= 4096 &&
                atlas->TexHeight > 0 && atlas->TexHeight <= 4096,
                "font atlas dimensions stay within 4096x4096 across 100%/150%/200%");
        require(atlas->TexID != 0, "font atlas texture uploaded successfully (TexID != 0)");
        std::cout << "  FontAtlas@" << static_cast<int>(sc * 100.0f) << "%: "
                  << atlas->TexWidth << "x" << atlas->TexHeight << std::endl;
    }

    ImFont* caption = fm.captionFont();
    require(caption != nullptr && caption->IsLoaded(), "caption font is loaded at 200% scale");
    if (fm.activeFontPath() != "(ImGui Default)") {
        require(caption->FindGlyphNoFallback(static_cast<ImWchar>(0x62DF)) != nullptr,
                "compact_ui_ranges caption font contains glyph '拟' (U+62DF)");
        require(caption->FindGlyphNoFallback(static_cast<ImWchar>(0x5E27)) != nullptr,
                "compact_ui_ranges caption font contains glyph '帧' (U+5E27)");
        require(caption->FindGlyphNoFallback(static_cast<ImWchar>(0x6E32)) != nullptr,
                "compact_ui_ranges caption font contains glyph '渲' (U+6E32)");
    }

    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui::DestroyContext(ctx);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
}

bool containsCjkUnified(std::string_view text, std::string* out_sample = nullptr) noexcept {
    for (size_t i = 0; i + 2 < text.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(text[i]);
        const unsigned char b = static_cast<unsigned char>(text[i + 1]);
        const unsigned char c = static_cast<unsigned char>(text[i + 2]);
        if ((a & 0xF0u) != 0xE0u || (b & 0xC0u) != 0x80u || (c & 0xC0u) != 0x80u) {
            continue;
        }
        const uint32_t cp = (static_cast<uint32_t>(a & 0x0Fu) << 12) |
                            (static_cast<uint32_t>(b & 0x3Fu) << 6) |
                            static_cast<uint32_t>(c & 0x3Fu);
        if (cp >= 0x4E00u && cp <= 0x9FFFu) {
            if (out_sample != nullptr) {
                const size_t lo = (i > 16) ? (i - 16) : 0;
                const size_t hi = std::min(text.size(), i + 32);
                out_sample->assign(text.data() + lo, hi - lo);
            }
            return true;
        }
    }
    return false;
}

void phaseBilingualAndDfcnParsing() {
    // =========================================================================
    // 1. 语言解析规则与 effectiveGlossaryMode 全组合校验
    // =========================================================================
    require(I18nManager::resolveUiLanguage(UiLanguage::Auto, true, false) == UiLanguage::ZhCn,
            "Auto + DFCN resolves to ZhCn");
    require(I18nManager::resolveUiLanguage(UiLanguage::Auto, true, true) == UiLanguage::ZhCn,
            "Auto + DFCN + zh resolves to ZhCn");
    require(I18nManager::resolveUiLanguage(UiLanguage::Auto, false, true) == UiLanguage::ZhCn,
            "Auto + zh (no DFCN) resolves to ZhCn");
    require(I18nManager::resolveUiLanguage(UiLanguage::Auto, false, false) == UiLanguage::EnUs,
            "Auto + en (no DFCN) resolves to EnUs");
    for (const bool dfcn : {false, true}) {
        for (const bool sys_zh : {false, true}) {
            require(I18nManager::resolveUiLanguage(UiLanguage::ZhCn, dfcn, sys_zh) == UiLanguage::ZhCn,
                    "Forced ZhCn always resolves to ZhCn");
            require(I18nManager::resolveUiLanguage(UiLanguage::EnUs, dfcn, sys_zh) == UiLanguage::EnUs,
                    "Forced EnUs always resolves to EnUs");
        }
    }

    {
        I18nManager lang_mgr;
        lang_mgr.setUiLanguage(UiLanguage::EnUs);
        require(lang_mgr.isEnglishUi() && lang_mgr.resolvedUiLanguage() == UiLanguage::EnUs,
                "setUiLanguage(EnUs) marks English UI active");
        require(lang_mgr.effectiveGlossaryMode(GlossaryMode::GlossaryLookup) == GlossaryMode::Original,
                "English UI forces GlossaryLookup to Original");
        require(lang_mgr.effectiveGlossaryMode(GlossaryMode::Original) == GlossaryMode::Original,
                "English UI keeps Original as Original");

        lang_mgr.setUiLanguage(UiLanguage::ZhCn);
        require(!lang_mgr.isEnglishUi() && lang_mgr.resolvedUiLanguage() == UiLanguage::ZhCn,
                "setUiLanguage(ZhCn) marks Chinese UI active");
        require(lang_mgr.effectiveGlossaryMode(GlossaryMode::GlossaryLookup) == GlossaryMode::GlossaryLookup,
                "Chinese UI preserves GlossaryLookup");
        require(lang_mgr.effectiveGlossaryMode(GlossaryMode::Original) == GlossaryMode::Original,
                "Chinese UI preserves Original");
    }

#if !defined(_WIN32)
    {
        struct LocaleGuard {
            struct Variable { const char* name; bool present; std::string value; };
            std::vector<Variable> variables;
            LocaleGuard() {
                for (const auto name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
                    const char* value = std::getenv(name);
                    variables.push_back({name, value != nullptr, value ? value : ""});
                }
            }
            ~LocaleGuard() {
                for (const auto& variable : variables) {
                    if (variable.present) setenv(variable.name, variable.value.c_str(), 1);
                    else unsetenv(variable.name);
                }
            }
        } locale_guard;
        require(setenv("LC_ALL", "C", 1) == 0 && setenv("LC_MESSAGES", "zh_CN.UTF-8", 1) == 0 &&
                setenv("LANG", "zh_CN.UTF-8", 1) == 0, "set locale priority test environment");
        require(!I18nManager::detectSystemPrefersChinese(), "LC_ALL=C overrides Chinese lower-priority locales");
        require(setenv("LC_ALL", "", 1) == 0, "clear LC_ALL for locale priority test");
        require(I18nManager::detectSystemPrefersChinese(), "empty LC_ALL falls through to LC_MESSAGES");
        require(setenv("LC_MESSAGES", "C", 1) == 0, "set non-Chinese LC_MESSAGES");
        require(!I18nManager::detectSystemPrefersChinese(), "LC_MESSAGES=C overrides Chinese LANG");
        require(unsetenv("LC_MESSAGES") == 0, "unset LC_MESSAGES for locale priority test");
        require(I18nManager::detectSystemPrefersChinese(), "missing LC_MESSAGES falls through to LANG");
    }
#endif

    // =========================================================================
    // 2. DFCN 外部 TSV / 模板 / 复合词沙箱测试（全量隔离临时目录，RAII 清理）
    // =========================================================================
    {
        struct SandboxGuard {
            std::filesystem::path root;
            explicit SandboxGuard(std::filesystem::path p) : root(std::move(p)) {}
            ~SandboxGuard() {
                std::error_code ec;
                std::filesystem::remove_all(root, ec);
            }
        };

        static unsigned long sandbox_seq = 0;
#if defined(_WIN32)
        const unsigned long pid = static_cast<unsigned long>(GetCurrentProcessId());
#else
        const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
        const std::filesystem::path sandbox_root =
            std::filesystem::temp_directory_path() /
            ("modern-ui-dfcn-sandbox-" + std::to_string(pid) + "-" + std::to_string(++sandbox_seq));
        SandboxGuard sandbox_guard(sandbox_root);

        const std::filesystem::path runtime_dir = sandbox_root / "dfcn" / "data" / "runtime";
        std::filesystem::create_directories(runtime_dir);

        {
            std::ofstream ofs(runtime_dir / "translations.tsv", std::ios::binary | std::ios::trunc);
            require(ofs.is_open(), "create sandbox translations.tsv");
            ofs << "# sandbox DFCN translations\n"
                << "Sandbox Forge\t沙盒锻炉\thP\n"
                << "Sandbox Hall\t沙盒大厅\thP\n"
                << "Fortress\t要塞\thP\n"
                << "{s} has struck {e} in the {s} ({d}/{d})\t{s1}在{s2}击中了{e1}（{d2}/{d1}）\thPt\n"
                << "Crafted {d} {s} at {e}\t在{e}制作了{d}件{s}\twtl\n"
                << "Press {k} to confirm\t按{k1}确认\thPt\n"
                << "Release {k} to cancel\t松开{k}取消\thPt\n"
                << "FlagQTerm\t禁用Q\tq\n"
                << "FlagATerm\t禁用A\tPa\n"
                << "FlagBTerm\t禁用B\thPb\n"
                << "FlagUTerm\t禁用U\tu\n"
                << "FlagVTerm\t禁用V\thPv\n"
                << "FlagDTerm\t禁用D\tD\n"
                << "FlagPureHTerm\t禁用纯H\th\n"
                << "Blocked {s} template here\t不应加载{s}\tht\n"
                << "BlockedQ {s} template here\t不应加载Q{s}\thPtq\n";
        }
        {
            std::ofstream ofs(runtime_dir / "procedural-terms.tsv", std::ios::binary | std::ios::trunc);
            require(ofs.is_open(), "create sandbox procedural-terms.tsv");
            ofs << "# sandbox procedural terms\n"
                << "Sandbox Forge\t不应覆盖翻译表\n"
                << "gabbroic\t辉长质\n"
                << "sunstone\tHEAD\t日光石\n"
                << "obsidianite\tADJ\t黑曜质\n";
        }
        {
            std::ofstream ofs(runtime_dir / "instrument-translations.tsv", std::ios::binary | std::ios::trunc);
            require(ofs.is_open(), "create sandbox instrument-translations.tsv");
            ofs << "# sandbox instrument translations\n"
                << "INST_LUTE\tdwarven lute\t矮人鲁特琴\n";
        }

        {
            std::ofstream civilization(runtime_dir / "civilization-name-terms.tsv");
            civilization << "ARMOR\t护甲盟\n";
            std::ofstream government(runtime_dir / "site-government-name-terms.tsv");
            government << "ANVIL\t砧议会\n";
        }

        I18nManager i18n;
        i18n.loadAll(sandbox_root.string(), (sandbox_root / "hack").string(), "");
        i18n.setUiLanguage(UiLanguage::ZhCn);

        require(i18n.status().dfcn_detected, "sandbox DFCN runtime detected");
        require(i18n.status().dfcn_templates == 4,
                "valid hPt, wtl and key templates loaded (ht/hPtq excluded)");
        require(i18n.status().dfcn_entries >= 6, "sandbox DFCN entries loaded");

        auto tr = [&](std::string_view raw) -> std::string {
            const std::string_view res = i18n.translateTerm(raw, GlossaryMode::GlossaryLookup);
            return std::string(res.data(), res.size());
        };

        // hP 精确匹配 + procedural/instrument 加载 + 不覆盖 translations.tsv
        require(tr("Sandbox Forge") == "沙盒锻炉", "hP exact match works and is not overwritten by procedural-terms.tsv");
        require(tr("Sandbox Hall") == "沙盒大厅", "hP exact match second entry");
        require(tr("gabbroic") == "辉长质", "procedural-terms 2-col entry loaded");
        require(tr("sunstone") == "日光石", "procedural-terms HEAD 3-col entry loaded");
        require(tr("obsidianite") == "黑曜质", "procedural-terms ADJ 3-col entry loaded");
        require(tr("dwarven lute") == "矮人鲁特琴", "instrument-translations 3-col entry loaded");

        require(tr("Press Fortress to confirm") == "按Fortress确认",
                "numbered {k1} preserves key text even when it has a glossary translation");
        require(tr("Release Ctrl+Shift+Enter to cancel") == "松开Ctrl+Shift+Enter取消",
                "sequential {k} preserves key sequence verbatim");

        require(tr("ARMOR") != "护甲盟" && tr("ANVIL") != "砧议会",
                "name-specific dictionaries do not override ordinary item terms");

        // 受限标志位 q/a/b/u/v/D/纯h 及非法模板不被误加载
        for (const char* blocked : {"FlagQTerm", "FlagATerm", "FlagBTerm", "FlagUTerm",
                                    "FlagVTerm", "FlagDTerm", "FlagPureHTerm",
                                    "Blocked Miner template here", "BlockedQ Miner template here"}) {
            require(tr(blocked) == blocked, "restricted DFCN flags must not be loaded");
        }

        // hPt 编号占位符模板 ({s1}/{s2}/{e1}/{d2}/{d1}) 与 wtl 顺序模板
        require(tr("Miner has struck Goblin in the Fortress (3/10)") == "矿工在要塞击中了哥布林（10/3）",
                "hPt numbered template translates and reorders {s1}/{s2}/{e1}/{d2}/{d1}");
        require(tr("Crafted 4 granite bed at Sandbox Forge") == "在沙盒锻炉制作了4件花岗岩床铺",
                "wtl sequential template translates nested compound {s}, integer {d}, exact {e}");
        require(tr("Crafted many granite bed at Sandbox Forge") == "Crafted many granite bed at Sandbox Forge",
                "template {d} placeholder rejects non-integer capture");

        // 品质符号与数量剥离还原
        require(tr("-granite bed-") == "-花岗岩床铺-", "well-crafted dashes stripped and restored");
        require(tr("«steel battle axe»") == "«精钢战斧»", "decorated guillemets stripped and restored");
        require(tr("5 granite boulders") == "5 花岗岩原石", "leading count and plural boulder translated");
        require(tr("iron bars [10]") == "铁锭 [10]", "bracketed quantity suffix preserved");

        // 工单动词前缀与复合名词
        require(tr("Make granite bed") == "制作花岗岩床铺", "work order verb prefix + compound noun translated");
        require(tr("hematite battle axe") == "赤铁矿战斧", "compound material + weapon noun translated");

        // 人名/专名守卫（原样保留，绝不半译）
        require(tr("Urist McMiner") == "Urist McMiner", "proper name Urist McMiner preserved verbatim");
        require(tr("Urist bed") == "Urist bed", "mixed unknown name + known noun never partially translated");

        // Original 模式始终原样返回
        require(i18n.translateTerm("Sandbox Forge", GlossaryMode::Original) == "Sandbox Forge",
                "Original mode bypasses DFCN glossary");

        // 动态缓存上限与 trimDynamicCacheIfNeeded() 校验
        for (int i = 1; i <= 8192; ++i) {
            const std::string key = std::to_string(i) + " granite boulders";
            const std::string_view out = i18n.translateTerm(key, GlossaryMode::GlossaryLookup);
            if (i == 1) {
                require(out == "1 花岗岩原石", "dynamic cache stores first synthetic item");
            }
        }
        require(tr("9000 granite boulders") == "9000 granite boulders",
                "dynamic cache cap prevents unbounded growth before trim");
        i18n.trimDynamicCacheIfNeeded();
        require(tr("9000 granite boulders") == "9000 花岗岩原石",
                "trimDynamicCacheIfNeeded clears dynamic cache and restores dynamic translation");

#if defined(__linux__)
        // Restore permissions before SandboxGuard removes the temporary files, including on failure.
        struct PermissionsGuard {
            std::filesystem::path path;
            std::filesystem::perms original;
            ~PermissionsGuard() {
                std::error_code ec;
                std::filesystem::permissions(path, original, ec);
            }
        } permissions_guard{runtime_dir / "translations.tsv",
                            std::filesystem::status(runtime_dir / "translations.tsv").permissions()};
        std::filesystem::permissions(permissions_guard.path, std::filesystem::perms::none);
        require(!std::ifstream(permissions_guard.path).is_open(), "sandbox translations.tsv is unreadable");
        i18n.loadAll(sandbox_root.string(), (sandbox_root / "hack").string(), "");
        require(tr("Sandbox Hall") == "Sandbox Hall", "unreadable translations.tsv is skipped");
        require(tr("gabbroic") == "辉长质" && tr("dwarven lute") == "矮人鲁特琴",
                "other readable DFCN dictionaries survive unreadable translations.tsv");
        require(tr("granite bed") == "花岗岩床铺", "builtin glossary survives unreadable DFCN file");
        for (const auto language : {UiLanguage::ZhCn, UiLanguage::EnUs}) {
            Fixture fixture;
            ModConfig config;
            config.ui_language = language;
            fixture.init(config, false, sandbox_root.string());
            fixture.frame();
            require(fixture.frontend.localizationStatus().resolved_ui_language == language,
                    "frontend initializes and renders with unreadable optional DFCN file");
        }
#endif
    }

    // =========================================================================
    // 3. 英文 UI (UiLanguage::EnUs) 实渲染回归 + 语言热切换 + M6/M7 闭屉预览画布刷新
    // =========================================================================
    auto captureRenderedText = [](Fixture& f) -> std::string {
        ImGuiContextHook hook;
        hook.Type = ImGuiContextHookType_NewFramePost;
        hook.Callback = [](ImGuiContext*, ImGuiContextHook*) {
            ImGui::LogToBuffer();
            GImGui->LogWindow = nullptr;
        };
        const auto id = ImGui::AddContextHook(GImGui, &hook);
        f.frame();
        ImGui::RemoveContextHook(GImGui, id);
        std::string text = GImGui->LogBuffer.c_str();
        ImGui::LogFinish();
        return text;
    };

    auto assertNoChinese = [&](const std::string& text, const char* context) {
        std::string sample;
        if (containsCjkUnified(text, &sample)) {
            throw std::runtime_error(std::string("Residual CJK in English UI [") + context + "]: " + sample);
        }
    };

    auto sendKey = [](Fixture& f, SDL_Keycode sym, bool down, Uint16 mod = KMOD_NONE) {
        SDL_Event e{};
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.windowID = SDL_GetWindowID(f.window);
        e.key.keysym.sym = sym;
        e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
        e.key.keysym.mod = mod;
        e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        return f.frontend.processSdlEvent(e);
    };

    // 3a. 要塞 HUD（含设置抽屉、M2–M9 核心面板）与 M6/M7 预览画布语言热切换
    {
        constexpr int kW = 1280;
        constexpr int kH = 800;
        Fixture f(kW, kH);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "bilingual fortress regression target");

        f.snapshot.in_fortress_mode = true;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::Fortress;
        f.snapshot.in_dwarfmode_default = true;
        f.snapshot.world_loaded = true;
        f.snapshot.map_loaded = true;
        f.snapshot.map_size_x = 128;
        f.snapshot.map_size_y = 128;
        f.snapshot.map_size_z = 64;
        f.snapshot.viewport = {0, 0, 50, 128, 0, 0, 40, 25, kW, kH};
        f.snapshot.calendar.year = 105;
        f.snapshot.calendar.season_key = "spring";
        f.snapshot.calendar.paused = true;
        f.snapshot.survival.citizens = 18;
        f.snapshot.survival.food = 120;
        f.snapshot.survival.drinks = 95;

        AlertItem alert{};
        alert.report_id = 7001;
        alert.severity = AlertSeverity::Warning;
        alert.raw_text = "Caravan arrived";
        f.snapshot.alerts.push_back(alert);

        // M2 Labor
        auto labor = std::make_shared<LaborMatrixSnapshot>();
        labor->labor_generation = 1;
        labor->assignable_adult_count = 1;
        labor->valid_labors.push_back({11, "CARPENTER", "Carpentry", "Woodworking", -1, "", false});
        {
            auto& wd = labor->work_details.emplace_back();
            wd.index = 0;
            wd.raw_name = "Miners";
            wd.display_name = "Miners";
            wd.mode = WorkDetailMode::OnlySelected;
            wd.allowed_labors[0] = true;
            auto& row = labor->citizens.emplace_back();
            row.unit_id = 101;
            row.display_name = "Urist McMiner";
            row.raw_profession = "Miner";
            row.current_job = "Idle";
            row.active_labors.fill(false);
            row.labor_skill_ratings.fill(-1);
        }
        f.snapshot.labor = labor;

        // M3 Work Orders
        auto orders = std::make_shared<WorkOrdersSnapshot>();
        orders->orders_generation = 1;
        orders->has_appointed_manager = true;
        orders->manager_has_office = true;
        orders->manager_name = "Urist McManager";
        orders->total_orders = 1;
        orders->queued_count = 1;
        {
            auto& o = orders->orders.emplace_back();
            o.order_id = 10;
            o.queue_index = 0;
            o.title = "Make granite bed";
            o.amount_total = 5;
            o.amount_left = 5;
            o.board_state = OrderBoardState::Queued;
            o.compatible_workshop_ids = {40};
            WorkshopOptionInfo ws{};
            ws.building_id = 40;
            ws.display_name = "Carpenter's Workshop";
            ws.raw_type_key = "Carpenters";
            orders->workshops.push_back(ws);
        }
        f.snapshot.orders = orders;

        // M4 Military
        auto military = std::make_shared<MilitarySnapshot>();
        military->military_generation = 1;
        military->routine_names = {"Off duty", "Staggered training"};
        {
            auto& sq = military->squads.emplace_back();
            sq.squad_id = 50;
            sq.display_name = "Iron Guard";
            sq.cur_routine_idx = 1;
            sq.filled_positions = 1;
            sq.total_positions = 10;
            SoldierEquipRow eq{};
            eq.unit_id = 101;
            eq.display_name = "Urist McMiner";
            eq.position_index = 0;
            sq.soldiers.push_back(eq);
        }
        f.snapshot.military = military;

        // M5 Spatial Overlay
        auto overlay = std::make_shared<OverlaySnapshot>();
        overlay->overlay_generation = 1;
        overlay->isolated_stockpile_count = 1;
        {
            StockpileOverlayItem sp{};
            sp.building_id = 301;
            sp.display_name = "Stone Pile";
            sp.primary_category_key = "stone";
            sp.x1 = 4; sp.y1 = 4; sp.x2 = 6; sp.y2 = 6; sp.z = 50;
            sp.total_tiles = 9;
            overlay->stockpiles.push_back(sp);
        }
        f.snapshot.overlay = overlay;

        // M6 Construction
        auto construction = std::make_shared<Phase7ConstructionSnapshot>();
        construction->generation = 1;
        construction->free_mechanism_count = 4;
        construction->free_minecart_count = 2;
        {
            MaterialCandidateGroup g{};
            g.item_type = 5;
            g.item_type_key = "BOULDER";
            g.mat_type = 0;
            g.mat_index = 42;
            g.raw_name = "granite boulder";
            g.available_count = 18;
            g.nearest_distance = 7;
            construction->material_groups.push_back(g);

            MechanismTriggerItem trig{};
            trig.building_id = 401;
            trig.display_name = "Main Lever";
            trig.constructed = true;
            trig.x = 8; trig.y = 8; trig.z = 50;
            construction->triggers.push_back(trig);

            MechanismLinkableTarget tgt{};
            tgt.building_id = 402;
            tgt.display_name = "Drawbridge";
            tgt.building_type_key = "Bridge";
            tgt.distance_to_trigger = 5;
            construction->linkable_targets.push_back(tgt);

            HaulingRouteSummary route{};
            route.route_id = 1;
            route.name = "Ore Line";
            route.assigned_minecarts = 1;
            construction->hauling_routes.push_back(route);
        }
        f.snapshot.construction = construction;

        // M7 Zones & Burrows
        auto zb = std::make_shared<Phase8ZonesBurrowsSnapshot>();
        zb->generation = 1;
        {
            StockpileDetailEntry sp{};
            sp.building_id = 301;
            sp.display_name = "Stone Pile";
            sp.total_tiles = 9;
            sp.category_mask = kStockpileCatStone;
            zb->stockpiles.push_back(sp);

            CivzoneDetailEntry zone{};
            zone.building_id = 351;
            zone.display_name = "Great Hall";
            zone.zone_type_key = "MeetingHall";
            zone.total_tiles = 25;
            zone.active = true;
            zb->zones.push_back(zone);

            BurrowDetailEntry bur{};
            bur.burrow_id = 81;
            bur.raw_name = "Inner Keep";
            bur.display_name = "Inner Keep";
            bur.total_tiles = 16;
            zb->burrows.push_back(bur);
        }
        f.snapshot.zones_burrows = zb;

        // M8 Stocks / Unit Inspector / Building Inspector
        auto stocks = std::make_shared<Phase8StocksKitchenSnapshot>();
        stocks->generation = 1;
        stocks->total_stock_items = 42;
        {
            StockGroupEntry sg{};
            sg.item_type = 5;
            sg.category_key = "BOULDER";
            sg.item_type_key = "BOULDER";
            sg.raw_name = "granite boulder";
            sg.stack_total = 42;
            sg.item_count = 42;
            stocks->stock_groups.push_back(sg);
        }
        f.snapshot.stocks_kitchen = stocks;

        // M9 Civic & Trade
        auto nobles = std::make_shared<Phase9NoblesSnapshot>();
        nobles->generation = 1;
        nobles->citizen_count = 18;
        f.snapshot.nobles = nobles;
        f.snapshot.trade = std::make_shared<Phase9TradeSnapshot>();
        f.snapshot.diplomacy = std::make_shared<Phase9DiplomacySnapshot>();
        f.snapshot.missions = std::make_shared<Phase9MissionsSnapshot>();
        f.snapshot.justice = std::make_shared<Phase9JusticeSnapshot>();
        f.snapshot.logs_artifacts = std::make_shared<Phase9LogsArtifactsSnapshot>();

        ModConfig config{};
        config.ui_language = UiLanguage::EnUs;
        config.glossary_mode = GlossaryMode::GlossaryLookup;
        config.custom_font_path = testLatinFontPath();

        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config, true); // preserve_ui_language = true
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(3);

        require(f.frontend.localizationStatus().resolved_ui_language == UiLanguage::EnUs,
                "EnUs fixture resolves to English UI");

        // 基础要塞 HUD：验证英文控件存在且零残留中文
        {
            const std::string hud_txt = captureRenderedText(f);
            assertNoChinese(hud_txt, "Fortress HUD base");
            (void)phase3Locate(f, "##ModernUiTopBar", "Settings[F10]");
        }

        // 设置抽屉：打开并断言关键英文标题/语言控件存在且零残留中文
        phase3Click(f, "##ModernUiTopBar", "Settings[F10]");
        f.frame(2);
        {
            const std::string settings_txt = captureRenderedText(f);
            require(settings_txt.find("Chronicle UI Settings") != std::string::npos &&
                    settings_txt.find("UI Language") != std::string::npos &&
                    settings_txt.find("Appearance & Layout") != std::string::npos,
                    "English settings drawer renders English headings");
            assertNoChinese(settings_txt, "Settings Drawer");
        }
        // 关闭设置抽屉（Esc）
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes settings");
        f.frame(2);

        // M2 Labor Matrix (Ctrl+1)
        require(sendKey(f, SDLK_1, true, KMOD_LCTRL) && sendKey(f, SDLK_1, false, KMOD_LCTRL), "Ctrl+1 opens M2");
        f.frame(2);
        {
            const std::string m2_txt = captureRenderedText(f);
            require(m2_txt.find("Work Details") != std::string::npos ||
                    m2_txt.find("Labor") != std::string::npos,
                    "M2 renders English controls");
            assertNoChinese(m2_txt, "M2 Labor Matrix");
        }
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes M2");
        f.frame(2);

        // M3 Work Orders (Ctrl+2)
        require(sendKey(f, SDLK_2, true, KMOD_LCTRL) && sendKey(f, SDLK_2, false, KMOD_LCTRL), "Ctrl+2 opens M3");
        f.frame(2);
        {
            const std::string m3_txt = captureRenderedText(f);
            require(m3_txt.find("Make granite bed") != std::string::npos,
                    "M3 keeps English order titles in EnUs");
            assertNoChinese(m3_txt, "M3 Work Orders");
        }
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes M3");
        f.frame(2);

        // M4 Military (Ctrl+3)
        require(sendKey(f, SDLK_3, true, KMOD_LCTRL) && sendKey(f, SDLK_3, false, KMOD_LCTRL), "Ctrl+3 opens M4");
        f.frame(2);
        {
            const std::string m4_txt = captureRenderedText(f);
            require(m4_txt.find("Iron Guard") != std::string::npos,
                    "M4 renders English military panel");
            assertNoChinese(m4_txt, "M4 Military");
        }
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes M4");
        f.frame(2);

        // M5 Spatial Overlay (Ctrl+4)
        require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL), "Ctrl+4 opens M5");
        f.frame(2);
        {
            const std::string m5_txt = captureRenderedText(f);
            assertNoChinese(m5_txt, "M5 Spatial Overlay");
        }
        require(sendKey(f, SDLK_4, true, KMOD_LCTRL) && sendKey(f, SDLK_4, false, KMOD_LCTRL), "Ctrl+4 closes M5");
        f.frame(2);

        // M6 Construction Dock (Designations / Build / Mechanisms / Hauling)
        require(sendKey(f, SDLK_b, true) && sendKey(f, SDLK_b, false), "B opens M6 Designations");
        f.frame(2);
        {
            const std::string m6d_txt = captureRenderedText(f);
            require(m6d_txt.find("Build & Designate") != std::string::npos &&
                    m6d_txt.find("Mine") != std::string::npos,
                    "M6 Designations renders English labels");
            assertNoChinese(m6d_txt, "M6 Designations");
        }
        require(sendKey(f, SDLK_v, true) && sendKey(f, SDLK_v, false), "V opens M6 Build");
        f.frame(2);
        {
            const std::string m6b_txt = captureRenderedText(f);
            require(m6b_txt.find("Auto Closest Material") != std::string::npos &&
                    m6b_txt.find("Wall") != std::string::npos,
                    "M6 Build renders English labels");
            assertNoChinese(m6b_txt, "M6 Build");
        }
        require(sendKey(f, SDLK_m, true) && sendKey(f, SDLK_m, false), "M opens M6 Mechanisms");
        f.frame(2);
        {
            const std::string m6m_txt = captureRenderedText(f);
            require(m6m_txt.find("Triggers (Levers / Pressure Plates)") != std::string::npos,
                    "M6 Mechanisms renders English labels");
            assertNoChinese(m6m_txt, "M6 Mechanisms");
        }
        phase3Click(f, "##ModernUiConstructionDock", "Hauling Routes");
        f.frame(2);
        {
            const std::string m6h_txt = captureRenderedText(f);
            require(m6h_txt.find("Free Minecarts") != std::string::npos,
                    "M6 Hauling renders English labels");
            assertNoChinese(m6h_txt, "M6 Hauling");
        }
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes M6");
        f.frame(2);

        // M7 Zones & Burrows (Stockpiles / Zones / Burrows)
        for (const SDL_Keycode k : {SDLK_p, SDLK_z, SDLK_u}) {
            require(sendKey(f, k, true) && sendKey(f, k, false), "open M7 tab");
            f.frame(2);
            const std::string m7_txt = captureRenderedText(f);
            require(m7_txt.find("Zones, Stockpiles & Burrows") != std::string::npos,
                    "M7 drawer renders English title");
            assertNoChinese(m7_txt, "M7 Zones & Burrows");
        }
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes M7");
        f.frame(2);

        // M8 Stocks (K)
        require(sendKey(f, SDLK_k, true) && sendKey(f, SDLK_k, false), "K opens M8 Stocks");
        f.frame(2);
        {
            const std::string m8_txt = captureRenderedText(f);
            require(m8_txt.find("granite boulder") != std::string::npos,
                    "M8 Stocks keeps English item names in EnUs");
            assertNoChinese(m8_txt, "M8 Stocks");
        }
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes M8");
        f.frame(2);

        // M9 Civic & Trade Ledgers (all 7 tabs: N/T/Y/G/J/H/L)
        for (const SDL_Keycode k : {SDLK_n, SDLK_t, SDLK_y, SDLK_g, SDLK_j, SDLK_h, SDLK_l}) {
            require(sendKey(f, k, true) && sendKey(f, k, false), "open M9 tab");
            f.frame(2);
            const std::string m9_txt = captureRenderedText(f);
            assertNoChinese(m9_txt, "M9 Civic & Trade Ledgers");
        }
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes M9");
        f.frame(2);

        // 3b. 验证在抽屉关闭时激活 M6 挖掘预览画布，并在 M1 设置抽屉切换语言（English <-> 简体中文 <-> Auto）
        //     立即发出 SaveConfig 并在下一帧同步刷新界面与 M6 预览画布语言
        require(sendKey(f, SDLK_b, true) && sendKey(f, SDLK_b, false), "B opens M6 Designations");
        f.frame(2);
        phase3Click(f, "##M6DesigPane", "Mine");
        f.frame(1);
        // 再次按 B 仅关闭 M6 抽屉而保留激活的 Mine 工具
        require(sendKey(f, SDLK_b, true) && sendKey(f, SDLK_b, false), "B closes M6 drawer keeping Mine active");
        f.frame(2);

        auto measureCanvasFontQuads = [&](const char* canvas_name) -> int {
            ImGuiWindow* w = phase3Window(canvas_name);
            const ImTextureID font_tex = ImGui::GetIO().Fonts->TexID;
            int quads = 0;
            for (int c = 0; c < w->DrawList->CmdBuffer.Size; ++c) {
                const ImDrawCmd& cmd = w->DrawList->CmdBuffer[c];
                if (cmd.GetTexID() == font_tex && cmd.ElemCount >= 6) {
                    quads += static_cast<int>(cmd.ElemCount / 6);
                }
            }
            return quads;
        };

        // 悬停地图格 (5, 5) -> (176, 176)，确认 M6 预览画布在抽屉关闭时以英文渲染徽章
        require(f.motion(176, 176), "hover map tile for M6 preview canvas");
        f.frame(2);
        const int en_m6_quads = measureCanvasFontQuads("##ModernUiBlueprintPreviewCanvas");
        // "Mine 1×1 · Priority 4" 有 18 个非空格字符，远多于中文 "挖矿 1×1 · 优先级 4" (12 字符)
        require(en_m6_quads >= 16, "M6 closed-drawer preview canvas renders English badge text");

        auto clickLangSegment = [&](const char* seg_label) {
            ImGuiWindow* sw = phase3Window("##ModernUiSettingsDrawer");
            const ImGuiID seed = ImHashStr("UiLangSeg", 0, sw->ID);
            f.motion(0, 0);
            GImGui->DebugLocateId = ImHashStr(seg_label, 0, seed);
            GImGui->DebugLocateFrames = 2;
            f.frame();
            if (GImGui->DebugLocateId != 0) {
                throw std::runtime_error(std::string("missing UiLangSeg widget: ") + seg_label);
            }
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            require(dl->VtxBuffer.Size >= 8, "UiLangSeg locator draws rect");
            ImVec2 lo = dl->VtxBuffer[0].pos, hi = lo;
            for (int i = 1; i < 8; ++i) {
                const ImVec2 p = dl->VtxBuffer[i].pos;
                lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y);
                hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y);
            }
            const int px = static_cast<int>((lo.x + hi.x) * 0.5f);
            const int py = static_cast<int>((lo.y + hi.y) * 0.5f);
            f.motion(px, py);
            require(f.button(px, py, true), "UiLangSeg down consumed");
            f.frame();
            require(f.button(px, py, false), "UiLangSeg up consumed");
            f.frame();
        };

        auto findLastSaveConfig = [&]() -> UiCommand {
            for (auto it = f.commands.rbegin(); it != f.commands.rend(); ++it) {
                if (it->type == CommandType::SaveConfig) {
                    return *it;
                }
            }
            throw std::runtime_error("expected CommandType::SaveConfig after switching UI language");
        };

        // 打开 M1 设置抽屉（M6 抽屉全程保持关闭）
        phase3Click(f, "##ModernUiTopBar", "Settings[F10]");
        f.frame(2);

        // English -> 简体中文
        f.commands.clear();
        clickLangSegment("简体中文##seg_1");
        {
            const UiCommand save = findLastSaveConfig();
            require(save.config_payload.ui_language == UiLanguage::ZhCn,
                    "clicking 简体中文 emits SaveConfig with UiLanguage::ZhCn");
            require(f.frontend.localizationStatus().resolved_ui_language == UiLanguage::ZhCn,
                    "resolved UI language switches to ZhCn immediately");
            const std::string zh_txt = captureRenderedText(f);
            require(zh_txt.find("编年史界面设置") != std::string::npos,
                    "settings drawer renders Chinese on the very next frame");
        }

        // 悬停地图格验证闭屉 M6 预览画布已实时切为中文（不再依赖 g_m6_english_ui）
        require(f.motion(176, 176), "hover map tile after switching to ZhCn");
        f.frame(2);
        const int zh_m6_quads = measureCanvasFontQuads("##ModernUiBlueprintPreviewCanvas");
        require(zh_m6_quads != en_m6_quads && zh_m6_quads < en_m6_quads,
                "M6 closed-drawer preview canvas switches to Chinese immediately without reopening drawer");

        // 简体中文 -> English
        f.commands.clear();
        clickLangSegment("English##seg_2");
        {
            const UiCommand save = findLastSaveConfig();
            require(save.config_payload.ui_language == UiLanguage::EnUs,
                    "clicking English emits SaveConfig with UiLanguage::EnUs");
            require(f.frontend.localizationStatus().resolved_ui_language == UiLanguage::EnUs,
                    "resolved UI language switches back to EnUs immediately");
            const std::string en_txt = captureRenderedText(f);
            require(en_txt.find("Chronicle UI Settings") != std::string::npos,
                    "settings drawer renders English on the very next frame");
            assertNoChinese(en_txt, "Settings Drawer after switching back to EnUs");
        }

        require(f.motion(176, 176), "hover map tile after switching back to EnUs");
        f.frame(2);
        require(measureCanvasFontQuads("##ModernUiBlueprintPreviewCanvas") == en_m6_quads,
                "M6 closed-drawer preview canvas switches back to English immediately");

        // English -> Auto
        f.commands.clear();
        clickLangSegment("Auto##seg_0");
        {
            const UiCommand save = findLastSaveConfig();
            require(save.config_payload.ui_language == UiLanguage::Auto,
                    "clicking Auto emits SaveConfig with UiLanguage::Auto");
            const LocalizationStatus st = f.frontend.localizationStatus();
            require(f.frontend.currentConfig().ui_language == UiLanguage::Auto,
                    "currentConfig persists UiLanguage::Auto");
            require(st.resolved_ui_language ==
                    I18nManager::resolveUiLanguage(UiLanguage::Auto, st.dfcn_detected,
                                                   I18nManager::detectSystemPrefersChinese()),
                    "Auto resolves according to DFCN detection and system locale");
        }

        // Auto -> English -> 退出 M6 工具并验证 M7 闭屉预览画布同步语言切换
        f.commands.clear();
        clickLangSegment("English##seg_2");
        require(findLastSaveConfig().config_payload.ui_language == UiLanguage::EnUs,
                "switching Auto -> English emits SaveConfig(EnUs)");
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc closes settings");
        require(sendKey(f, SDLK_ESCAPE, true) && sendKey(f, SDLK_ESCAPE, false), "Esc clears M6 Mine tool");
        f.frame(2);

        require(sendKey(f, SDLK_p, true) && sendKey(f, SDLK_p, false), "P opens M7 Stockpiles");
        f.frame(2);
        phase3Click(f, "##ModernUiZonesBurrowsDrawer", "New Stockpile Brush");
        f.frame(1);
        require(sendKey(f, SDLK_p, true) && sendKey(f, SDLK_p, false), "P closes M7 drawer keeping brush active");
        f.frame(2);

        require(f.motion(176, 176), "hover map tile for M7 preview canvas in EnUs");
        f.frame(2);
        const int en_m7_quads = measureCanvasFontQuads("##ModernUiZonesBurrowsPreviewCanvas");
        // "New Stockpile 1×1 (1 tiles)" (23 non-space chars) vs "新建储藏区 1×1 (1格)" (12 non-space chars)
        require(en_m7_quads >= 20, "M7 closed-drawer preview canvas renders English badge text");

        ModConfig zh_cfg = f.frontend.currentConfig();
        zh_cfg.ui_language = UiLanguage::ZhCn;
        f.frontend.applyConfig(zh_cfg);
        f.frame(2);
        const int zh_m7_quads = measureCanvasFontQuads("##ModernUiZonesBurrowsPreviewCanvas");
        require(zh_m7_quads != en_m7_quads && zh_m7_quads < en_m7_quads,
                "M7 closed-drawer preview canvas switches to Chinese immediately without reopening drawer");

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }

    // 3c. M10 标题页与出发整备页英文 UI 实渲染回归
    {
        constexpr int kW = 1280;
        constexpr int kH = 800;
        Fixture f(kW, kH);
        auto target_texture = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1, 1);
        require(target_texture && SDL_SetRenderTarget(f.renderer, target_texture) == 0,
                "bilingual M10 regression target");

        auto lc = std::make_shared<Phase10LifecycleSnapshot>();
        lc->generation = 1;
        lc->screen = LifecycleScreenKind::Title;
        lc->title.version_text = "v53.17";
        lc->title.can_continue = true;
        lc->title.can_start_world = true;
        lc->title.can_new_world = true;
        lc->title.can_mods = true;
        lc->title.can_settings = true;
        lc->title.saves.push_back(SaveSlotEntry{0, 1, "Anvilhold", "Mountain Realm", "region1-001", 105, 0});

        f.snapshot.world_loaded = false;
        f.snapshot.map_loaded = false;
        f.snapshot.in_dwarfmode_default = false;
        f.snapshot.in_fortress_mode = false;
        f.snapshot.ui_takeover_active = true;
        f.snapshot.takeover_scope = TakeoverScope::SystemLifecycle;
        f.snapshot.lifecycle = lc;

        ModConfig config{};
        config.ui_language = UiLanguage::EnUs;
        config.custom_font_path = testLatinFontPath();

        ImGuiMemFreeFunc free_fn;
        ImGui::GetAllocatorFunctions(&phase3Allocator, &free_fn, &phase3AllocatorData);
        ImGui::SetAllocatorFunctions(phase3Alloc, free_fn, phase3AllocatorData);
        f.init(config, true); // preserve_ui_language = true
        ImGui::SetAllocatorFunctions(phase3Allocator, free_fn, phase3AllocatorData);
        ImGui::SetCurrentContext(phase3Context);
        f.frame(2);

        {
            const std::string title_txt = captureRenderedText(f);
            require(title_txt.find("Continue Playing") != std::string::npos ||
                    title_txt.find("Anvilhold") != std::string::npos,
                    "M10 Title renders English controls and save entry");
            assertNoChinese(title_txt, "M10 Title Screen");
        }

        // 切至 M10 出发整备页（SetupDwarfGame）
        lc->generation = 2;
        lc->screen = LifecycleScreenKind::SetupDwarfGame;
        lc->embark_setup.initial_selection = false;
        lc->embark_setup.preparing_embark = true;
        lc->embark_setup.points_remaining = 850;
        lc->embark_setup.total_skill_picks_left = 10;
        lc->embark_setup.fort_name = "Anvilhold";
        lc->embark_setup.group_name = "The Pickaxes of Dawn";
        lc->embark_setup.available_skills.push_back({0, "MINING", "Mining", 0});
        {
            EmbarkDwarfEntry d{};
            d.index = 0;
            d.first_name = "Urist";
            d.display_name = "Urist McMiner";
            d.skill_picks_left = 5;
            d.skills.push_back({0, 5});
            lc->embark_setup.dwarves.push_back(d);

            EmbarkSupplyEntry sup{};
            sup.category_id = 0;
            sup.item_index = 0;
            sup.item_id = 1;
            sup.category_key = "DiggingImplements";
            sup.raw_name = "copper pick";
            sup.display_name = "copper pick";
            sup.stack_size = 2;
            sup.unit_cost = 24;
            lc->embark_setup.supplies.push_back(sup);

            EmbarkAnimalEntry anim{};
            anim.etl_index = 0;
            anim.race_id = 1;
            anim.caste_id = 0;
            anim.raw_name = "dog";
            anim.display_name = "dog";
            anim.sex_label = "F";
            anim.unit_cost = 15;
            anim.chosen_count = 2;
            lc->embark_setup.animals.push_back(anim);
        }
        f.frame(2);

        {
            const std::string embark_txt = captureRenderedText(f);
            require(embark_txt.find("Embark Preparation") != std::string::npos &&
                    embark_txt.find("Points Left: 850") != std::string::npos,
                    "M10 Embark Preparation renders English controls");
            assertNoChinese(embark_txt, "M10 Embark Preparation (Dwarves)");
            (void)phase3Locate(f, "##M10EmbarkWorkbench", "Dwarves & Skills##M10EmbarkTab0");
            phase3Click(f, "##M10EmbarkWorkbench", "Supplies##M10EmbarkTab1");
            f.frame(2);
            assertNoChinese(captureRenderedText(f), "M10 Embark Preparation (Supplies)");
            phase3Click(f, "##M10EmbarkWorkbench", "Animals##M10EmbarkTab2");
            f.frame(2);
            assertNoChinese(captureRenderedText(f), "M10 Embark Preparation (Animals)");
        }

        SDL_SetRenderTarget(f.renderer, nullptr);
        SDL_DestroyTexture(target_texture);
        ImGui::SetCurrentContext(nullptr);
    }
}

void phaseV1bMultiAtlasAndModernWidgets() {
    // 1. 严格校验枚举总数与向后兼容契约
    require(static_cast<size_t>(IconId::Count) == 56u, "IconId::Count must stay strictly 56");
    require(static_cast<size_t>(BuildingSpriteId::Count) == 120u, "BuildingSpriteId::Count must be 120");
    require(static_cast<size_t>(PortraitSpriteId::Count) == 32u, "PortraitSpriteId::Count must be 32");
    require(static_cast<size_t>(ItemZoneSpriteId::Count) == 96u, "ItemZoneSpriteId::Count must be 96");

    // 2. 校验全部领域映射辅助函数（挖掘 25 / 蓝图全量 + 自定义车间熔炉 / 肖像 / 库存 / 活动区 23 / 装备槽位 10）
    {
        require(buildingSpriteForDesignation(DesignationTool::None) == BuildingSpriteId::Count,
                "DesignationTool::None maps to BuildingSpriteId::Count");
        std::array<bool, static_cast<size_t>(BuildingSpriteId::Count)> seen_desig{};
        for (int t = 1; t <= 25; ++t) {
            const BuildingSpriteId sid = buildingSpriteForDesignation(static_cast<DesignationTool>(t));
            require(sid != BuildingSpriteId::Count, "every DesignationTool maps to a valid BuildingSpriteId");
            const size_t idx = static_cast<size_t>(sid);
            require(!seen_desig[idx], "all 25 DesignationTool entries map to distinct BuildingSpriteIds");
            seen_desig[idx] = true;
        }

        require(buildingSpriteForBlueprint(BlueprintKind::None, 0) == BuildingSpriteId::Count,
                "BlueprintKind::None maps to BuildingSpriteId::Count");
        require(buildingSpriteForBlueprint(BlueprintKind::Construction, 1) == BuildingSpriteId::ConsWall &&
                buildingSpriteForBlueprint(BlueprintKind::Construction, 0) == BuildingSpriteId::ConsFortification &&
                buildingSpriteForBlueprint(BlueprintKind::Construction, 31) == BuildingSpriteId::ConsTrackRampEW,
                "Construction subtypes map to exact BuildingSpriteIds");
        require(buildingSpriteForBlueprint(BlueprintKind::Workshop, 0) == BuildingSpriteId::WsCarpenter &&
                buildingSpriteForBlueprint(BlueprintKind::Workshop, 22) == BuildingSpriteId::WsMillstone &&
                buildingSpriteForBlueprint(BlueprintKind::Workshop, 23) == BuildingSpriteId::WsCraftsdwarf &&
                buildingSpriteForBlueprint(BlueprintKind::Workshop, 999) == BuildingSpriteId::WsCraftsdwarf,
                "Workshop subtypes and custom workshops map accurately");
        require(buildingSpriteForBlueprint(BlueprintKind::Furnace, 0) == BuildingSpriteId::FurWood &&
                buildingSpriteForBlueprint(BlueprintKind::Furnace, 6) == BuildingSpriteId::FurMagmaKiln &&
                buildingSpriteForBlueprint(BlueprintKind::Furnace, 7) == BuildingSpriteId::FurSmelter &&
                buildingSpriteForBlueprint(BlueprintKind::Furnace, 999) == BuildingSpriteId::FurSmelter,
                "Furnace subtypes and custom furnaces map accurately");
        require(buildingSpriteForBlueprint(BlueprintKind::Furniture, 1) == BuildingSpriteId::FurnBed &&
                buildingSpriteForBlueprint(BlueprintKind::Furniture, 6) == BuildingSpriteId::FurnTradeDepot &&
                buildingSpriteForBlueprint(BlueprintKind::Furniture, 8) == BuildingSpriteId::DoorDoor &&
                buildingSpriteForBlueprint(BlueprintKind::Furniture, 17) == BuildingSpriteId::DoorGemWindow,
                "Furniture and door subtypes map accurately");
        require(buildingSpriteForBlueprint(BlueprintKind::FarmPlot, 4) == BuildingSpriteId::FarmPlot &&
                buildingSpriteForBlueprint(BlueprintKind::RoadDirt, 20) == BuildingSpriteId::RoadDirt &&
                buildingSpriteForBlueprint(BlueprintKind::RoadPaved, 21) == BuildingSpriteId::RoadPaved &&
                buildingSpriteForBlueprint(BlueprintKind::Bridge, 19) == BuildingSpriteId::Bridge,
                "Farm, road, and bridge blueprints map accurately");
        require(buildingSpriteForBlueprint(BlueprintKind::Trap, 0) == BuildingSpriteId::TrapLever &&
                buildingSpriteForBlueprint(BlueprintKind::Trap, 5) == BuildingSpriteId::TrapTrackStop &&
                buildingSpriteForBlueprint(BlueprintKind::SiegeEngine, 0) == BuildingSpriteId::SiegeCatapult &&
                buildingSpriteForBlueprint(BlueprintKind::SiegeEngine, 2) == BuildingSpriteId::SiegeBoltThrower &&
                buildingSpriteForBlueprint(BlueprintKind::Mechanical, 40) == BuildingSpriteId::MechGear &&
                buildingSpriteForBlueprint(BlueprintKind::Mechanical, 50) == BuildingSpriteId::MechRollers,
                "Trap, siege engine, and mechanical blueprints map accurately");

        require(portraitForUnit("Dwarf", "Miner", 1, false, 45) == PortraitSpriteId::DwarfMinerM &&
                portraitForUnit("Dwarf", "Miner", 0, false, 45) == PortraitSpriteId::DwarfMinerF &&
                portraitForUnit("Dwarf", "Mayor", 0, false, 60) == PortraitSpriteId::DwarfNobleF &&
                portraitForUnit("Dwarf", "Marksdwarf", 1, false, 30) == PortraitSpriteId::DwarfMarksmanM &&
                portraitForUnit("Dwarf", "Axedwarf", 0, false, 30) == PortraitSpriteId::DwarfSoldierMeleeF &&
                portraitForUnit("Dwarf", "Chief Medical Dwarf", 1, false, 50) == PortraitSpriteId::DwarfDoctorScholarM &&
                portraitForUnit("Dwarf", "Child", 1, false, 7) == PortraitSpriteId::DwarfChild &&
                portraitForUnit("Dwarf", "Baby", 0, false, 0) == PortraitSpriteId::DwarfBaby &&
                portraitForUnit("Human", "Poet", 1, false, 28) == PortraitSpriteId::VisitorHuman &&
                portraitForUnit("Elf", "Merchant", 0, false, 120) == PortraitSpriteId::VisitorElf &&
                portraitForUnit("Goblin", "Spearman", 1, false, 40) == PortraitSpriteId::HostileGoblin &&
                portraitForUnit("Forgotten Beast", "", -1, false, 200) == PortraitSpriteId::HostileBeast &&
                portraitForUnit("War Dog", "", 1, true, 4) == PortraitSpriteId::AnimalDog &&
                portraitForUnit("Cat", "", 0, true, 3) == PortraitSpriteId::AnimalCat &&
                portraitForUnit("Alpaca", "", 0, true, 5) == PortraitSpriteId::AnimalLivestock &&
                portraitForUnit("Dwarf", "Wood Burner", 1, false, 40) == PortraitSpriteId::DwarfSmithM &&
                portraitForUnit("Dwarf", "Wood Burner", 0, false, 40) == PortraitSpriteId::DwarfSmithF &&
                portraitForUnit("Dwarf", "Carpenter", 1, false, 40) == PortraitSpriteId::DwarfCarpenterM &&
                portraitForUnit("BIRD_CASSOWARY", "", 0, true, 3) == PortraitSpriteId::AnimalFowlWild &&
                portraitForUnit("SOW", "", 0, true, 3) == PortraitSpriteId::AnimalLivestock &&
                portraitForUnit("Cave Crocodile", "", 1, true, 8) == PortraitSpriteId::AnimalFowlWild,
                "portraitForUnit covers dwarf genders/roles, children, visitors, hostiles, and animals");

        require(itemZoneSpriteForStockCategory("BAR") == ItemZoneSpriteId::ItemBar &&
                itemZoneSpriteForStockCategory("BOULDER") == ItemZoneSpriteId::ItemBoulder &&
                itemZoneSpriteForStockCategory("BLOCKS") == ItemZoneSpriteId::ItemBlocks &&
                itemZoneSpriteForStockCategory("WOOD") == ItemZoneSpriteId::ItemWood &&
                itemZoneSpriteForStockCategory("FOOD") == ItemZoneSpriteId::ItemFoodMeal &&
                itemZoneSpriteForStockCategory("DRINK") == ItemZoneSpriteId::ItemDrinkBarrel &&
                itemZoneSpriteForStockCategory("SEEDS") == ItemZoneSpriteId::ItemSeeds &&
                itemZoneSpriteForStockCategory("PLANT") == ItemZoneSpriteId::ItemPlant &&
                itemZoneSpriteForStockCategory("WEAPON") == ItemZoneSpriteId::ItemWeapon &&
                itemZoneSpriteForStockCategory("ARMOR") == ItemZoneSpriteId::ItemArmor &&
                itemZoneSpriteForStockCategory("FURNITURE") == ItemZoneSpriteId::ItemFurniture &&
                itemZoneSpriteForStockCategory("GEM") == ItemZoneSpriteId::ItemGem &&
                itemZoneSpriteForStockCategory("CONTAINER") == ItemZoneSpriteId::ItemContainer &&
                itemZoneSpriteForStockCategory("soap") == ItemZoneSpriteId::ItemSoap &&
                itemZoneSpriteForStockCategory("OTHER") == ItemZoneSpriteId::ItemCrafts,
                "itemZoneSpriteForStockCategory maps standard and lowercase keys");

        std::array<bool, static_cast<size_t>(ItemZoneSpriteId::Count)> seen_zones{};
        for (int z = 0; z <= 22; ++z) {
            const ItemZoneSpriteId zid = itemZoneSpriteForCivzone(static_cast<CivzoneKind>(z));
            require(zid != ItemZoneSpriteId::Count, "every CivzoneKind maps to valid ItemZoneSpriteId");
            const size_t idx = static_cast<size_t>(zid);
            require(!seen_zones[idx], "all 23 CivzoneKind values map to distinct ItemZoneSpriteIds");
            seen_zones[idx] = true;
        }

        std::array<bool, static_cast<size_t>(ItemZoneSpriteId::Count)> seen_slots{};
        for (size_t s = 0; s < kEquipSlotCount; ++s) {
            const ItemZoneSpriteId sid = itemZoneSpriteForEquipSlot(s);
            require(sid != ItemZoneSpriteId::Count, "every equip slot 0..9 maps to valid ItemZoneSpriteId");
            const size_t idx = static_cast<size_t>(sid);
            require(!seen_slots[idx], "all 10 equip slots map to distinct ItemZoneSpriteIds");
            seen_slots[idx] = true;
        }
        require(itemZoneSpriteForEquipSlot(kEquipSlotCount) == ItemZoneSpriteId::Count,
                "out-of-range equip slot maps to ItemZoneSpriteId::Count");
    }

    // 3. 多图集真实 PNG+JSON 加载、3 级 Mip 切换、缺格回退与无图集优雅退化实证
    struct TempAssetDir {
        std::filesystem::path root;
        TempAssetDir() {
            const auto unique = "modern-ui-v1b-atlas-" + std::to_string(
#if defined(_WIN32)
                GetCurrentProcessId()
#else
                getpid()
#endif
            );
            root = std::filesystem::temp_directory_path() / unique;
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
            std::filesystem::create_directories(root / "data" / "chronicle-ui" / "assets", ec);
            require(!ec, "create temporary atlas asset directory");
        }
        ~TempAssetDir() {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }
    };

    auto writeTestAtlas = [](const std::filesystem::path& assets_dir,
                             const std::string& base_name,
                             const std::vector<std::string>& keys) {
        constexpr unsigned kW = 256;
        constexpr unsigned kH = 256;
        std::vector<unsigned char> rgba(static_cast<size_t>(kW) * static_cast<size_t>(kH) * 4u, 255u);
        for (unsigned y = 0; y < kH; ++y) {
            for (unsigned x = 0; x < kW; ++x) {
                const size_t off = (static_cast<size_t>(y) * kW + x) * 4u;
                rgba[off + 0u] = static_cast<unsigned char>((x * 3u) & 0xFFu);
                rgba[off + 1u] = static_cast<unsigned char>((y * 3u) & 0xFFu);
                rgba[off + 2u] = 0x90u;
                rgba[off + 3u] = 0xFFu;
            }
        }
        const auto png_path = assets_dir / (base_name + ".png");
        require(lodepng::encode(png_path.string(), rgba, kW, kH) == 0, "encode temp test atlas PNG");

        const auto json_path = assets_dir / (base_name + ".json");
        std::ofstream out(json_path, std::ios::trunc);
        require(out.is_open(), "create temp test atlas JSON");
        out << "{\n  \"width\": 256,\n  \"height\": 256,\n  \"cell_size\": 64,\n  \"icons\": {\n";
        for (size_t i = 0; i < keys.size(); ++i) {
            const int col = static_cast<int>(i % 4u);
            const int row = static_cast<int>(i / 4u);
            out << "    \"" << keys[i] << "\": { \"col\": " << col << ", \"row\": " << row << " }";
            if (i + 1 < keys.size()) {
                out << ",";
            }
            out << "\n";
        }
        out << "  }\n}\n";
    };

    {
        Fixture f(1024, 768);
        ImGuiContext* prev_ctx = ImGui::GetCurrentContext();
        ImGuiContext* ctx = ImGui::CreateContext();
        ImGui::SetCurrentContext(ctx);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1024.0f, 768.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.Fonts->AddFontDefault();
        io.Fonts->Build();

        // 3a. 无图集实例绘制全部 3 套新精灵时优雅退化为清晰矢量，不崩溃、不空白、无纹理 Quad
        {
            IconAtlas empty_atlas;
            require(!empty_atlas.hasAtlas() && !empty_atlas.hasBuildingsAtlas() &&
                    !empty_atlas.hasPortraitsAtlas() && !empty_atlas.hasItemsZonesAtlas(),
                    "uninitialized IconAtlas reports all optional atlases unloaded");

            ImGui::NewFrame();
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const int vtx_before = dl->VtxBuffer.Size;
            empty_atlas.drawBuildingIcon(dl, BuildingSpriteId::DesigMine, ImVec2(0, 0), ImVec2(32, 32));
            empty_atlas.drawBuildingIcon(dl, BuildingSpriteId::WsMetalsmith, ImVec2(36, 0), ImVec2(68, 32));
            empty_atlas.drawBuildingIcon(dl, BuildingSpriteId::MechGear, ImVec2(72, 0), ImVec2(104, 32));
            empty_atlas.drawPortrait(dl, PortraitSpriteId::DwarfMinerM, ImVec2(0, 40), ImVec2(48, 88));
            empty_atlas.drawPortrait(dl, PortraitSpriteId::AnimalDog, ImVec2(52, 40), ImVec2(100, 88));
            empty_atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::ItemBar, ImVec2(0, 96), ImVec2(32, 128));
            empty_atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::SlotWeapon, ImVec2(36, 96), ImVec2(68, 128));
            empty_atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::ZoneHospital, ImVec2(72, 96), ImVec2(104, 128));
            empty_atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::NobleMayor, ImVec2(108, 96), ImVec2(140, 128));
            require(dl->VtxBuffer.Size > vtx_before + 40,
                    "fallback vector rendering emits geometry for all 3 new sprite families");
            for (int i = 0; i < dl->CmdBuffer.Size; ++i) {
                require(dl->CmdBuffer[i].GetTexID() == 0,
                        "fallback vector drawing emits untextured primitives");
            }
            ImGui::EndFrame();
        }

        // 3b. 通过 game_root 加载临时构建的 3 套真实扩展图集并校验 3 级 Mip 切换 + 缺格回退
        TempAssetDir tmp_dir;
        const auto assets_dir = tmp_dir.root / "data" / "chronicle-ui" / "assets";
        writeTestAtlas(assets_dir, "buildings_atlas", {"desig_mine", "ws_carpenter", "fur_smelter", "mech_gear"});
        writeTestAtlas(assets_dir, "portraits_atlas", {"dwarf_miner_m", "dwarf_noble_f", "animal_dog"});
        writeTestAtlas(assets_dir, "items_zones_atlas", {"item_bar", "slot_weapon", "zone_hospital", "noble_mayor"});

        IconAtlas atlas;
        require(atlas.init(f.renderer, tmp_dir.root.string(), ""),
                "IconAtlas loads ui_atlas + all 3 optional temp atlases cleanly");
        require(atlas.hasAtlas() && atlas.hasIconMips(), "ui_atlas + mips stay intact");
        require(atlas.hasBuildingsAtlas() && atlas.hasBuildingsMips(),
                "buildings_atlas loaded with 3-level mips");
        require(atlas.hasPortraitsAtlas() && atlas.hasPortraitsMips(),
                "portraits_atlas loaded with 3-level mips");
        require(atlas.hasItemsZonesAtlas() && atlas.hasItemsZonesMips(),
                "items_zones_atlas loaded with 3-level mips");

        auto collectDistinctTextures = [](ImDrawList* dl) {
            std::vector<ImTextureID> tids;
            for (int i = 0; i < dl->CmdBuffer.Size; ++i) {
                const ImDrawCmd& cmd = dl->CmdBuffer[i];
                if (cmd.ElemCount > 0 && cmd.GetTexID() != 0 &&
                    std::find(tids.begin(), tids.end(), cmd.GetTexID()) == tids.end()) {
                    tids.push_back(cmd.GetTexID());
                }
            }
            return tids;
        };

        // 分别在 16px / 32px / 56px 尺寸下校验 3 套扩展图集各自切换出 3 张独立 Mip 纹理
        for (int kind = 0; kind < 3; ++kind) {
            ImGui::NewFrame();
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            if (kind == 0) {
                atlas.drawBuildingIcon(dl, BuildingSpriteId::DesigMine, ImVec2(0, 0), ImVec2(16, 16));
                atlas.drawBuildingIcon(dl, BuildingSpriteId::DesigMine, ImVec2(24, 0), ImVec2(56, 32));
                atlas.drawBuildingIcon(dl, BuildingSpriteId::DesigMine, ImVec2(64, 0), ImVec2(120, 56));
            } else if (kind == 1) {
                atlas.drawPortrait(dl, PortraitSpriteId::DwarfMinerM, ImVec2(0, 0), ImVec2(16, 16));
                atlas.drawPortrait(dl, PortraitSpriteId::DwarfMinerM, ImVec2(24, 0), ImVec2(56, 32));
                atlas.drawPortrait(dl, PortraitSpriteId::DwarfMinerM, ImVec2(64, 0), ImVec2(120, 56));
            } else {
                atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::ItemBar, ImVec2(0, 0), ImVec2(16, 16));
                atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::ItemBar, ImVec2(24, 0), ImVec2(56, 32));
                atlas.drawItemZoneIcon(dl, ItemZoneSpriteId::ItemBar, ImVec2(64, 0), ImVec2(120, 56));
            }
            require(collectDistinctTextures(dl).size() == 3u,
                    "each optional atlas selects 3 distinct 1x/0.5x/0.25x mip textures by draw size");
            ImGui::EndFrame();
        }

        // 已加载图集中缺失的槽位仍应回退到清晰矢量，不发纹理 Quad 且不空白
        {
            ImGui::NewFrame();
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const int vtx_before = dl->VtxBuffer.Size;
            atlas.drawBuildingIcon(dl, BuildingSpriteId::MechRollers, ImVec2(0, 0), ImVec2(32, 32));
            require(dl->VtxBuffer.Size > vtx_before, "missing slot in loaded atlas falls back to vector glyph");
            require(collectDistinctTextures(dl).empty(), "missing slot fallback emits no textured quad");
            ImGui::EndFrame();
        }

        // 3c. 彩色图集 Mip 透明边缘邻色扩散（不泛白）与严格单格不跨格渗色实证
        {
            TempAssetDir color_mip_dir;
            const auto color_assets = color_mip_dir.root / "data" / "chronicle-ui" / "assets";
            constexpr unsigned kW = 256;
            constexpr unsigned kH = 256;
            std::vector<unsigned char> rgba(static_cast<size_t>(kW) * static_cast<size_t>(kH) * 4u, 0u);
            // cell (0,0) = [0..63, 0..63]：中心深蓝色块 [16..47, 16..47] + 右边界色块 [60..63, 24..39]
            // cell (1,0) = [64..127, 0..63]：全透明，用于验证绝不跨格渗色
            for (unsigned y = 16; y < 48; ++y) {
                for (unsigned x = 16; x < 48; ++x) {
                    const size_t off = (static_cast<size_t>(y) * kW + x) * 4u;
                    rgba[off + 0u] = 20u;
                    rgba[off + 1u] = 40u;
                    rgba[off + 2u] = 180u;
                    rgba[off + 3u] = 255u;
                }
            }
            for (unsigned y = 24; y < 40; ++y) {
                for (unsigned x = 60; x < 64; ++x) {
                    const size_t off = (static_cast<size_t>(y) * kW + x) * 4u;
                    rgba[off + 0u] = 20u;
                    rgba[off + 1u] = 40u;
                    rgba[off + 2u] = 180u;
                    rgba[off + 3u] = 255u;
                }
            }
            require(lodepng::encode((color_assets / "buildings_atlas.png").string(), rgba, kW, kH) == 0,
                    "encode color mip bleed test atlas PNG");
            {
                std::ofstream out(color_assets / "buildings_atlas.json", std::ios::trunc);
                require(out.is_open(), "create color mip bleed test atlas JSON");
                out << "{\n  \"width\": 256,\n  \"height\": 256,\n  \"cell_size\": 64,\n"
                    << "  \"icons\": {\n"
                    << "    \"desig_mine\": { \"col\": 0, \"row\": 0 },\n"
                    << "    \"ws_carpenter\": { \"col\": 1, \"row\": 0 }\n"
                    << "  }\n}\n";
            }

            IconAtlas color_atlas;
            require(color_atlas.init(f.renderer, color_mip_dir.root.string(), ""),
                    "load color mip bleed test atlas");
            require(color_atlas.hasBuildingsAtlas() && color_atlas.hasBuildingsMips(),
                    "color mip bleed test atlas generates 0.5x and 0.25x mips");

            ImGui::NewFrame();
            ImDrawList* dl = ImGui::GetForegroundDrawList();
            color_atlas.drawBuildingIcon(dl, BuildingSpriteId::DesigMine, ImVec2(0, 0), ImVec2(32, 32));
            const auto half_tids = collectDistinctTextures(dl);
            require(half_tids.size() == 1u, "32px draw selects single 0.5x mip texture");
            SDL_Texture* mip_half = reinterpret_cast<SDL_Texture*>(static_cast<uintptr_t>(half_tids[0]));
            ImGui::EndFrame();

            ImGui::NewFrame();
            dl = ImGui::GetForegroundDrawList();
            color_atlas.drawBuildingIcon(dl, BuildingSpriteId::DesigMine, ImVec2(0, 0), ImVec2(16, 16));
            const auto quarter_tids = collectDistinctTextures(dl);
            require(quarter_tids.size() == 1u, "16px draw selects single 0.25x mip texture");
            SDL_Texture* mip_quarter = reinterpret_cast<SDL_Texture*>(static_cast<uintptr_t>(quarter_tids[0]));
            ImGui::EndFrame();

            auto readTexturePixels = [&](SDL_Texture* tex, int expected_w, int expected_h) {
                int tw = 0, th = 0;
                require(SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th) == 0 &&
                        tw == expected_w && th == expected_h,
                        "query color mip texture dimensions");
                SDL_Texture* target = SDL_CreateTexture(f.renderer, SDL_PIXELFORMAT_ABGR8888,
                                                        SDL_TEXTUREACCESS_TARGET, tw, th);
                require(target != nullptr, "create readback render target");
                SDL_BlendMode old_blend = SDL_BLENDMODE_BLEND;
                SDL_GetTextureBlendMode(tex, &old_blend);
                SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
                SDL_Texture* prev_target = SDL_GetRenderTarget(f.renderer);
                require(SDL_SetRenderTarget(f.renderer, target) == 0, "bind readback target");
                require(SDL_RenderCopy(f.renderer, tex, nullptr, nullptr) == 0, "copy mip texture for readback");
                std::vector<unsigned char> pixels(static_cast<size_t>(tw) * static_cast<size_t>(th) * 4u, 0u);
                require(SDL_RenderReadPixels(f.renderer, nullptr, SDL_PIXELFORMAT_ABGR8888,
                                             pixels.data(), tw * 4) == 0,
                        "read back mip texture pixels");
                SDL_SetRenderTarget(f.renderer, prev_target);
                SDL_SetTextureBlendMode(tex, old_blend);
                SDL_DestroyTexture(target);
                return pixels;
            };

            const auto half_px = readTexturePixels(mip_half, 128, 128);
            auto pxAt = [](const std::vector<unsigned char>& buf, int stride_w, int x, int y) {
                const size_t o = (static_cast<size_t>(y) * static_cast<size_t>(stride_w) +
                                  static_cast<size_t>(x)) * 4u;
                return std::array<unsigned char, 4>{buf[o + 0u], buf[o + 1u], buf[o + 2u], buf[o + 3u]};
            };
            // 0.5x Mip：色块在 [8..23, 8..23]，相邻 1px/2px 透明像素应保持邻色 (20,40,180,0) 而非纯白
            const auto half_adj1 = pxAt(half_px, 128, 7, 15);
            const auto half_adj2 = pxAt(half_px, 128, 6, 15);
            require(half_adj1[0] == 20u && half_adj1[1] == 40u && half_adj1[2] == 180u && half_adj1[3] == 0u,
                    "0.5x color mip bleeds neighbor RGB into adjacent alpha==0 pixel instead of white");
            require(half_adj2[0] == 20u && half_adj2[1] == 40u && half_adj2[2] == 180u && half_adj2[3] == 0u,
                    "0.5x color mip 2nd-pass bleed preserves neighbor RGB with alpha==0");
            // 跨格隔离：cell (0,0) 右缘有色块 [30..31, 12..19]，相邻 cell (1,0) 的 (32,15) 绝不可渗色
            const auto next_cell_px = pxAt(half_px, 128, 32, 15);
            require(next_cell_px[0] == 0u && next_cell_px[1] == 0u &&
                    next_cell_px[2] == 0u && next_cell_px[3] == 0u,
                    "0.5x color mip bleed stays strictly within single cell without cross-cell leak");

            // 0.25x Mip：色块在 [4..11, 4..11]，相邻透明像素 (3,7) 保持邻色 (20,40,180,0)
            const auto quarter_px = readTexturePixels(mip_quarter, 64, 64);
            const auto quarter_adj = pxAt(quarter_px, 64, 3, 7);
            require(quarter_adj[0] == 20u && quarter_adj[1] == 40u &&
                    quarter_adj[2] == 180u && quarter_adj[3] == 0u,
                    "0.25x color mip bleeds neighbor RGB into adjacent alpha==0 pixel instead of white");
            color_atlas.shutdown(true);
        }

        // 4. 校验 6 大高阶现代视觉积木渲染与交互
        FontManager fonts;
        const ThemePalette pal = applyTheme(ThemeId::AgedParchment, 1.0f);

        auto runWidgetFrame = [&](ImVec2 mouse_pos, bool mouse_down, auto&& body_fn) {
            io.MousePos = mouse_pos;
            io.MouseDown[0] = mouse_down;
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(20.0f, 20.0f));
            ImGui::SetNextWindowSize(ImVec2(760.0f, 680.0f));
            require(ImGui::Begin("##V1bWidgetHarness", nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings),
                    "begin widget harness window");
            body_fn();
            ImGui::End();
            ImGui::Render();
        };

        // 4a. drawEntityHeroHeader 布局与裁剪校验
        EntityHeroLayout hero_layout{};
        runWidgetFrame(ImVec2(0, 0), false, [&]() {
            EntityHeroSpec hero{};
            hero.title = "Urist McMiner — Legendary Stoneworker With A Very Long Title";
            hero.subtitle = "Fortress Miner · Age 45";
            hero.portrait = PortraitSpriteId::DwarfMinerM;
            hero.status_ring_col = pal.col_healthy;
            hero.badges[0] = {"Happy", pal.col_healthy};
            hero.badges[1] = {"Miner", pal.col_brass_rim};
            hero.badges[2] = {"On Duty", pal.col_info};
            hero.badge_count = 5; // 验证内部钳位至 3 不越界
            hero_layout = drawEntityHeroHeader(hero, atlas, fonts, pal, 1.0f, 620.0f);
        });
        require(hero_layout.card_max.x - hero_layout.card_min.x >= 619.0f &&
                hero_layout.card_max.y > hero_layout.card_min.y + 50.0f &&
                hero_layout.action_min.x > hero_layout.card_min.x + 120.0f &&
                hero_layout.action_max.x <= hero_layout.card_max.x &&
                hero_layout.action_max.y <= hero_layout.card_max.y,
                "drawEntityHeroHeader returns valid card and right-side action bounds");

        // 4a-narrow. 窄卡下 action_rect 不得反转，且长徽章不得覆压右侧操作区
        EntityHeroLayout narrow_hero{};
        bool badge_overflowed_action = false;
        runWidgetFrame(ImVec2(0, 0), false, [&]() {
            EntityHeroSpec tiny{};
            tiny.title = "Narrow Dwarf";
            tiny.portrait = PortraitSpriteId::DwarfMinerM;
            narrow_hero = drawEntityHeroHeader(tiny, atlas, fonts, pal, 1.0f, 84.0f);

            EntityHeroSpec crowded{};
            crowded.title = "Crowded Badges";
            crowded.portrait = PortraitSpriteId::DwarfMinerM;
            crowded.action_area_width = 120.0f;
            crowded.badges[0] = {"VeryLongStatusBadgeAlpha", pal.col_healthy};
            crowded.badges[1] = {"VeryLongStatusBadgeBeta", pal.col_warning};
            crowded.badges[2] = {"VeryLongStatusBadgeGamma", pal.col_crisis};
            crowded.badge_count = 3;
            ImDrawList* wdl = ImGui::GetWindowDrawList();
            const int vtx_start = wdl->VtxBuffer.Size;
            const EntityHeroLayout crowded_layout = drawEntityHeroHeader(crowded, atlas, fonts, pal, 1.0f, 340.0f);
            for (int i = vtx_start; i < wdl->VtxBuffer.Size; ++i) {
                const auto& v = wdl->VtxBuffer[i];
                if ((v.col == pal.col_warning || v.col == pal.col_crisis) &&
                    v.pos.x > crowded_layout.action_min.x - 1.0f) {
                    badge_overflowed_action = true;
                }
            }
        });
        require(narrow_hero.action_max.x >= narrow_hero.action_min.x &&
                narrow_hero.action_max.y >= narrow_hero.action_min.y,
                "drawEntityHeroHeader never returns an inverted action rect on narrow cards");
        require(!badge_overflowed_action,
                "drawEntityHeroHeader stops drawing badges before overlapping the right action area");

        // 4b. visualCardTile 渲染、激活态 2px 朱砂红框与点击校验
        ImVec2 card_center(0, 0);
        bool card_clicked = false;
        bool active_card_has_vermilion_rim = false;
        auto drawCards = [&]() {
            VisualCardSpec c1{};
            c1.label = "Carpenter's Workshop";
            c1.corner_badge = "3x3";
            c1.building_sprite = BuildingSpriteId::WsCarpenter;
            c1.active = true;
            c1.has_status_dot = true;
            c1.status_dot_col = pal.col_healthy;
            if (visualCardTile("##V1bCard1", c1, atlas, fonts, pal, 1.0f)) {
                card_clicked = true;
            }
            const ImVec2 r0 = ImGui::GetItemRectMin();
            const ImVec2 r1 = ImGui::GetItemRectMax();
            card_center = ImVec2((r0.x + r1.x) * 0.5f, (r0.y + r1.y) * 0.5f);
            ImDrawList* wdl = ImGui::GetWindowDrawList();
            for (int i = 0; i < wdl->VtxBuffer.Size; ++i) {
                const auto& v = wdl->VtxBuffer[i];
                if (v.col == pal.col_accent_primary &&
                    v.pos.x >= r0.x - 3.0f && v.pos.x <= r1.x + 3.0f &&
                    v.pos.y >= r0.y - 3.0f && v.pos.y <= r1.y + 3.0f) {
                    active_card_has_vermilion_rim = true;
                    break;
                }
            }
            ImGui::SameLine();
            VisualCardSpec c2{};
            c2.label = "Hospital";
            c2.item_zone_sprite = ItemZoneSpriteId::ZoneHospital;
            (void)visualCardTile("##V1bCard2", c2, atlas, fonts, pal, 1.0f);
            ImGui::SameLine();
            VisualCardSpec c3{};
            c3.label = "Dig";
            c3.icon = IconId::Dig;
            (void)visualCardTile("##V1bCard3", c3, atlas, fonts, pal, 1.0f);
        };
        runWidgetFrame(ImVec2(0, 0), false, drawCards);
        require(active_card_has_vermilion_rim, "active visualCardTile renders vermilion accent border");
        runWidgetFrame(card_center, true, drawCards);
        runWidgetFrame(card_center, false, drawCards);
        require(card_clicked, "clicking visualCardTile returns true");

        // 4c. paperDollSlot 40x40 尺寸、7 档品质色框、空槽/磨损与点击校验
        ImVec2 slot_center(0, 0);
        ImVec2 slot_size_measured(0, 0);
        bool slot_clicked = false;
        auto drawSlots = [&]() {
            for (int q = 0; q <= 6; ++q) {
                if (q > 0) ImGui::SameLine();
                char sid[32];
                std::snprintf(sid, sizeof(sid), "##V1bDoll%d", q);
                PaperDollSlotSpec sp{};
                sp.slot_silhouette = ItemZoneSpriteId::SlotWeapon;
                sp.item_icon = ItemZoneSpriteId::ItemBar;
                sp.equipped = (q > 0);
                sp.selected = (q == 6);
                sp.quality = q;
                sp.wear = q % 4;
                const bool hit = paperDollSlot(sid, sp, atlas, fonts, pal, 1.0f);
                if (q == 0) {
                    const ImVec2 r0 = ImGui::GetItemRectMin();
                    const ImVec2 r1 = ImGui::GetItemRectMax();
                    slot_size_measured = ImVec2(r1.x - r0.x, r1.y - r0.y);
                    slot_center = ImVec2((r0.x + r1.x) * 0.5f, (r0.y + r1.y) * 0.5f);
                    if (hit) slot_clicked = true;
                }
            }
        };
        runWidgetFrame(ImVec2(0, 0), false, drawSlots);
        require(std::fabs(slot_size_measured.x - 40.0f) < 0.5f &&
                std::fabs(slot_size_measured.y - 40.0f) < 0.5f,
                "paperDollSlot uses exact 40x40*scale dimensions");
        runWidgetFrame(slot_center, true, drawSlots);
        runWidgetFrame(slot_center, false, drawSlots);
        require(slot_clicked, "clicking paperDollSlot returns true");

        // 4d. drawBodySilhouetteDiagram 6 分区悬停高亮、点击选中与再次点击取消选中校验
        std::array<BodyRegionSeverity, static_cast<size_t>(BodyRegion::Count)> body_sev = {
            BodyRegionSeverity::Healthy,
            BodyRegionSeverity::Treated,
            BodyRegionSeverity::Wounded,
            BodyRegionSeverity::Critical,
            BodyRegionSeverity::Healthy,
            BodyRegionSeverity::Wounded,
        };
        BodyRegion body_sel = BodyRegion::Count;
        BodyRegion body_hov = BodyRegion::Count;
        ImVec2 body_origin(0, 0);
        bool body_changed = false;
        auto drawBody = [&]() {
            body_origin = ImGui::GetCursorScreenPos();
            body_changed = drawBodySilhouetteDiagram("V1bBody", body_sev, &body_sel, pal, 1.0f,
                                                     ImVec2(120.0f, 140.0f), &body_hov);
        };
        runWidgetFrame(ImVec2(0, 0), false, drawBody);
        const ImVec2 head_pt(body_origin.x + 120.0f * 0.50f, body_origin.y + 140.0f * 0.18f);
        runWidgetFrame(head_pt, false, drawBody);
        require(body_hov == BodyRegion::Head, "hovering head region reports BodyRegion::Head");
        runWidgetFrame(head_pt, true, drawBody);
        runWidgetFrame(head_pt, false, drawBody);
        require(body_changed && body_sel == BodyRegion::Head,
                "clicking head region selects BodyRegion::Head and returns true");
        // 再次点击同一部位取消选中
        runWidgetFrame(head_pt, true, drawBody);
        runWidgetFrame(head_pt, false, drawBody);
        require(body_changed && body_sel == BodyRegion::Count,
                "clicking selected head region again deselects back to BodyRegion::Count");

        // 4e. calloutBanner 语义提示条与右侧快捷修复按钮点击校验
        ImVec2 banner_btn_pt(0, 0);
        bool banner_clicked = false;
        auto drawBanners = [&]() {
            (void)calloutBanner("V1bInfo", AlertSeverity::Info, IconId::Count,
                                "All workshops operational.", atlas, fonts, pal, 1.0f, nullptr, false, 520.0f);
            const ImVec2 p_start = ImGui::GetCursorScreenPos();
            if (calloutBanner("V1bCrisis", AlertSeverity::Crisis, IconId::AlertCrisis,
                              "Missing manager office for pending work orders.", atlas, fonts, pal, 1.0f,
                              "Assign Office", true, 520.0f)) {
                banner_clicked = true;
            }
            const ImVec2 p_end = ImGui::GetCursorScreenPos();
            banner_btn_pt = ImVec2(p_start.x + 520.0f - 48.0f, (p_start.y + p_end.y) * 0.5f - 2.0f);
        };
        runWidgetFrame(ImVec2(0, 0), false, drawBanners);
        runWidgetFrame(banner_btn_pt, true, drawBanners);
        runWidgetFrame(banner_btn_pt, false, drawBanners);
        require(banner_clicked, "clicking calloutBanner quick-fix button returns true");

        // 4e-overflow. calloutBanner 超长按钮文案截断/裁剪不溢出按钮边界
        bool banner_btn_has_text = false;
        bool banner_btn_text_overflow = false;
        runWidgetFrame(ImVec2(0, 0), false, [&]() {
            ImDrawList* wdl = ImGui::GetWindowDrawList();
            const ImVec2 b_p0 = ImGui::GetCursorScreenPos();
            const int vtx_start = wdl->VtxBuffer.Size;
            (void)calloutBanner("V1bLongBtn", AlertSeverity::Warning, IconId::AlertWarning,
                                "Workshop queue blocked.", atlas, fonts, pal, 1.0f,
                                "Assign Chief Manager Office Immediately To Resolve All Blocked Orders",
                                true, 240.0f);
            const float btn_max_x = b_p0.x + 240.0f - 10.0f;
            const float btn_min_x = btn_max_x - 240.0f * 0.42f;
            for (int i = vtx_start; i < wdl->VtxBuffer.Size; ++i) {
                const auto& v = wdl->VtxBuffer[i];
                if (v.col == pal.col_on_seal) {
                    banner_btn_has_text = true;
                    if (v.pos.x < btn_min_x - 0.5f || v.pos.x > btn_max_x + 0.5f) {
                        banner_btn_text_overflow = true;
                    }
                }
            }
        });
        require(banner_btn_has_text && !banner_btn_text_overflow,
                "calloutBanner truncates and clips overly long action labels within button bounds");

        // 4f. drawBipolarAttributeBar 正向松绿 / 负向赭红 / 中位数零偏 + 窄宽不越界校验
        bool saw_positive_green = false;
        bool saw_negative_red = false;
        bool bipolar_overflowed_width = false;
        runWidgetFrame(ImVec2(0, 0), false, [&]() {
            const ImVec2 pos_p0 = ImGui::GetCursorScreenPos();
            drawBipolarAttributeBar("Strength", 1600, 1000, 0, 2000, fonts, pal, 1.0f, 400.0f);
            const ImVec2 neg_p0 = ImGui::GetCursorScreenPos();
            drawBipolarAttributeBar("Willpower", 350, 1000, 0, 2000, fonts, pal, 1.0f, 400.0f);
            drawBipolarAttributeBar("Agility", 1000, 1000, 0, 2000, fonts, pal, 1.0f, 400.0f, "Median");

            ImDrawList* wdl = ImGui::GetWindowDrawList();
            for (int i = 0; i < wdl->VtxBuffer.Size; ++i) {
                const auto& v = wdl->VtxBuffer[i];
                if (v.col == pal.col_healthy && v.pos.y >= pos_p0.y && v.pos.y <= neg_p0.y) {
                    saw_positive_green = true;
                }
                if (v.col == pal.col_crisis && v.pos.y >= neg_p0.y) {
                    saw_negative_red = true;
                }
            }

            const ImVec2 narrow_p0 = ImGui::GetCursorScreenPos();
            const int narrow_vtx_start = wdl->VtxBuffer.Size;
            drawBipolarAttributeBar("Endurance", 1800, 1000, 0, 2000, fonts, pal, 1.0f, 110.0f);
            for (int i = narrow_vtx_start; i < wdl->VtxBuffer.Size; ++i) {
                if (wdl->VtxBuffer[i].pos.x > narrow_p0.x + 110.0f + 0.5f) {
                    bipolar_overflowed_width = true;
                }
            }
        });
        require(saw_positive_green && saw_negative_red,
                "drawBipolarAttributeBar fills pine-green above median and ochre-red below median");
        require(!bipolar_overflowed_width,
                "drawBipolarAttributeBar keeps track and value strictly within width budget");

        // 清理全部图集纹理并验证释放状态
        atlas.shutdown(true);
        require(!atlas.hasAtlas() && !atlas.hasBuildingsAtlas() &&
                !atlas.hasPortraitsAtlas() && !atlas.hasItemsZonesAtlas() &&
                !atlas.hasBuildingsMips() && !atlas.hasPortraitsMips() && !atlas.hasItemsZonesMips(),
                "IconAtlas shutdown cleanly releases all 4 atlases and their mip levels");

        ImGui::DestroyContext(ctx);
        ImGui::SetCurrentContext(prev_ctx);
    }
}
}
int main(int argc,char** argv) {
    try {
#if !defined(_WIN32)
        (void)argv;
        const rlimit core_limit{0,0};require(setrlimit(RLIMIT_CORE,&core_limit)==0,"disable regression core dumps");
#endif
        SDL_setenv("SDL_VIDEODRIVER","dummy",1);require(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER)==0,"SDL init");
        fontAtlasAssertion();fontFallback(argc>1);
        if(argc==1) {
            std::cout << "Running ownership()" << std::endl; ownership();
            std::cout << "Running mixedButtonOwnership()" << std::endl; mixedButtonOwnership();
            std::cout << "Running hotkeyCycles()" << std::endl; hotkeyCycles();
            std::cout << "Running modifiedHotkeyOwnership()" << std::endl; modifiedHotkeyOwnership();
            std::cout << "Running phase2LaborMatrix()" << std::endl; phase2LaborMatrix();
            std::cout << "Running phase3Panels(1280,800)" << std::endl; phase3Panels(1280,800);
            std::cout << "Running phase3Panels(1920,1080)" << std::endl; phase3Panels(1920,1080);
            std::cout << "Running phase4SpatialOverlay()" << std::endl; phase4SpatialOverlay();
            std::cout << "Running phase5HotkeysAndMultiRes()" << std::endl; phase5HotkeysAndMultiRes();
            std::cout << "Running phase6TakeoverAndDock()" << std::endl; phase6TakeoverAndDock();
            std::cout << "Running phase7ConstructionDock()" << std::endl; phase7ConstructionDock();
            std::cout << "Running phase8ZonesInspectorStocks()" << std::endl; phase8ZonesInspectorStocks();
            std::cout << "Running phase9CivicTradeLedgers()" << std::endl; phase9CivicTradeLedgers();
            std::cout << "Running phase10LifecycleFlow()" << std::endl; phase10LifecycleFlow();
            std::cout << "Running logicalCanvas()" << std::endl; logicalCanvas();
            std::cout << "Running avoidance()" << std::endl; avoidance();
            std::cout << "Running doubleRow()" << std::endl; doubleRow();
            std::cout << "Running modernHudFloatingIslandsAndMinimap()" << std::endl; modernHudFloatingIslandsAndMinimap();
            std::cout << "Running m10HeroAndM6CategoryIconsVisualCheck()" << std::endl; m10HeroAndM6CategoryIconsVisualCheck();
            std::cout << "Running astraHighFixesAndDeviceResetRegression()" << std::endl; astraHighFixesAndDeviceResetRegression();
            std::cout << "Running fontAtlas200ScaleAndCompactGlyphs()" << std::endl; fontAtlas200ScaleAndCompactGlyphs();
            std::cout << "Running phaseBilingualAndDfcnParsing()" << std::endl; phaseBilingualAndDfcnParsing();
            std::cout << "Running phaseV1bMultiAtlasAndModernWidgets()" << std::endl; phaseV1bMultiAtlasAndModernWidgets();
#if defined(_WIN32)
            const intptr_t child_rc=_spawnl(_P_WAIT,argv[0],argv[0],"--default-font",nullptr);
            require(child_rc==0,"default font fallback subprocess");
#else
            // Hide system fonts only in a private read-only mount namespace.
            const auto executable=std::filesystem::read_symlink("/proc/self/exe").string();
            const pid_t child=fork();require(child>=0,"fork fallback fixture");
            if(child==0) { execlp("bwrap","bwrap","--ro-bind","/","/","--tmpfs","/usr/share/fonts","--tmpfs","/tmp","--ro-bind",executable.c_str(),executable.c_str(),"--setenv","HOME","/nonexistent/phase1","--dev","/dev",executable.c_str(),"--default-font",nullptr);_exit(127); }
            int result=0;require(waitpid(child,&result,0)==child&&WIFEXITED(result)&&WEXITSTATUS(result)==0,"isolated default font regression");
#endif
        }
        SDL_Quit(); std::cout<<"frontend regressions passed\n";
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';SDL_Quit();return 1;}
}
