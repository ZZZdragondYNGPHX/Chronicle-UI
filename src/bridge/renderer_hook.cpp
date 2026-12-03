#include "renderer_hook.h"
#include "shim/dfhooks_chronicle_ui.h"
#include "config/config_store.h"
#include "sim/command_executor.h"
#include "sim/snapshot_collector.h"
#include "ColorText.h"
#include "Core.h"
#include "VTableInterpose.h"
#include "df/renderer_2d.h"
#include "df/graphic_viewportst.h"
#include "df/global_objects.h"
#include "df/graphic.h"
#include "df/enabler.h"
#include "df/gamest.h"
#include "df/world.h"
#include "modules/Gui.h"
#include "modules/World.h"
#include <algorithm>
#include <SDL.h>
#include <atomic>
#include <chrono>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <mutex>
#include <deque>
#include <cstring>
#include "lodepng.h"

namespace modern_ui {
namespace {
using RegisterEventCallback = void (*)(bool (*)(const SDL_Event*));
using RegisterLoopCallback = void (*)(void (*)());
using RegisterSimUpdateCallback = void (*)(void (*)());
struct State {
    std::atomic<bool> enabled{false};
    std::atomic<bool> unloading{false};
    std::atomic<bool> legacy_passthrough{false};
    std::atomic<bool> request_full_display{true};
    std::atomic<bool> vanilla_tiles_suppressed{false};
    std::atomic<uint64_t> suppressed_ui_frames{0}, world_canvas_frames{0};
    MapSelectionState selection;
    SystemSaveState save;
    bool previous_takeover_active=false;
    // SDL-only persistent terrain. DF renderer objects cannot have added fields.
    SDL_Texture* world_canvas_tex_=nullptr;
    SDL_Renderer* canvas_renderer=nullptr;
    const void* canvas_df_renderer=nullptr;
    int canvas_w=0,canvas_h=0,canvas_zoom=0,saved_lw=0,saved_lh=0;
    SDL_bool saved_integer_scale=SDL_FALSE;
    bool canvas_bound=false,suppress_ui_frame=false;
    std::shared_ptr<const FortressSnapshot> canvas_snapshot;
    // Also true for a partial installation until the SDL loop removes it.
    std::atomic<bool> hooks_installed{false};
    std::atomic<bool> cleanup_requested{false};
    std::atomic<bool> frontend_live{false};
    std::atomic<uint64_t> rendered_frames{0};
    std::atomic<double> last_render_us{0};
    std::atomic<std::shared_ptr<const FortressSnapshot>> snapshot;
    // Serialize shim registration with disconnection without holding render_mutex.
    std::mutex shim_mutex;
    std::mutex control_mutex;
    std::mutex render_mutex;
    std::mutex viewport_mutex;
    std::mutex automation_mutex;
    std::deque<SDL_Event> automation_events;
    std::string capture_path;
    RenderViewportMetrics viewport_metrics;
    std::atomic<uint32_t> sim_speed_event_type{0};
    void* pending_fps_enabler=nullptr;
    int32_t pending_sim_fps=0;
    ModConfig config;
    LocalizationStatus localization;
    uint64_t config_revision=0,applied_revision=0;
    std::filesystem::path game_root,hack_root;
    std::unique_ptr<ConfigStore> store;
    SnapshotCollector collector;
    CommandQueue queue;
    // Created, accessed and destroyed exclusively on SDL main thread.
    std::unique_ptr<UiFrontend> frontend;
    const void* df_renderer=nullptr;
    SDL_Renderer* renderer=nullptr;
    SDL_Window* window=nullptr;
    bool text_input_owned=false;
    std::atomic<RegisterEventCallback> register_event{nullptr};
    std::atomic<RegisterLoopCallback> register_loop{nullptr};
    std::atomic<RegisterSimUpdateCallback> register_sim_update{nullptr};
    void (df::renderer_2d::*saved_render_chain)()=nullptr;
    bool (df::renderer_2d::*saved_mouse_chain)(int32_t*,int32_t*,int32_t*,int32_t*)=nullptr;
    void (df::renderer_2d::*saved_tidy_tile_cache_chain)()=nullptr;
    void (df::renderer_2d::*saved_update_all_chain)()=nullptr;
    void (df::renderer_2d::*saved_update_tile_chain)(int32_t,int32_t)=nullptr;
    void (df::renderer_2d::*saved_update_anchor_tile_chain)(int32_t,int32_t)=nullptr;
    void (df::renderer_2d::*saved_update_top_tile_chain)(int32_t,int32_t)=nullptr;
    void (df::renderer_2d::*saved_update_top_anchor_tile_chain)(int32_t,int32_t)=nullptr;
    void (df::renderer_2d::*saved_update_viewport_tile_chain)(df::graphic_viewportst*,int32_t,int32_t)=nullptr;
    void (df::renderer_2d::*saved_update_map_port_tile_chain)(df::graphic_map_portst*,int32_t,int32_t)=nullptr;
    void (df::renderer_2d::*saved_update_full_map_port_chain)(df::graphic_map_portst*)=nullptr;
    void (df::renderer_2d::*saved_resize_chain)(int32_t,int32_t)=nullptr;
    void (df::renderer_2d::*saved_grid_resize_chain)(int32_t,int32_t)=nullptr;
    void* shim_handle=nullptr;
};
State state;
#if defined(_WIN32)
// Optional DFCN core ABI 4 prefix (src/core_api.h in pokemonchw/dfcn).
// Its SDL Present hook draws native translations after our renderer hook.
// Suspend that native overlay while we own the entire interface. Resolve the
// API each SDL loop because Shift+F5 can reload the DFCN core in place.
struct DfcnApiPrefix {
    uint32_t abi,size;
    const char* build;
    bool (*initialize)();
    bool (*shutdown)();
    bool (*enabled)();
    void (*set_enabled)(bool);
};
bool dfcn_overlay_suspended=false;
void syncDfcnOverlay(bool takeover) {
    const auto module=GetModuleHandleW(L"dfcn_core.dll");
    const auto get_api=module?reinterpret_cast<const DfcnApiPrefix* (*)(uint32_t)>(
        GetProcAddress(module,"dfcn_get_core_api")):nullptr;
    const auto* api=get_api?get_api(4):nullptr;
    if(!api || api->abi!=4 || api->size<sizeof(DfcnApiPrefix) || !api->enabled || !api->set_enabled) return;
    if(takeover) {
        if(api->enabled()) {
            api->set_enabled(false);
            dfcn_overlay_suspended=true;
        }
    } else if(dfcn_overlay_suspended) {
        api->set_enabled(true);
        dfcn_overlay_suspended=false;
    }
}
#else
void syncDfcnOverlay(bool) {}
#endif
class RenderStateGuard {
    SDL_Renderer* renderer;
    int logical_w_=0,logical_h_=0;
    SDL_bool integer_scale_=SDL_FALSE;
    float sx=1,sy=1;
    SDL_Rect viewport{},clip{};
    SDL_bool clipping;
    SDL_BlendMode blend=SDL_BLENDMODE_NONE;
    Uint8 r=0,g=0,b=0,a=255;
public:
    explicit RenderStateGuard(SDL_Renderer* value):renderer(value),clipping(SDL_RenderIsClipEnabled(value)) {
        SDL_RenderGetLogicalSize(renderer,&logical_w_,&logical_h_);
        integer_scale_=SDL_RenderGetIntegerScale(renderer);
        if(logical_w_<=0||logical_h_<=0) {
            SDL_RenderGetScale(renderer,&sx,&sy); SDL_RenderGetViewport(renderer,&viewport);
        }
        SDL_RenderGetClipRect(renderer,&clip);
        SDL_GetRenderDrawBlendMode(renderer,&blend); SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a);
    }
    ~RenderStateGuard() {
        if(logical_w_>0&&logical_h_>0) {
            // Let SDL recompute letterboxing; restoring its rounded viewport drifts.
            SDL_RenderSetIntegerScale(renderer,integer_scale_);
            SDL_RenderSetLogicalSize(renderer,logical_w_,logical_h_);
        } else {
            SDL_RenderSetScale(renderer,sx,sy); SDL_RenderSetViewport(renderer,&viewport);
        }
        SDL_RenderSetClipRect(renderer,clipping?&clip:nullptr); SDL_SetRenderDrawBlendMode(renderer,blend); SDL_SetRenderDrawColor(renderer,r,g,b,a);
    }
};
void stopTextInput() {
    if(state.text_input_owned) { SDL_StopTextInput(); state.text_input_owned=false; }
}
void restoreWindowTargetLocked() {
    if(!state.canvas_bound || !state.canvas_renderer) return;
    SDL_SetRenderTarget(state.canvas_renderer,nullptr);
    SDL_RenderSetLogicalSize(state.canvas_renderer,0,0);
    SDL_RenderSetScale(state.canvas_renderer,1,1);
    SDL_RenderSetViewport(state.canvas_renderer,nullptr);
    SDL_RenderSetClipRect(state.canvas_renderer,nullptr);
    SDL_RenderSetIntegerScale(state.canvas_renderer,state.saved_integer_scale);
    if(state.saved_lw>0 && state.saved_lh>0) SDL_RenderSetLogicalSize(state.canvas_renderer,state.saved_lw,state.saved_lh);
    state.canvas_bound=false;
}
void destroyWorldCanvasLocked(bool renderer_alive = true) {
    if(renderer_alive) restoreWindowTargetLocked();
    if(state.world_canvas_tex_) {
        if(renderer_alive) SDL_DestroyTexture(state.world_canvas_tex_);
        state.world_canvas_tex_=nullptr;
        state.request_full_display.store(true,std::memory_order_release);
    }
    if(!renderer_alive) state.request_full_display.store(true,std::memory_order_release);
    state.canvas_bound=false;
    state.canvas_renderer=nullptr; state.canvas_df_renderer=nullptr; state.canvas_w=0; state.canvas_h=0; state.canvas_zoom=0;
    state.suppress_ui_frame=false; state.canvas_snapshot.reset();
    state.vanilla_tiles_suppressed.store(false,std::memory_order_relaxed);
}
bool takeoverActiveLocked() {
    const auto snapshot=state.snapshot.load(std::memory_order_acquire);
    return state.enabled.load(std::memory_order_acquire) && !state.legacy_passthrough.load(std::memory_order_acquire) &&
        snapshot && snapshot->ui_takeover_active;
}
void fillTakeoverTelemetry(TelemetryMetrics& metrics) {
    metrics.legacy_passthrough=state.legacy_passthrough.load(std::memory_order_acquire);
    metrics.vanilla_tiles_suppressed=state.vanilla_tiles_suppressed.load(std::memory_order_relaxed);
    metrics.suppressed_ui_frames=state.suppressed_ui_frames.load(std::memory_order_relaxed);
    metrics.world_canvas_frames=state.world_canvas_frames.load(std::memory_order_relaxed);
}
void cleanupFrontendLocked(bool renderer_alive = true, SDL_Renderer* current_renderer = nullptr, const void* current_df_renderer = nullptr) {
    const bool canvas_renderer_alive=state.canvas_renderer!=nullptr && state.canvas_renderer==current_renderer &&
        (current_df_renderer==nullptr || state.canvas_df_renderer==current_df_renderer);
    destroyWorldCanvasLocked(canvas_renderer_alive || renderer_alive);
    if(state.frontend) {
        if(renderer_alive) state.frontend->shutdown();
        else state.frontend->shutdownDetached();
        state.frontend.reset();
    }
    stopTextInput(); state.df_renderer=nullptr; state.renderer=nullptr; state.window=nullptr;
    state.frontend_live.store(false,std::memory_order_release);
    state.cleanup_requested.store(false,std::memory_order_release);
}
uint32_t ensureSimSpeedEventType() {
    uint32_t type=state.sim_speed_event_type.load(std::memory_order_acquire);
    if(type!=0 && type!=static_cast<uint32_t>(-1)) return type;
    const uint32_t allocated=SDL_RegisterEvents(1);
    if(allocated==static_cast<uint32_t>(-1)) return 0;
    uint32_t expected=0;
    if(state.sim_speed_event_type.compare_exchange_strong(expected,allocated,std::memory_order_acq_rel)) return allocated;
    return expected;
}
void postSimSpeedWakeEvent() {
    const uint32_t type=ensureSimSpeedEventType();
    if(type==0) return;
    SDL_Event ev{};
    ev.type=type;
    SDL_PushEvent(&ev);
}
// Called exclusively inside inputCallback (hooks_sdl_event), after enablerst::eventLoop_SDL
// has executed pause_async_loop(): async_loop is parked in async_tobox.read() while still
// holding MainThread::suspend(), so neither do_frame(), async_loop, nor any CoreSuspender
// holder (including setfps.lua) can execute concurrently.
void applyPendingSimSpeedOnPausedLoop() {
    void* enabler_ptr=nullptr;
    int32_t target_fps=0;
    {
        std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex);
        if(state.pending_sim_fps>0 && state.pending_fps_enabler) {
            enabler_ptr=state.pending_fps_enabler;
            target_fps=state.pending_sim_fps;
            state.pending_sim_fps=0;
        }
    }
    if(!enabler_ptr || target_fps<=0) return;
    auto* en=static_cast<df::enabler*>(enabler_ptr);
    en->fps=static_cast<float>(target_fps);
    if(en->gfps>0.0f) en->fps_per_gfps=en->fps/en->gfps;
    {
        std::lock_guard<std::mutex> q_lock(en->async_tobox.mtx);
        df::enabler::T_async_tobox::T_vals cmd;
        cmd.cmd=df::enabler::T_async_tobox::T_vals::set_fps;
        cmd.val=target_fps;
        en->async_tobox.vals.push_back(cmd);
        en->async_tobox.cv.notify_one();
    }
    std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex);
    if(state.pending_sim_fps==0) state.viewport_metrics.fps_write_in_flight=false;
}
bool inputCallback(const SDL_Event* event) {
    if(!event) return false;
    const uint32_t speed_ev=state.sim_speed_event_type.load(std::memory_order_acquire);
    applyPendingSimSpeedOnPausedLoop();
    if(speed_ev!=0 && event->type==speed_ev) return true;
    std::lock_guard<std::mutex> lock(state.render_mutex);
    if(event->type==SDL_RENDER_DEVICE_RESET || event->type==SDL_RENDER_TARGETS_RESET) destroyWorldCanvasLocked(true);
    if(state.cleanup_requested.load(std::memory_order_acquire)) cleanupFrontendLocked();
    if(!state.enabled.load(std::memory_order_acquire)||!state.frontend) return false;
    try { return state.frontend->processSdlEvent(*event); }
    catch(...) { state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release); return false; }
}
// Caller owns render_mutex; lock order is render_mutex -> control_mutex.
void drawLocked(const void* df_renderer,SDL_Window* window,SDL_Renderer* renderer) {
    const bool renderer_replaced=(state.renderer!=nullptr && state.renderer!=renderer) ||
        (state.df_renderer!=nullptr && state.df_renderer!=df_renderer);
    if(state.cleanup_requested.load(std::memory_order_acquire)) cleanupFrontendLocked(!renderer_replaced,renderer,df_renderer);
    if(!state.enabled.load(std::memory_order_acquire)||!window||!renderer) return;
    RenderStateGuard restore(renderer);
    ModConfig config; uint64_t revision;
    { std::lock_guard<std::mutex> control(state.control_mutex); config=state.config; revision=state.config_revision; }
    if(state.frontend&&(renderer_replaced||state.window!=window)) cleanupFrontendLocked(!renderer_replaced,renderer,df_renderer);
    if(!state.frontend) {
        auto frontend=std::make_unique<UiFrontend>();
        if(!frontend->init(window,renderer,state.game_root.string(),state.hack_root.string(),config)) { frontend->shutdown(); return; }
        state.frontend=std::move(frontend); state.df_renderer=df_renderer; state.renderer=renderer; state.window=window; state.applied_revision=revision;
        state.frontend_live.store(true,std::memory_order_release);
    } else if(state.applied_revision!=revision) { state.frontend->applyConfig(config); state.applied_revision=revision; }
    auto snapshot=state.snapshot.load(std::memory_order_acquire);
    static const FortressSnapshot empty;
    TelemetryMetrics telemetry;
    fillTakeoverTelemetry(telemetry);
    telemetry.rendered_frames=state.rendered_frames.load(std::memory_order_relaxed);
    telemetry.last_render_us=state.last_render_us.load(std::memory_order_relaxed);
    if(snapshot) { telemetry.snapshot_seq=snapshot->sequence; telemetry.last_snapshot_us=snapshot->snapshot_collect_us; }
    std::vector<UiCommand> commands;
    const auto start=std::chrono::steady_clock::now();
    state.frontend->renderFrame(window,renderer,snapshot?*snapshot:empty,telemetry,commands);
    { std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex); state.viewport_metrics.demand=state.frontend->demandState(); }
    state.last_render_us.store(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count(),std::memory_order_relaxed);
    state.rendered_frames.fetch_add(1,std::memory_order_relaxed);
    const bool wants_text=state.frontend->wantTextInput();
    if(wants_text&&!state.text_input_owned&&!SDL_IsTextInputActive()) { SDL_StartTextInput(); state.text_input_owned=true; }
    else if(!wants_text) stopTextInput();
    { std::lock_guard<std::mutex> control(state.control_mutex); state.localization=state.frontend->localizationStatus(); }
    state.queue.push(std::move(commands));
}
struct RendererHook:df::renderer_2d {
    using interpose_base=df::renderer_2d;
    DEFINE_VMETHOD_INTERPOSE(void,tidy_tile_cache,()) {
        const auto chain=interpose_tidy_tile_cache.chain?interpose_tidy_tile_cache.chain:state.saved_tidy_tile_cache_chain;
        if(chain) (this->*chain)();
        std::lock_guard<std::mutex> lock(state.render_mutex);
        auto* r=static_cast<SDL_Renderer*>(this->sdl_renderer);
        const bool canvas_host_replaced=(state.canvas_renderer!=nullptr && r!=nullptr && state.canvas_renderer!=r) ||
            (state.canvas_df_renderer!=nullptr && state.canvas_df_renderer!=this);
        if(!takeoverActiveLocked()) { destroyWorldCanvasLocked(!canvas_host_replaced); return; }
        if(!r) { destroyWorldCanvasLocked(!canvas_host_replaced); return; }
        int lw=0,lh=0; SDL_RenderGetLogicalSize(r,&lw,&lh);
        const auto integer_scale=SDL_RenderGetIntegerScale(r);
        const int width=lw>0?lw:this->cur_w, height=lh>0?lh:this->cur_h;
        if(width<=0 || height<=0) { destroyWorldCanvasLocked(!canvas_host_replaced); return; }
        if(!state.world_canvas_tex_ || canvas_host_replaced || state.canvas_w!=width || state.canvas_h!=height) {
            destroyWorldCanvasLocked(!canvas_host_replaced);
            state.world_canvas_tex_=SDL_CreateTexture(r,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,width,height);
            if(!state.world_canvas_tex_) {
                SDL_LogError(SDL_LOG_CATEGORY_RENDER,"chronicle-ui: world canvas creation failed: %s",SDL_GetError());
                state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
                state.request_full_display.store(true,std::memory_order_release); return;
            }
            state.canvas_renderer=r; state.canvas_df_renderer=this; state.canvas_w=width; state.canvas_h=height; state.canvas_zoom=this->viewport_zoom_factor;
            SDL_SetTextureBlendMode(state.world_canvas_tex_,SDL_BLENDMODE_NONE);
            if(SDL_SetRenderTarget(r,state.world_canvas_tex_)!=0) {
                SDL_LogError(SDL_LOG_CATEGORY_RENDER,"chronicle-ui: world canvas target failed: %s",SDL_GetError());
                destroyWorldCanvasLocked(); state.enabled.store(false,std::memory_order_release);
                state.cleanup_requested.store(true,std::memory_order_release); return;
            }
            SDL_SetRenderDrawColor(r,0,0,0,255); SDL_RenderClear(r);
            SDL_SetRenderTarget(r,nullptr);
            state.request_full_display.store(true,std::memory_order_release);
        }
        const bool zoom_changed = state.canvas_zoom != this->viewport_zoom_factor;
        state.saved_lw=lw; state.saved_lh=lh; state.saved_integer_scale=integer_scale;
        if(SDL_SetRenderTarget(r,state.world_canvas_tex_)!=0) {
            SDL_LogError(SDL_LOG_CATEGORY_RENDER,"chronicle-ui: world canvas binding failed: %s",SDL_GetError());
            destroyWorldCanvasLocked(); state.enabled.store(false,std::memory_order_release);
            state.cleanup_requested.store(true,std::memory_order_release); return;
        }
        state.canvas_bound=true; state.suppress_ui_frame=true;
        state.canvas_snapshot=state.snapshot.load(std::memory_order_acquire);
        SDL_RenderSetLogicalSize(r,0,0); SDL_RenderSetScale(r,1,1); SDL_RenderSetViewport(r,nullptr); SDL_RenderSetClipRect(r,nullptr);
        if(zoom_changed) {
            state.canvas_zoom=this->viewport_zoom_factor;
            SDL_SetRenderDrawColor(r,0,0,0,255); SDL_RenderClear(r);
            state.request_full_display.store(true,std::memory_order_release);
        }
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_all,()) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); if(state.suppress_ui_frame) return; }
        const auto chain=interpose_update_all.chain?interpose_update_all.chain:state.saved_update_all_chain;
        if(chain) (this->*chain)();
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_tile,(int32_t x,int32_t y)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); if(state.suppress_ui_frame) return; }
        const auto chain=interpose_update_tile.chain?interpose_update_tile.chain:state.saved_update_tile_chain;
        if(chain) (this->*chain)(x,y);
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_anchor_tile,(int32_t x,int32_t y)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); if(state.suppress_ui_frame) return; }
        const auto chain=interpose_update_anchor_tile.chain?interpose_update_anchor_tile.chain:state.saved_update_anchor_tile_chain;
        if(chain) (this->*chain)(x,y);
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_top_tile,(int32_t x,int32_t y)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); if(state.suppress_ui_frame) return; }
        const auto chain=interpose_update_top_tile.chain?interpose_update_top_tile.chain:state.saved_update_top_tile_chain;
        if(chain) (this->*chain)(x,y);
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_top_anchor_tile,(int32_t x,int32_t y)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); if(state.suppress_ui_frame) return; }
        const auto chain=interpose_update_top_anchor_tile.chain?interpose_update_top_anchor_tile.chain:state.saved_update_top_anchor_tile_chain;
        if(chain) (this->*chain)(x,y);
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_viewport_tile,(df::graphic_viewportst* vp,int32_t x,int32_t y)) {
        bool suppress=false;
        { std::lock_guard<std::mutex> lock(state.render_mutex); suppress=state.suppress_ui_frame; }
        const auto chain=interpose_update_viewport_tile.chain?interpose_update_viewport_tile.chain:state.saved_update_viewport_tile_chain;
        if(!chain) return;
        if(suppress && vp && vp->screentexpos_interface && x>=0 && x<vp->dim_x && y>=0 && y<vp->dim_y) {
            const size_t idx=static_cast<size_t>(x)*static_cast<size_t>(vp->dim_y)+static_cast<size_t>(y);
            const int32_t saved_iface=vp->screentexpos_interface[idx];
            vp->screentexpos_interface[idx]=0;
            (this->*chain)(vp,x,y);
            vp->screentexpos_interface[idx]=saved_iface;
            return;
        }
        (this->*chain)(vp,x,y);
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_map_port_tile,(df::graphic_map_portst* port,int32_t x,int32_t y)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); if(state.suppress_ui_frame) return; }
        const auto chain=interpose_update_map_port_tile.chain?interpose_update_map_port_tile.chain:state.saved_update_map_port_tile_chain;
        if(chain) (this->*chain)(port,x,y);
    }
    DEFINE_VMETHOD_INTERPOSE(void,update_full_map_port,(df::graphic_map_portst* port)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); if(state.suppress_ui_frame) return; }
        const auto chain=interpose_update_full_map_port.chain?interpose_update_full_map_port.chain:state.saved_update_full_map_port_chain;
        if(chain) (this->*chain)(port);
    }
    DEFINE_VMETHOD_INTERPOSE(void,resize,(int32_t width,int32_t height)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); destroyWorldCanvasLocked(); state.request_full_display.store(true,std::memory_order_release); }
        const auto chain=interpose_resize.chain?interpose_resize.chain:state.saved_resize_chain;
        if(chain) (this->*chain)(width,height);
    }
    DEFINE_VMETHOD_INTERPOSE(void,grid_resize,(int32_t width,int32_t height)) {
        { std::lock_guard<std::mutex> lock(state.render_mutex); destroyWorldCanvasLocked(); state.request_full_display.store(true,std::memory_order_release); }
        const auto chain=interpose_grid_resize.chain?interpose_grid_resize.chain:state.saved_grid_resize_chain;
        if(chain) (this->*chain)(width,height);
    }
    DEFINE_VMETHOD_INTERPOSE(void,render,()) {
        std::unique_lock<std::mutex> lock(state.render_mutex);
        auto* r=static_cast<SDL_Renderer*>(this->sdl_renderer);
        if(state.canvas_bound) {
            // Window clear uses physical pixels, including all letterboxing.
            SDL_SetRenderTarget(r,nullptr); SDL_RenderSetLogicalSize(r,0,0);
            SDL_RenderSetScale(r,1,1); SDL_RenderSetViewport(r,nullptr); SDL_RenderSetClipRect(r,nullptr);
            SDL_SetRenderDrawColor(r,0,0,0,255); SDL_RenderClear(r);
            restoreWindowTargetLocked();
            if(state.canvas_snapshot && state.canvas_snapshot->show_world_canvas) {
                SDL_SetTextureBlendMode(state.world_canvas_tex_,SDL_BLENDMODE_NONE);
                const SDL_Rect dst{0,0,state.canvas_w,state.canvas_h};
                if(SDL_RenderCopy(r,state.world_canvas_tex_,nullptr,&dst)!=0)
                    SDL_LogError(SDL_LOG_CATEGORY_RENDER,"chronicle-ui: world canvas composition failed: %s",SDL_GetError());
                else state.world_canvas_frames.fetch_add(1,std::memory_order_relaxed);
            }
            state.suppressed_ui_frames.fetch_add(1,std::memory_order_relaxed);
            state.vanilla_tiles_suppressed.store(true,std::memory_order_relaxed);
            state.suppress_ui_frame=false; state.canvas_snapshot.reset();
        }
        if(!takeoverActiveLocked()) destroyWorldCanvasLocked();
        RenderViewportMetrics metrics;
        metrics.viewport_zoom_factor=this->viewport_zoom_factor;
        metrics.origin_x=this->origin_x; metrics.origin_y=this->origin_y;
        int lw=0,lh=0; if(r) SDL_RenderGetLogicalSize(r,&lw,&lh);
        metrics.logical_w=lw>0?lw:this->cur_w; metrics.logical_h=lh>0?lh:this->cur_h;
        {
            std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex);
            metrics.fps_write_in_flight=state.viewport_metrics.fps_write_in_flight;
            metrics.in_flight_sim_fps=state.viewport_metrics.in_flight_sim_fps;
            metrics.demand=state.viewport_metrics.demand;
            state.viewport_metrics=metrics;
        }
        try { drawLocked(this,static_cast<SDL_Window*>(this->window),r); }
        catch(...) { state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release); }
        // Read the game's own render target; never capture the desktop or other apps.
        std::string capture;
        { std::lock_guard<std::mutex> automation(state.automation_mutex); capture.swap(state.capture_path); }
        if(!capture.empty() && r) {
            int width=0,height=0;
            if(SDL_GetRendererOutputSize(r,&width,&height)==0 && width>0 && height>0) {
                std::vector<unsigned char> pixels(static_cast<size_t>(width)*height*4);
                if(SDL_RenderReadPixels(r,nullptr,SDL_PIXELFORMAT_RGBA32,pixels.data(),width*4)==0) {
                    const auto temporary=capture+".tmp";
                    if(lodepng::encode(temporary,pixels,static_cast<unsigned>(width),static_cast<unsigned>(height))==0) {
                        std::error_code error; std::filesystem::rename(temporary,capture,error);
                    }
                }
            }
        }
        // DFHack can clear chains during process teardown; keep the last live one.
        const auto chain=interpose_render.chain?interpose_render.chain:state.saved_render_chain;
        // Other renderer interposes (including DFCN) can call back into our
        // mouse/tile hooks. Never enter their chain while holding our mutex.
        lock.unlock();
        if(chain) (this->*chain)();
    }
    DEFINE_VMETHOD_INTERPOSE(bool,get_precise_mouse_coords,(int32_t* px,int32_t* py,int32_t* x,int32_t* y)) {
        std::unique_lock<std::mutex> lock(state.render_mutex);
        if(state.enabled.load(std::memory_order_acquire)&&state.frontend&&state.frontend->wantCaptureMouse()) return false;
        const auto chain=interpose_get_precise_mouse_coords.chain?interpose_get_precise_mouse_coords.chain:state.saved_mouse_chain;
        lock.unlock();
        return chain?(this->*chain)(px,py,x,y):false;
    }
};
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,render);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,get_precise_mouse_coords);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,tidy_tile_cache);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_all);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_tile);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_anchor_tile);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_top_tile);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_top_anchor_tile);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_viewport_tile);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_map_port_tile);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,update_full_map_port);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,resize);
IMPLEMENT_VMETHOD_INTERPOSE(RendererHook,grid_resize);
void removeRendererHooksLocked() {
    INTERPOSE_HOOK(RendererHook,grid_resize).remove();
    INTERPOSE_HOOK(RendererHook,resize).remove();
    INTERPOSE_HOOK(RendererHook,update_full_map_port).remove();
    INTERPOSE_HOOK(RendererHook,update_map_port_tile).remove();
    INTERPOSE_HOOK(RendererHook,update_viewport_tile).remove();
    INTERPOSE_HOOK(RendererHook,update_top_anchor_tile).remove();
    INTERPOSE_HOOK(RendererHook,update_top_tile).remove();
    INTERPOSE_HOOK(RendererHook,update_anchor_tile).remove();
    INTERPOSE_HOOK(RendererHook,update_tile).remove();
    INTERPOSE_HOOK(RendererHook,update_all).remove();
    INTERPOSE_HOOK(RendererHook,tidy_tile_cache).remove();
    INTERPOSE_HOOK(RendererHook,get_precise_mouse_coords).remove();
    INTERPOSE_HOOK(RendererHook,render).remove();
    state.hooks_installed.store(false,std::memory_order_release);
}
bool installRendererHooksLocked(DFHack::color_ostream& out) {
    if(!INTERPOSE_HOOK(RendererHook,render).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer render hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_render_chain=INTERPOSE_HOOK(RendererHook,render).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,get_precise_mouse_coords).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer get_precise_mouse_coords hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_mouse_chain=INTERPOSE_HOOK(RendererHook,get_precise_mouse_coords).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,tidy_tile_cache).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer tidy_tile_cache hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_tidy_tile_cache_chain=INTERPOSE_HOOK(RendererHook,tidy_tile_cache).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_all).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_all hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_all_chain=INTERPOSE_HOOK(RendererHook,update_all).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_tile).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_tile hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_tile_chain=INTERPOSE_HOOK(RendererHook,update_tile).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_anchor_tile).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_anchor_tile hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_anchor_tile_chain=INTERPOSE_HOOK(RendererHook,update_anchor_tile).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_top_tile).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_top_tile hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_top_tile_chain=INTERPOSE_HOOK(RendererHook,update_top_tile).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_top_anchor_tile).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_top_anchor_tile hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_top_anchor_tile_chain=INTERPOSE_HOOK(RendererHook,update_top_anchor_tile).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_viewport_tile).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_viewport_tile hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_viewport_tile_chain=INTERPOSE_HOOK(RendererHook,update_viewport_tile).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_map_port_tile).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_map_port_tile hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_map_port_tile_chain=INTERPOSE_HOOK(RendererHook,update_map_port_tile).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,update_full_map_port).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer update_full_map_port hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_update_full_map_port_chain=INTERPOSE_HOOK(RendererHook,update_full_map_port).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,resize).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer resize hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_resize_chain=INTERPOSE_HOOK(RendererHook,resize).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    if(!INTERPOSE_HOOK(RendererHook,grid_resize).apply()) {
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release);
        out.printerr("chronicle-ui: renderer grid_resize hook unavailable; SDL hook cleanup requested.\n"); return false;
    }
    state.saved_grid_resize_chain=INTERPOSE_HOOK(RendererHook,grid_resize).chain;
    state.hooks_installed.store(true,std::memory_order_release);
    return true;
}
void loopCallback() {
    // One event per SDL loop preserves key/button down and up across frames.
    SDL_Event injected{};
    bool inject=false;
    {
        std::lock_guard<std::mutex> automation(state.automation_mutex);
        if(!state.automation_events.empty()) {
            injected=state.automation_events.front(); state.automation_events.pop_front(); inject=true;
        }
    }
    if(inject) {
        injected.common.timestamp=SDL_GetTicks();
        // All supported input event structs share the timestamp/windowID prefix.
        injected.key.windowID=state.window?SDL_GetWindowID(state.window):0;
        if(injected.type==SDL_KEYDOWN || injected.type==SDL_KEYUP)
            SDL_SetModState(static_cast<SDL_Keymod>(injected.key.keysym.mod));
        // Route through the same frontend event handler first. DF's native
        // queue can discard synthetic input before forwarding dfhooks events.
        if(!inputCallback(&injected)) SDL_PushEvent(&injected);
    }
    bool need_wake=false;
    {
        std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex);
        need_wake=(state.pending_sim_fps>0 && state.pending_fps_enabler!=nullptr);
    }
    if(need_wake) postSimSpeedWakeEvent();
    // Third-party code can reenter our hooks; do not hold render_mutex here.
    syncDfcnOverlay(takeoverActiveLocked());
    std::lock_guard<std::mutex> lock(state.render_mutex);
    if(state.cleanup_requested.load(std::memory_order_acquire)) cleanupFrontendLocked();
    if(!takeoverActiveLocked()) destroyWorldCanvasLocked();
    if(!state.enabled.load(std::memory_order_acquire)&&state.hooks_installed.load(std::memory_order_acquire)) {
        // The SDL loop is outside both virtual calls, including their entry/return.
        removeRendererHooksLocked();
    }
}
void simUpdateCallback() {
    if(!state.enabled.load(std::memory_order_acquire)||state.unloading.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> control(state.control_mutex);
    CommandExecutor::preUpdateSystemSave(state.save);
}
void connectShim() {
    std::lock_guard<std::mutex> lock(state.shim_mutex);
    if(state.unloading.load(std::memory_order_acquire)) return;
#if defined(_WIN32)
    HMODULE module=GetModuleHandleW(L"dfhooks_chronicle_ui.dll");
    if(!module) {
        for(const auto& path:{state.hack_root/"dfhooks_chronicle_ui.dll",state.game_root/"hack/dfhooks_chronicle_ui.dll"}) {
            if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,path.c_str(),&module)) break;
        }
    }
    auto register_event=module?reinterpret_cast<RegisterEventCallback>(GetProcAddress(module,"chronicle_ui_register_sdl_event_callback")):nullptr;
    auto register_loop=module?reinterpret_cast<RegisterLoopCallback>(GetProcAddress(module,"chronicle_ui_register_sdl_loop_callback")):nullptr;
    auto register_sim_update=module?reinterpret_cast<RegisterSimUpdateCallback>(GetProcAddress(module,"chronicle_ui_register_sim_update_callback")):nullptr;
#else
    auto register_event=reinterpret_cast<RegisterEventCallback>(dlsym(RTLD_DEFAULT,"chronicle_ui_register_sdl_event_callback"));
    auto register_loop=reinterpret_cast<RegisterLoopCallback>(dlsym(RTLD_DEFAULT,"chronicle_ui_register_sdl_loop_callback"));
    auto register_sim_update=reinterpret_cast<RegisterSimUpdateCallback>(dlsym(RTLD_DEFAULT,"chronicle_ui_register_sim_update_callback"));
    if(!register_event||!register_loop||!register_sim_update) {
        for(const auto& path:{state.hack_root/"libdfhooks_chronicle_ui.so",state.game_root/"hack/libdfhooks_chronicle_ui.so"}) {
            if(!state.shim_handle) state.shim_handle=dlopen(path.c_str(),RTLD_NOLOAD|RTLD_LAZY);
        }
        if(state.shim_handle) {
            register_event=reinterpret_cast<RegisterEventCallback>(dlsym(state.shim_handle,"chronicle_ui_register_sdl_event_callback"));
            register_loop=reinterpret_cast<RegisterLoopCallback>(dlsym(state.shim_handle,"chronicle_ui_register_sdl_loop_callback"));
            register_sim_update=reinterpret_cast<RegisterSimUpdateCallback>(dlsym(state.shim_handle,"chronicle_ui_register_sim_update_callback"));
        }
    }
#endif
    // Never register a partial shim: all barriers are required before apply().
    if(!register_event||!register_loop||!register_sim_update) return;
    register_event(inputCallback);
    register_loop(loopCallback);
    register_sim_update(simUpdateCallback);
    state.register_event.store(register_event,std::memory_order_release);
    state.register_loop.store(register_loop,std::memory_order_release);
    state.register_sim_update.store(register_sim_update,std::memory_order_release);
}
void disconnectShim() {
    std::lock_guard<std::mutex> lock(state.shim_mutex);
    // The resident shim drains callbacks, including their return to the shim.
    // Never hold render_mutex while waiting for callback_mutex.
    if(auto unregister=state.register_event.exchange(nullptr,std::memory_order_acq_rel)) unregister(nullptr);
    if(auto unregister=state.register_loop.exchange(nullptr,std::memory_order_acq_rel)) unregister(nullptr);
    if(auto unregister=state.register_sim_update.exchange(nullptr,std::memory_order_acq_rel)) unregister(nullptr);
}
}
bool requestBridgeAutomation(const std::vector<std::string>& args,DFHack::color_ostream& out) {
    try {
        if(!state.enabled.load() || !state.register_loop.load()) throw std::runtime_error("Chronicle UI bridge is not active");
        if(args[0]=="capture" && args.size()==2) {
            const std::filesystem::path path(args[1]);
            if(!path.is_absolute() || path.extension()!=".png" || !std::filesystem::is_directory(path.parent_path()))
                throw std::runtime_error("capture requires an absolute .png path in an existing directory");
            std::lock_guard<std::mutex> lock(state.automation_mutex);
            if(!state.capture_path.empty()) throw std::runtime_error("capture already pending");
            state.capture_path=args[1]; out.print("Capture queued (game renderer, before external Present overlays).\n"); return true;
        }
        if(args.size()<2) throw std::runtime_error("missing input action");
        const auto integer=[](const std::string& text) { size_t end=0; int value=std::stoi(text,&end); if(end!=text.size()) throw std::runtime_error("invalid integer"); return value; };
        SDL_Event event{};
        const auto& action=args[1];
        if(action=="move" && args.size()==4) {
            event.type=SDL_MOUSEMOTION; event.motion.x=integer(args[2]); event.motion.y=integer(args[3]);
        } else if((action=="down" || action=="up") && args.size()==5) {
            const int button=integer(args[4]); if(button<1 || button>3) throw std::runtime_error("button must be 1..3");
            event.type=action=="down"?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;
            event.button.button=static_cast<Uint8>(button); event.button.state=action=="down"?SDL_PRESSED:SDL_RELEASED;
            event.button.clicks=1; event.button.x=integer(args[2]); event.button.y=integer(args[3]);
        } else if((action=="keydown" || action=="keyup") && (args.size()==3 || args.size()==4)) {
            event.type=action=="keydown"?SDL_KEYDOWN:SDL_KEYUP; event.key.state=action=="keydown"?SDL_PRESSED:SDL_RELEASED;
            event.key.keysym.sym=SDL_GetKeyFromName(args[2].c_str());
            if(event.key.keysym.sym==SDLK_UNKNOWN) throw std::runtime_error("unknown SDL key name");
            event.key.keysym.scancode=SDL_GetScancodeFromKey(event.key.keysym.sym);
            event.key.keysym.mod=args.size()==4?static_cast<Uint16>(integer(args[3])):0;
        } else if(action=="text" && args.size()==3 && args[2].size()<SDL_TEXTINPUTEVENT_TEXT_SIZE) {
            event.type=SDL_TEXTINPUT; std::memcpy(event.text.text,args[2].c_str(),args[2].size()+1);
        } else if(action=="wheel" && args.size()==3) {
            event.type=SDL_MOUSEWHEEL; event.wheel.y=integer(args[2]); event.wheel.preciseY=static_cast<float>(event.wheel.y);
        } else throw std::runtime_error("input: move x y | down/up x y button | keydown/keyup SDL-key [mod] | text UTF8 | wheel amount");
        std::lock_guard<std::mutex> lock(state.automation_mutex);
        if(state.automation_events.size()>=128) throw std::runtime_error("input queue full");
        state.automation_events.push_back(event); out.print("Game input queued.\n"); return true;
    } catch(const std::exception& error) { out.printerr("chronicle-ui: {}\n",error.what()); return false; }
}
bool initializeBridge(const std::filesystem::path& game_root,const std::filesystem::path& hack_root,DFHack::color_ostream& out) {
    state.unloading.store(false,std::memory_order_release);
    state.game_root=game_root; state.hack_root=hack_root; state.store=std::make_unique<ConfigStore>(game_root);
    std::string error;
    if(!state.store->load(state.config,error)) out.printerr("chronicle-ui: config load failed: {}\n",error);
    connectShim();
    if(!state.register_event||!state.register_loop||!state.register_sim_update) {
        out.printerr("chronicle-ui: event/loop shim is missing or outdated; install dfhooks_chronicle_ui.ini and its library, then restart the game.\n");
        shutdownBridge(); return false;
    }
    if(!setBridgeEnabled(true,out)) {
        // plugin_init failure immediately dlcloses us. A partial apply must stay
        // loaded until the SDL loop has removed it; it is already disabled.
        if(state.hooks_installed.load(std::memory_order_acquire)) {
            out.printerr("chronicle-ui: loaded disabled pending SDL hook cleanup; retry enable or unload after the next SDL loop.\n");
            return true;
        }
        shutdownBridge(); return false;
    }
    return true;
}
bool setBridgeEnabled(bool enabled,DFHack::color_ostream& out) {
    if(enabled&&state.unloading.load(std::memory_order_acquire)) {
        out.printerr("chronicle-ui: plugin is unloading.\n"); return false;
    }
    if(enabled) {
        if(!state.register_event||!state.register_loop||!state.register_sim_update) connectShim();
        if(!state.register_event||!state.register_loop||!state.register_sim_update) {
            out.printerr("chronicle-ui: event/loop shim unavailable; install the updated shim and restart the game.\n"); return false;
        }
        std::lock_guard<std::mutex> lock(state.render_mutex);
        if(enabled&&state.unloading.load(std::memory_order_acquire)) {
            out.printerr("chronicle-ui: plugin is unloading.\n"); return false;
        }
        state.cleanup_requested.store(false,std::memory_order_release);
        if(!installRendererHooksLocked(out)) return false;
        state.request_full_display.store(true,std::memory_order_release);
        state.enabled.store(true,std::memory_order_release);
    } else {
        std::lock_guard<std::mutex> lock(state.render_mutex);
        state.enabled.store(false,std::memory_order_release); state.cleanup_requested.store(true,std::memory_order_release); state.queue.clear();
        { std::lock_guard<std::mutex> control(state.control_mutex); state.selection={}; state.save={}; state.previous_takeover_active=false; }
        { std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex); state.pending_fps_enabler=nullptr; state.pending_sim_fps=0; state.viewport_metrics.fps_write_in_flight=false; state.viewport_metrics.demand={}; }
        state.request_full_display.store(true,std::memory_order_release);
        // The next SDL loop destroys textures and removes the complete hook group.
    }
    return true;
}
bool setLegacyPassthrough(bool passthrough,DFHack::color_ostream& out) {
    if(state.unloading.load(std::memory_order_acquire)) { out.printerr("chronicle-ui: plugin is unloading.\n"); return false; }
    if(state.legacy_passthrough.exchange(passthrough,std::memory_order_acq_rel)!=passthrough)
        state.request_full_display.store(true,std::memory_order_release);
    return true;
}
void requestBridgeSimSpeed(void* enabler_instance,int32_t target_fps) {
    if(!enabler_instance || target_fps<=0) return;
    {
        std::lock_guard<std::mutex> lock(state.viewport_mutex);
        state.pending_fps_enabler=enabler_instance;
        state.pending_sim_fps=target_fps;
        state.viewport_metrics.fps_write_in_flight=true;
        state.viewport_metrics.in_flight_sim_fps=target_fps;
    }
    postSimSpeedWakeEvent();
}
void updateBridge(DFHack::color_ostream& out) {
    // This function is only entered with simulation ownership.
    using namespace df::global;
    auto commands=state.queue.drain();
    auto snapshot=state.snapshot.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> control(state.control_mutex);
    CommandExecutor::updateSystemSave(state.selection,state.save,out);
    if(CommandExecutor::execute(commands,snapshot?snapshot->viewport:ViewportState{},*state.store,state.config,state.selection,state.save,out)) state.collector.markDirty();
    for(const auto& command:commands) if(command.type==CommandType::SaveConfig) { ++state.config_revision; break; }
    RenderViewportMetrics render_vp;
    {
        std::lock_guard<std::mutex> lock(state.viewport_mutex);
        render_vp=state.viewport_metrics;
    }
    const bool local_save_pending=state.save.pending || state.save.arm_autosave_before_core;
    auto next=state.collector.collect(render_vp,render_vp.demand,state.legacy_passthrough.load(std::memory_order_acquire),local_save_pending,state.selection,out);
    const bool takeover=state.enabled.load(std::memory_order_acquire) && next->ui_takeover_active;
    const bool redraw_requested=state.request_full_display.exchange(false,std::memory_order_acq_rel);
    const bool reshape_pending=(gps && gps->main_thread_requesting_reshape) || (enabler && enabler->must_do_render_things_before_display);
    if(takeover!=state.previous_takeover_active || redraw_requested || reshape_pending) {
        if(gps) gps->force_full_display_count=std::max<int16_t>(gps->force_full_display_count,2);
        if(enabler) enabler->flag.whole |= 1;
    }
    state.previous_takeover_active=takeover;
    if(takeover && next->in_dwarfmode_default && cursor && cursor->x != -30000)
        DFHack::Gui::setCursorCoords(-30000,-30000,-30000);
    if(takeover && !next->saving_in_progress && game && game->main_interface.options.open) game->main_interface.options.open=false;
    state.snapshot.store(std::move(next),std::memory_order_release);
}
void resetBridgeSimulationState() {
    std::lock_guard<std::mutex> control(state.control_mutex);
    { std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex); state.viewport_metrics.demand={}; }
    const bool same_fortress_saving = (state.save.pending || state.save.arm_autosave_before_core) &&
        df::global::world != nullptr && state.save.world_identity == df::global::world &&
        DFHack::World::IsSiteLoaded() && state.save.site_id == DFHack::World::GetCurrentSiteId();
    if(same_fortress_saving) {
        state.collector.markDirty();
        state.request_full_display.store(true,std::memory_order_release);
        return;
    }
    const bool keep_quit_after_title=state.save.quit_after_title;
    state.selection={}; state.save={}; state.save.quit_after_title=keep_quit_after_title;
    state.previous_takeover_active=false;
    state.queue.clear(); state.collector.markDirty();
    state.snapshot.store({},std::memory_order_release);
    state.request_full_display.store(true,std::memory_order_release);
}
BridgeStatus bridgeStatus() {
    BridgeStatus result; result.enabled=state.enabled.load(std::memory_order_acquire); result.event_shim_connected=state.register_event.load()!=nullptr&&state.register_loop.load()!=nullptr&&state.register_sim_update.load()!=nullptr;
    fillTakeoverTelemetry(result.telemetry);
    result.legacy_passthrough=result.telemetry.legacy_passthrough;
    result.vanilla_tiles_suppressed=result.telemetry.vanilla_tiles_suppressed;
    result.suppressed_ui_frames=result.telemetry.suppressed_ui_frames;
    result.world_canvas_frames=result.telemetry.world_canvas_frames;
    result.telemetry.rendered_frames=state.rendered_frames.load(std::memory_order_relaxed); result.telemetry.last_render_us=state.last_render_us.load(std::memory_order_relaxed);
    if(auto snapshot=state.snapshot.load(std::memory_order_acquire)) { result.snapshot=*snapshot; result.telemetry.snapshot_seq=snapshot->sequence; result.telemetry.last_snapshot_us=snapshot->snapshot_collect_us; }
    std::lock_guard<std::mutex> lock(state.control_mutex); result.config=state.config; result.localization=state.localization; return result;
}
bool saveBridgeConfig(const ModConfig& config,DFHack::color_ostream& out) {
    std::lock_guard<std::mutex> lock(state.control_mutex); std::string error;
    if(!state.store->save(config,error)) { out.printerr("chronicle-ui: config save failed: {}\n",error); return false; }
    state.config=config; ++state.config_revision; return true;
}
bool prepareBridgeUnload() {
    // Process-exit teardown has no next SDL loop to restore the overlay.
    if(DFHack::Core::getInstance().isRenderThread()) syncDfcnOverlay(false);
    {
        std::lock_guard<std::mutex> lock(state.render_mutex);
        state.enabled.store(false,std::memory_order_release);
        state.cleanup_requested.store(true,std::memory_order_release);
        state.queue.clear();
        { std::lock_guard<std::mutex> control(state.control_mutex); state.selection={}; state.save={}; state.previous_takeover_active=false; }
        { std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex); state.pending_fps_enabler=nullptr; state.pending_sim_fps=0; state.viewport_metrics.fps_write_in_flight=false; state.viewport_metrics.demand={}; }
        state.request_full_display.store(true,std::memory_order_release);
        // Core::Shutdown unloads plugins on SDL after eventLoop_SDL has ended.
        // There can be no virtual-hook entry/return pending on this same thread.
        if(DFHack::Core::getInstance().isRenderThread()) {
            cleanupFrontendLocked();
            if(state.hooks_installed.load(std::memory_order_acquire)) {
                removeRendererHooksLocked();
            }
        }
        // Keep loopCallback connected until SDL has left both virtual hooks and
        // removed them. Holding this mutex cannot drain a virtual-hook entry.
        if(state.frontend_live.load(std::memory_order_acquire)||state.hooks_installed.load(std::memory_order_acquire)) return false;
        // Commit before releasing render_mutex: no later enable may reinstall.
        state.unloading.store(true,std::memory_order_release);
    }
    disconnectShim();
    return true;
}
void shutdownBridge() {
    disconnectShim();
    {
        std::lock_guard<std::mutex> lock(state.render_mutex);
        state.enabled.store(false,std::memory_order_release);
        // At runtime prepareBridgeUnload already removed these on SDL. The only
        // remaining path is dfhooks_shutdown, after eventLoop_SDL has exited.
        if(state.hooks_installed.load(std::memory_order_acquire)) {
            removeRendererHooksLocked();
        }
        if(state.frontend_live.load(std::memory_order_acquire)||state.world_canvas_tex_) cleanupFrontendLocked();
        state.cleanup_requested.store(false,std::memory_order_release);
        // Saved chains remain usable if DFHack clears interposes at process exit.
        { std::lock_guard<std::mutex> control(state.control_mutex); state.selection={}; state.save={}; state.previous_takeover_active=false; }
        { std::lock_guard<std::mutex> viewport_lock(state.viewport_mutex); state.pending_fps_enabler=nullptr; state.pending_sim_fps=0; state.viewport_metrics.fps_write_in_flight=false; state.viewport_metrics.demand={}; }
        state.queue.clear();
    }
#if !defined(_WIN32)
    if(state.shim_handle) { dlclose(state.shim_handle); state.shim_handle=nullptr; }
#endif
    state.snapshot.store({},std::memory_order_release);
    state.store.reset();
    state.unloading.store(false,std::memory_order_release);
}
}
