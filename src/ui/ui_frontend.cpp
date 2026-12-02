#include "modern_ui/contracts.h"

#include "font_manager.h"
#include "i18n.h"
#include "icon_atlas.h"
#include "m1_hud.h"
#include "theme.h"
#include "ui_locale.h"

#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

namespace modern_ui {

namespace {

constexpr float kOffscreenMouse = -1e6f;
constexpr float kMapClickDragThresholdPx = 6.0f;

// 与 ViewportProjector::logicalToWorld (renderer_2d.hpp:1438-1441) 严格等价的内联反投影，
// 避免前端独立回归测试目标依赖后端 viewport_projector.cpp 链接单元。
WorldCoord logicalToWorldSafe(const ViewportState& v, float x, float y) noexcept {
    if (v.viewport_zoom_factor <= 0 || v.map_dim_x <= 0 || v.map_dim_y <= 0 ||
        !std::isfinite(x) || !std::isfinite(y)) {
        return {};
    }
    const int64_t zoom = v.viewport_zoom_factor;
    if ((zoom * 32) / 128 <= 0) {
        return {};
    }
    auto unprojectAxis = [zoom](double rel_px, int32_t dim) noexcept -> int32_t {
        if (rel_px < 0.0) {
            return -1;
        }
        const int64_t max_px = (zoom * 32 * static_cast<int64_t>(dim)) / 128;
        if (rel_px >= static_cast<double>(max_px)) {
            return -1;
        }
        int64_t idx = std::clamp<int64_t>(
            static_cast<int64_t>((rel_px * 128.0) / static_cast<double>(zoom * 32)),
            0,
            static_cast<int64_t>(dim) - 1);
        while (idx > 0 && rel_px < static_cast<double>((zoom * 32 * idx) / 128)) {
            --idx;
        }
        while (idx + 1 < dim && rel_px >= static_cast<double>((zoom * 32 * (idx + 1)) / 128)) {
            ++idx;
        }
        return static_cast<int32_t>(idx);
    };
    const int32_t dx = unprojectAxis(static_cast<double>(x) - static_cast<double>(v.origin_x), v.map_dim_x);
    const int32_t dy = unprojectAxis(static_cast<double>(y) - static_cast<double>(v.origin_y), v.map_dim_y);
    if (dx < 0 || dy < 0) {
        return {};
    }
    return WorldCoord{v.window_x + dx, v.window_y + dy, v.window_z};
}

// 保护 ImGui 线程局部上下文，避免与宿主或其他插件互相干扰
struct ScopedImGuiContext {
    ImGuiContext* prev = nullptr;

    explicit ScopedImGuiContext(ImGuiContext* target) noexcept
        : prev(ImGui::GetCurrentContext()) {
        if (target != nullptr && target != prev) {
            ImGui::SetCurrentContext(target);
        }
    }

    ~ScopedImGuiContext() {
        if (ImGui::GetCurrentContext() != prev) {
            ImGui::SetCurrentContext(prev);
        }
    }

    ScopedImGuiContext(const ScopedImGuiContext&) = delete;
    ScopedImGuiContext& operator=(const ScopedImGuiContext&) = delete;
};

bool isDfcnReservedHotkey(const SDL_Event& event) noexcept {
    if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) {
        return false;
    }
    if ((event.key.keysym.mod & KMOD_SHIFT) == 0) {
        return false;
    }
    switch (event.key.keysym.sym) {
        case SDLK_F1:
        case SDLK_F5:
        case SDLK_F6:
        case SDLK_F8:
            return true;
        default:
            return false;
    }
}

bool hasNoModifierKeys(uint16_t mod) noexcept {
    return (mod & (KMOD_SHIFT | KMOD_CTRL | KMOD_ALT | KMOD_GUI)) == 0;
}

constexpr uint16_t kHotkeyModMask = KMOD_CTRL | KMOD_ALT | KMOD_SHIFT | KMOD_GUI;

bool isModifierOnlyKey(SDL_Keycode sym) noexcept {
    switch (sym) {
        case SDLK_LCTRL:
        case SDLK_RCTRL:
        case SDLK_LALT:
        case SDLK_RALT:
        case SDLK_LSHIFT:
        case SDLK_RSHIFT:
        case SDLK_LGUI:
        case SDLK_RGUI:
        case SDLK_CAPSLOCK:
        case SDLK_NUMLOCKCLEAR:
        case SDLK_MODE:
            return true;
        default:
            return false;
    }
}

bool sdlKeycodeToBaseName(SDL_Keycode sym, std::string& out_base, bool& out_is_fn) {
    out_is_fn = false;
    switch (sym) {
        case SDLK_F1:  out_base = "F1";  out_is_fn = true; return true;
        case SDLK_F2:  out_base = "F2";  out_is_fn = true; return true;
        case SDLK_F3:  out_base = "F3";  out_is_fn = true; return true;
        case SDLK_F4:  out_base = "F4";  out_is_fn = true; return true;
        case SDLK_F5:  out_base = "F5";  out_is_fn = true; return true;
        case SDLK_F6:  out_base = "F6";  out_is_fn = true; return true;
        case SDLK_F7:  out_base = "F7";  out_is_fn = true; return true;
        case SDLK_F8:  out_base = "F8";  out_is_fn = true; return true;
        case SDLK_F9:  out_base = "F9";  out_is_fn = true; return true;
        case SDLK_F10: out_base = "F10"; out_is_fn = true; return true;
        case SDLK_F11: out_base = "F11"; out_is_fn = true; return true;
        case SDLK_F12: out_base = "F12"; out_is_fn = true; return true;
        default:
            break;
    }
    if (sym >= SDLK_a && sym <= SDLK_z) {
        out_base.assign(1, static_cast<char>('A' + (sym - SDLK_a)));
        return true;
    }
    if (sym >= SDLK_0 && sym <= SDLK_9) {
        out_base.assign(1, static_cast<char>('0' + (sym - SDLK_0)));
        return true;
    }
    return false;
}

bool buildCanonicalChordFromKeyEvent(const SDL_Keysym& ks, std::string& out_chord) {
    out_chord.clear();
    const uint16_t mods = ks.mod & kHotkeyModMask;
    if ((mods & KMOD_GUI) != 0) {
        return false;
    }

    std::string base;
    bool is_fn = false;
    if (!sdlKeycodeToBaseName(ks.sym, base, is_fn)) {
        return false;
    }
    if (!is_fn && (mods & (KMOD_CTRL | KMOD_ALT)) == 0) {
        return false;
    }

    if ((mods & KMOD_CTRL) != 0) {
        out_chord += "Ctrl+";
    }
    if ((mods & KMOD_ALT) != 0) {
        out_chord += "Alt+";
    }
    if ((mods & KMOD_SHIFT) != 0) {
        out_chord += "Shift+";
    }
    out_chord += base;
    return true;
}

std::string buildCaptureCandidateChord(const SDL_Keysym& ks) {
    const uint16_t mods = ks.mod & kHotkeyModMask;
    std::string out;
    if ((mods & KMOD_CTRL) != 0) {
        out += "Ctrl+";
    }
    if ((mods & KMOD_ALT) != 0) {
        out += "Alt+";
    }
    if ((mods & KMOD_SHIFT) != 0) {
        out += "Shift+";
    }
    if ((mods & KMOD_GUI) != 0) {
        out += "Super+";
    }

    std::string base;
    bool is_fn = false;
    if (sdlKeycodeToBaseName(ks.sym, base, is_fn)) {
        out += base;
    } else {
        const char* name = SDL_GetKeyName(ks.sym);
        out += (name != nullptr && name[0] != '\0') ? name : "Unknown";
    }
    return out;
}

uint32_t mouseButtonMask(Uint8 button) noexcept {
    if (button >= 32) {
        return 0u;
    }
    return 1u << static_cast<uint32_t>(button);
}

bool driverUsesGlobalMouseState() noexcept {
    const char* driver = SDL_GetCurrentVideoDriver();
    if (driver == nullptr) {
        return false;
    }
    return std::strcmp(driver, "x11") == 0 ||
           std::strcmp(driver, "windows") == 0 ||
           std::strcmp(driver, "cocoa") == 0;
}

ImVec2 queryLogicalOrWindowSize(SDL_Window* window, SDL_Renderer* renderer) noexcept {
    int logical_w = 0;
    int logical_h = 0;
    if (renderer != nullptr) {
        SDL_RenderGetLogicalSize(renderer, &logical_w, &logical_h);
    }
    if (logical_w > 0 && logical_h > 0) {
        return ImVec2(static_cast<float>(logical_w), static_cast<float>(logical_h));
    }
    int win_w = 0;
    int win_h = 0;
    if (window != nullptr) {
        SDL_GetWindowSize(window, &win_w, &win_h);
    }
    if (win_w > 0 && win_h > 0) {
        return ImVec2(static_cast<float>(win_w), static_cast<float>(win_h));
    }
    return ImVec2(1024.0f, 768.0f);
}

} // namespace

struct UiFrontend::Impl {
    bool initialized = false;
    ImGuiContext* imgui_ctx = nullptr;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;

    std::string game_root_path;
    std::string hack_root_path;
    ModConfig config;

    I18nManager i18n;
    FontManager fonts;
    ThemePalette palette;
    IconAtlas icons;
    M1Hud hud;

    bool theme_dirty = false;
    bool font_rebuild_pending = false;
    bool assets_rebuild_pending = false;
    double last_local_render_us = 0.0;
    std::vector<UiCommand> pending_commands;

    ImVec2 last_mouse_pos{kOffscreenMouse, kOffscreenMouse};
    bool mouse_pos_updated_by_event = false;
    int last_global_mouse_x = 0;
    int last_global_mouse_y = 0;
    bool has_last_global_mouse = false;
    enum class KeyOwner : uint8_t { Game, Ui, Hotkey, TakeoverNav };
    struct HeldKey {
        SDL_Scancode scancode = SDL_SCANCODE_UNKNOWN;
        SDL_Keycode sym = SDLK_UNKNOWN;
        KeyOwner owner = KeyOwner::Game;
    };

    uint32_t ui_owned_buttons = 0;
    uint32_t takeover_owned_buttons = 0;
    uint32_t game_owned_buttons = 0;
    std::vector<HeldKey> held_keys;
    ImVec2 last_display_size{1024.0f, 768.0f};
    bool last_world_loaded = false;
    bool last_in_dwarfmode_default = false;
    bool last_ui_takeover_active = false;
    bool last_native_popup_active = false;
    bool last_in_fortress_mode = false;
    TakeoverScope last_takeover_scope = TakeoverScope::None;
    ViewportState last_viewport{};
    bool last_has_map_selection = false;
    std::shared_ptr<const Phase7ConstructionSnapshot> last_construction_snapshot;
    std::shared_ptr<const Phase8ZonesBurrowsSnapshot> last_zones_burrows_snapshot;

    // 接管模式地图画布键鼠拖拽状态
    bool map_left_down = false;
    ImVec2 map_left_down_pos{0.0f, 0.0f};
    bool map_left_dragged = false;
    bool map_middle_down = false;
    bool map_right_down = false;
    ImVec2 map_right_down_pos{0.0f, 0.0f};
    bool map_right_dragged = false;
    ImVec2 map_drag_last_pos{0.0f, 0.0f};
    float map_pan_accum_x = 0.0f;
    float map_pan_accum_y = 0.0f;

    // Phase 7 M6 / Phase 8 M7 地图框选拖拽与取消仲裁状态
    bool m6_drag_active = false;
    bool m6_drag_cancelled = false;
    bool m6_right_consumed_cancel = false;
    WorldCoord m6_drag_start{};
    WorldCoord m6_drag_end{};

    bool m7_drag_active = false;
    bool m7_drag_cancelled = false;
    bool m7_right_consumed_cancel = false;
    WorldCoord m7_drag_start{};
    WorldCoord m7_drag_end{};

    Impl() {
        held_keys.reserve(16);
    }

    void resetMapDragState() noexcept {
        takeover_owned_buttons = 0;
        map_left_down = false;
        map_left_dragged = false;
        map_middle_down = false;
        map_right_down = false;
        map_right_dragged = false;
        map_pan_accum_x = 0.0f;
        map_pan_accum_y = 0.0f;
        m6_drag_active = false;
        m6_drag_cancelled = false;
        m6_right_consumed_cancel = false;
        m6_drag_start = {};
        m6_drag_end = {};
        hud.clearM6DragState();
        m7_drag_active = false;
        m7_drag_cancelled = false;
        m7_right_consumed_cancel = false;
        m7_drag_start = {};
        m7_drag_end = {};
        hud.clearM7DragState();
    }

    bool hasMapButtonHeld() const noexcept {
        return map_left_down || map_middle_down || map_right_down;
    }

    bool hasCtrlOrShiftHeld() const noexcept {
        if ((SDL_GetModState() & (KMOD_CTRL | KMOD_SHIFT)) != 0) {
            return true;
        }
        for (const auto& hk : held_keys) {
            if (hk.sym == SDLK_LCTRL || hk.sym == SDLK_RCTRL ||
                hk.sym == SDLK_LSHIFT || hk.sym == SDLK_RSHIFT ||
                hk.scancode == SDL_SCANCODE_LCTRL || hk.scancode == SDL_SCANCODE_RCTRL ||
                hk.scancode == SDL_SCANCODE_LSHIFT || hk.scancode == SDL_SCANCODE_RSHIFT) {
                return true;
            }
        }
        return false;
    }

    bool handleTakeoverNavKey(const SDL_Keysym& ks, bool is_repeat) {
        const uint16_t mods = ks.mod & kHotkeyModMask;
        if ((mods & KMOD_GUI) != 0) {
            return false;
        }
        const bool has_ctrl_or_alt = (mods & (KMOD_CTRL | KMOD_ALT)) != 0;
        const bool has_shift = (mods & KMOD_SHIFT) != 0;

        // 无修饰 Space：暂停/继续（仅首次按下触发）
        if (ks.sym == SDLK_SPACE && mods == 0) {
            if (!is_repeat) {
                UiCommand cmd{};
                cmd.type = CommandType::TogglePause;
                pending_commands.push_back(std::move(cmd));
            }
            return true;
        }

        // 方向键或无 Ctrl/Alt 的 W/A/S/D（含长按连发 repeat）：平移地图
        if (!has_ctrl_or_alt) {
            const int32_t step = has_shift ? 8 : 2;
            int32_t dx = 0;
            int32_t dy = 0;
            switch (ks.sym) {
                case SDLK_UP:
                case SDLK_w:
                    dy = -step;
                    break;
                case SDLK_DOWN:
                case SDLK_s:
                    dy = step;
                    break;
                case SDLK_LEFT:
                case SDLK_a:
                    dx = -step;
                    break;
                case SDLK_RIGHT:
                case SDLK_d:
                    dx = step;
                    break;
                default:
                    break;
            }
            if (dx != 0 || dy != 0) {
                UiCommand cmd{};
                cmd.type = CommandType::PanCamera;
                cmd.pan_dx = dx;
                cmd.pan_dy = dy;
                pending_commands.push_back(std::move(cmd));
                return true;
            }
        }

        // Z 层切换：PageUp / Shift+, (<) / 无修饰 E -> +1；PageDown / Shift+. (>) / 无修饰 C -> -1
        if (!has_ctrl_or_alt) {
            int32_t dz = 0;
            if (ks.sym == SDLK_PAGEUP ||
                (ks.sym == SDLK_COMMA && has_shift) ||
                ks.sym == SDLK_LESS ||
                (ks.sym == SDLK_e && !has_shift)) {
                dz = 1;
            } else if (ks.sym == SDLK_PAGEDOWN ||
                       (ks.sym == SDLK_PERIOD && has_shift) ||
                       ks.sym == SDLK_GREATER ||
                       (ks.sym == SDLK_c && !has_shift)) {
                dz = -1;
            }
            if (dz != 0) {
                UiCommand cmd{};
                cmd.type = CommandType::StepZLevel;
                cmd.pan_dz = dz;
                pending_commands.push_back(std::move(cmd));
                return true;
            }
        }

        // 缩放：=/+ (+16)、- (-16)、无修饰 0 (重置 0)
        if (!has_ctrl_or_alt) {
            if (ks.sym == SDLK_EQUALS || ks.sym == SDLK_PLUS || ks.sym == SDLK_KP_PLUS) {
                UiCommand cmd{};
                cmd.type = CommandType::ZoomViewport;
                cmd.zoom_delta = 16;
                cmd.target_coord = logicalToWorldSafe(last_viewport, last_mouse_pos.x, last_mouse_pos.y);
                pending_commands.push_back(std::move(cmd));
                return true;
            }
            if (ks.sym == SDLK_MINUS || ks.sym == SDLK_KP_MINUS) {
                UiCommand cmd{};
                cmd.type = CommandType::ZoomViewport;
                cmd.zoom_delta = -16;
                cmd.target_coord = logicalToWorldSafe(last_viewport, last_mouse_pos.x, last_mouse_pos.y);
                pending_commands.push_back(std::move(cmd));
                return true;
            }
            if ((ks.sym == SDLK_0 || ks.sym == SDLK_KP_0) && !has_shift) {
                if (!is_repeat) {
                    UiCommand cmd{};
                    cmd.type = CommandType::ZoomViewport;
                    cmd.zoom_delta = 0;
                    cmd.target_coord = logicalToWorldSafe(last_viewport, last_mouse_pos.x, last_mouse_pos.y);
                    pending_commands.push_back(std::move(cmd));
                }
                return true;
            }
        }

        // Phase 7 M6 (B/V/M/R/1..7)、Phase 8 M7/M8 (P/Z/U/K) 与 Phase 9 M9 (N/T/Y/G/J/H/L) 快捷开闭
        if (!has_ctrl_or_alt && !has_shift && !is_repeat && config.hud_visible && last_world_loaded) {
            if (ks.sym == SDLK_b) {
                hud.toggleM6Tab(M6Tab::Designation);
                return true;
            }
            if (ks.sym == SDLK_v) {
                hud.toggleM6Tab(M6Tab::Blueprint);
                return true;
            }
            if (ks.sym == SDLK_m) {
                hud.toggleM6Tab(M6Tab::Mechanisms);
                return true;
            }
            if (ks.sym == SDLK_p) {
                hud.toggleM7Tab(M7Tab::Stockpiles);
                return true;
            }
            if (ks.sym == SDLK_z) {
                hud.toggleM7Tab(M7Tab::Zones);
                return true;
            }
            if (ks.sym == SDLK_u) {
                hud.toggleM7Tab(M7Tab::Burrows);
                return true;
            }
            if (ks.sym == SDLK_k) {
                hud.setStocksOpen(!hud.isStocksOpen());
                return true;
            }
            if (ks.sym == SDLK_n) {
                hud.toggleM9Tab(M9Tab::Nobles);
                return true;
            }
            if (ks.sym == SDLK_t) {
                hud.toggleM9Tab(M9Tab::Trade);
                return true;
            }
            if (ks.sym == SDLK_y) {
                hud.toggleM9Tab(M9Tab::Diplomacy);
                return true;
            }
            if (ks.sym == SDLK_g) {
                hud.toggleM9Tab(M9Tab::Missions);
                return true;
            }
            if (ks.sym == SDLK_j) {
                hud.toggleM9Tab(M9Tab::Justice);
                return true;
            }
            if (ks.sym == SDLK_h) {
                hud.toggleM9Tab(M9Tab::Artifacts);
                return true;
            }
            if (ks.sym == SDLK_l) {
                hud.toggleM9Tab(M9Tab::Logs);
                return true;
            }
            if (ks.sym == SDLK_r && hud.isM6BlueprintToolActive()) {
                hud.rotateM6Blueprint();
                return true;
            }
            if (ks.sym >= SDLK_1 && ks.sym <= SDLK_7 &&
                (hud.isM6DesignationToolActive() ||
                 (hud.isM6DrawerOpen() && hud.m6ActiveTab() == M6Tab::Designation))) {
                hud.setM6DesignationPriority(1 + static_cast<int32_t>(ks.sym - SDLK_1));
                return true;
            }
        }

        return false;
    }

    std::vector<HeldKey>::iterator findHeldKey(const SDL_Keysym& ks) noexcept {
        for (auto it = held_keys.begin(); it != held_keys.end(); ++it) {
            if (ks.scancode != SDL_SCANCODE_UNKNOWN && it->scancode != SDL_SCANCODE_UNKNOWN) {
                if (it->scancode == ks.scancode) {
                    return it;
                }
            } else if (ks.sym != SDLK_UNKNOWN && it->sym == ks.sym) {
                return it;
            }
        }
        return held_keys.end();
    }

    void recordHeldKey(const SDL_Keysym& ks, KeyOwner owner) {
        if (ks.scancode == SDL_SCANCODE_UNKNOWN && ks.sym == SDLK_UNKNOWN) {
            return;
        }
        if (auto it = findHeldKey(ks); it != held_keys.end()) {
            it->scancode = ks.scancode;
            it->sym = ks.sym;
            it->owner = owner;
            return;
        }
        held_keys.push_back(HeldKey{ks.scancode, ks.sym, owner});
    }

    bool pointHitsHud(const ImVec2& pos) const noexcept {
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            return true;
        }
        return hud.hitTest(pos.x, pos.y);
    }

    void enqueueSaveConfig() {
        UiCommand cmd{};
        cmd.type = CommandType::SaveConfig;
        cmd.config_payload = config;
        pending_commands.push_back(std::move(cmd));
    }

    void shutdownInternal(bool destroy_renderer_resources) {
        if (!initialized) {
            return;
        }

        ImGuiContext* prev_ctx = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(imgui_ctx);

        icons.shutdown(destroy_renderer_resources);
        if (destroy_renderer_resources) {
            ImGui_ImplSDLRenderer2_Shutdown();
        } else {
            // 宿主已先行销毁旧 SDL_Renderer 时，所有归属于该 renderer 的 SDL_Texture（含 FontTexture）
            // 均已被 SDL 释放；此处按 imgui_impl_sdlrenderer2.cpp:87-99 的精确生命周期只解绑状态并释放
            // BackendRendererUserData，跳过 ImGui_ImplSDLRenderer2_DestroyDeviceObjects() 防止二次释放。
            ImGuiIO& io = ImGui::GetIO();
            if (io.BackendRendererUserData != nullptr) {
                if (io.Fonts != nullptr) {
                    io.Fonts->SetTexID(0);
                }
                ImGui::MemFree(io.BackendRendererUserData);
                io.BackendRendererName = nullptr;
                io.BackendRendererUserData = nullptr;
                io.BackendFlags &= ~ImGuiBackendFlags_RendererHasVtxOffset;
            }
        }
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext(imgui_ctx);

        ImGui::SetCurrentContext(prev_ctx == imgui_ctx ? nullptr : prev_ctx);

        imgui_ctx = nullptr;
        window = nullptr;
        renderer = nullptr;
        theme_dirty = false;
        font_rebuild_pending = false;
        assets_rebuild_pending = false;
        pending_commands.clear();
        last_mouse_pos = ImVec2(kOffscreenMouse, kOffscreenMouse);
        mouse_pos_updated_by_event = false;
        has_last_global_mouse = false;
        ui_owned_buttons = 0;
        takeover_owned_buttons = 0;
        game_owned_buttons = 0;
        held_keys.clear();
        last_world_loaded = false;
        last_in_dwarfmode_default = false;
        last_ui_takeover_active = false;
        last_native_popup_active = false;
        last_in_fortress_mode = false;
        last_takeover_scope = TakeoverScope::None;
        last_viewport = ViewportState{};
        last_has_map_selection = false;
        last_construction_snapshot.reset();
        last_zones_burrows_snapshot.reset();
        resetMapDragState();
        hud.setHoveredMapTile({});
        hud.setSystemMenuOpen(false);
        hud.closeM6All();
        hud.closeM7All();
        hud.closeM8All();
        hud.closeM9();
        hud.resetLifecycleState();
        hud.cancelHotkeyCapture();
        initialized = false;
    }
};

UiFrontend::UiFrontend()
    : impl_(new Impl()) {}

UiFrontend::~UiFrontend() {
    shutdown();
    delete impl_;
    impl_ = nullptr;
}

bool UiFrontend::init(SDL_Window* window,
                      SDL_Renderer* renderer,
                      const std::string& game_root_path,
                      const std::string& hack_root_path,
                      const ModConfig& initial_config) {
    if (impl_ == nullptr || window == nullptr || renderer == nullptr) {
        return false;
    }
    if (impl_->initialized) {
        shutdown();
    }

    impl_->window = window;
    impl_->renderer = renderer;
    impl_->game_root_path = game_root_path;
    impl_->hack_root_path = hack_root_path;
    impl_->config = initial_config;
    impl_->config.ui_scale = FontManager::clampScale(initial_config.ui_scale);
    impl_->hud.syncScaleDraft(impl_->config.ui_scale);
    impl_->last_display_size = queryLogicalOrWindowSize(window, renderer);

    // 1. 加载三层词库（仅在 init 阶段执行一次，绝不在渲染帧循环阻塞）
    impl_->i18n.loadAll(game_root_path, hack_root_path, impl_->config.custom_glossary_path);
    impl_->i18n.setUiLanguage(impl_->config.ui_language);

    // 2. 创建独立 ImGui 上下文并绑定 SDL2 + SDL_Renderer2 后端
    ImGuiContext* prev_ctx = ImGui::GetCurrentContext();
    impl_->imgui_ctx = ImGui::CreateContext();
    if (impl_->imgui_ctx == nullptr) {
        impl_->window = nullptr;
        impl_->renderer = nullptr;
        ImGui::SetCurrentContext(prev_ctx);
        return false;
    }
    ImGui::SetCurrentContext(impl_->imgui_ctx);

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    if (!ImGui_ImplSDL2_InitForSDLRenderer(window, renderer)) {
        ImGui::DestroyContext(impl_->imgui_ctx);
        impl_->imgui_ctx = nullptr;
        impl_->window = nullptr;
        impl_->renderer = nullptr;
        ImGui::SetCurrentContext(prev_ctx);
        return false;
    }

    if (!ImGui_ImplSDLRenderer2_Init(renderer)) {
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext(impl_->imgui_ctx);
        impl_->imgui_ctx = nullptr;
        impl_->window = nullptr;
        impl_->renderer = nullptr;
        ImGui::SetCurrentContext(prev_ctx);
        return false;
    }

    // 3. 构建中英文字体图集与纹理（FreeType LightHinting），失败则完整回滚
    if (!impl_->fonts.rebuild(impl_->config.ui_scale,
                              impl_->config.custom_font_path,
                              impl_->i18n.dfcnRuntimeDir(),
                              true)) {
        ImGui_ImplSDLRenderer2_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext(impl_->imgui_ctx);
        impl_->imgui_ctx = nullptr;
        impl_->window = nullptr;
        impl_->renderer = nullptr;
        ImGui::SetCurrentContext(prev_ctx);
        return false;
    }

    // 4. 加载图标图集与标题主图（资源缺失时不阻塞初始化，自动降级为内置矢量占位）
    impl_->icons.init(renderer, game_root_path, hack_root_path);

    // 5. 应用主题并同步羊皮纸肌理纹理、复位输入归属状态
    impl_->palette = applyTheme(impl_->config.theme, impl_->config.ui_scale);
    impl_->palette.parchment_tex = impl_->icons.parchmentTexture();
    impl_->theme_dirty = false;
    impl_->font_rebuild_pending = false;
    impl_->assets_rebuild_pending = false;
    impl_->pending_commands.clear();
    impl_->last_mouse_pos = ImVec2(kOffscreenMouse, kOffscreenMouse);
    impl_->mouse_pos_updated_by_event = false;
    impl_->has_last_global_mouse = false;
    impl_->ui_owned_buttons = 0;
    impl_->takeover_owned_buttons = 0;
    impl_->game_owned_buttons = 0;
    impl_->held_keys.clear();
    impl_->last_world_loaded = false;
    impl_->last_in_dwarfmode_default = false;
    impl_->last_ui_takeover_active = false;
    impl_->last_native_popup_active = false;
    impl_->last_in_fortress_mode = false;
    impl_->last_takeover_scope = TakeoverScope::None;
    impl_->last_viewport = ViewportState{};
    impl_->last_has_map_selection = false;
    impl_->last_construction_snapshot.reset();
    impl_->last_zones_burrows_snapshot.reset();
    impl_->resetMapDragState();
    impl_->hud.setHoveredMapTile({});
    impl_->hud.setSystemMenuOpen(false);
    impl_->hud.closeM6All();
    impl_->hud.closeM7All();
    impl_->hud.closeM8All();
    impl_->hud.closeM9();
    impl_->hud.resetLifecycleState();
    impl_->initialized = true;

    ImGui::SetCurrentContext(prev_ctx);
    return true;
}

void UiFrontend::shutdown() {
    if (impl_ != nullptr) {
        impl_->shutdownInternal(true);
    }
}

void UiFrontend::shutdownDetached() {
    if (impl_ != nullptr) {
        impl_->shutdownInternal(false);
    }
}

bool UiFrontend::processSdlEvent(const SDL_Event& event) {
    if (impl_ == nullptr || !impl_->initialized) {
        return false;
    }
    if (event.type == SDL_RENDER_DEVICE_RESET) {
        impl_->assets_rebuild_pending = true;
        impl_->font_rebuild_pending = true;
        return false;
    }
    if (impl_->last_native_popup_active) {
        return false;
    }

    ScopedImGuiContext ctx_guard(impl_->imgui_ctx);
    ImGuiIO& io = ImGui::GetIO();
    const bool in_lifecycle = (impl_->last_takeover_scope == TakeoverScope::SystemLifecycle);

    switch (event.type) {
        case SDL_QUIT:
            return false;

        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_LEAVE) {
                impl_->last_mouse_pos = ImVec2(kOffscreenMouse, kOffscreenMouse);
                impl_->hud.setHoveredMapTile({});
            }
            ImGui_ImplSDL2_ProcessEvent(&event);
            return false;

        case SDL_MOUSEMOTION: {
            const ImVec2 pos(static_cast<float>(event.motion.x), static_cast<float>(event.motion.y));
            impl_->last_mouse_pos = pos;
            impl_->mouse_pos_updated_by_event = true;

            if (in_lifecycle) {
                if (SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE) {
                    SDL_ShowCursor(SDL_ENABLE);
                }
                impl_->hud.setHoveredMapTile({});
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }

            if (impl_->last_ui_takeover_active) {
                if (SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE) {
                    SDL_ShowCursor(SDL_ENABLE);
                }
                if (impl_->ui_owned_buttons != 0) {
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    impl_->hud.setHoveredMapTile({});
                    return true;
                }
                if (impl_->hasMapButtonHeld()) {
                    const WorldCoord cur_tile = logicalToWorldSafe(impl_->last_viewport, pos.x, pos.y);
                    impl_->hud.setHoveredMapTile(cur_tile);
                    if (impl_->m6_drag_active && cur_tile.valid()) {
                        impl_->m6_drag_end = cur_tile;
                        impl_->hud.setM6DragState(true, impl_->m6_drag_start, impl_->m6_drag_end);
                    }
                    if (impl_->m7_drag_active && cur_tile.valid()) {
                        impl_->m7_drag_end = cur_tile;
                        impl_->hud.setM7DragState(true, impl_->m7_drag_start, impl_->m7_drag_end);
                    }
                    if (impl_->map_left_down && !impl_->map_left_dragged) {
                        if (std::hypot(pos.x - impl_->map_left_down_pos.x, pos.y - impl_->map_left_down_pos.y) >=
                            kMapClickDragThresholdPx) {
                            impl_->map_left_dragged = true;
                        }
                    }
                    if (impl_->map_right_down && !impl_->map_right_dragged) {
                        if (std::hypot(pos.x - impl_->map_right_down_pos.x, pos.y - impl_->map_right_down_pos.y) >=
                            kMapClickDragThresholdPx) {
                            impl_->map_right_dragged = true;
                        }
                    }
                    if (impl_->map_middle_down || impl_->map_right_dragged) {
                        impl_->map_pan_accum_x += (pos.x - impl_->map_drag_last_pos.x);
                        impl_->map_pan_accum_y += (pos.y - impl_->map_drag_last_pos.y);
                        impl_->map_drag_last_pos = pos;

                        const float tile_px = std::max(
                            1.0f,
                            static_cast<float>((impl_->last_viewport.viewport_zoom_factor * 32) / 128));
                        const int32_t step_x = static_cast<int32_t>(std::trunc(impl_->map_pan_accum_x / tile_px));
                        const int32_t step_y = static_cast<int32_t>(std::trunc(impl_->map_pan_accum_y / tile_px));
                        if (step_x != 0 || step_y != 0) {
                            impl_->map_pan_accum_x -= static_cast<float>(step_x) * tile_px;
                            impl_->map_pan_accum_y -= static_cast<float>(step_y) * tile_px;
                            UiCommand cmd{};
                            cmd.type = CommandType::PanCamera;
                            cmd.pan_dx = -step_x;
                            cmd.pan_dy = -step_y;
                            impl_->pending_commands.push_back(std::move(cmd));
                        }
                    }
                    return true;
                }

                ImGui_ImplSDL2_ProcessEvent(&event);
                if (impl_->pointHitsHud(pos)) {
                    impl_->hud.setHoveredMapTile({});
                } else {
                    impl_->hud.setHoveredMapTile(logicalToWorldSafe(impl_->last_viewport, pos.x, pos.y));
                }
                return true;
            }

            ImGui_ImplSDL2_ProcessEvent(&event);
            if (impl_->game_owned_buttons != 0) {
                return false;
            }
            if (impl_->ui_owned_buttons != 0) {
                return true;
            }
            return impl_->pointHitsHud(pos);
        }

        case SDL_MOUSEBUTTONDOWN: {
            const ImVec2 pos(static_cast<float>(event.button.x), static_cast<float>(event.button.y));
            impl_->last_mouse_pos = pos;
            impl_->mouse_pos_updated_by_event = true;
            const uint32_t mask = mouseButtonMask(event.button.button);

            if (in_lifecycle) {
                io.AddMousePosEvent(pos.x, pos.y);
                impl_->ui_owned_buttons |= mask;
                impl_->game_owned_buttons &= ~mask;
                impl_->takeover_owned_buttons &= ~mask;
                impl_->hud.setHoveredMapTile({});
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }

            if (impl_->last_ui_takeover_active) {
                const bool ui_capture = !impl_->hasMapButtonHeld() &&
                                        ((impl_->ui_owned_buttons != 0) || impl_->pointHitsHud(pos));
                if (ui_capture) {
                    io.AddMousePosEvent(pos.x, pos.y);
                    impl_->ui_owned_buttons |= mask;
                    impl_->game_owned_buttons &= ~mask;
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    impl_->hud.setHoveredMapTile({});
                    return true;
                }

                impl_->takeover_owned_buttons |= mask;
                impl_->game_owned_buttons &= ~mask;
                const WorldCoord clicked_tile = logicalToWorldSafe(impl_->last_viewport, pos.x, pos.y);
                impl_->hud.setHoveredMapTile(clicked_tile);
                if (event.button.button == SDL_BUTTON_LEFT) {
                    impl_->map_left_down = true;
                    impl_->map_left_down_pos = pos;
                    impl_->map_left_dragged = false;
                    impl_->m6_drag_cancelled = false;
                    impl_->m7_drag_cancelled = false;
                    if (!impl_->hud.isM6MaterialPickerOpen() && impl_->hud.hasActiveM6Tool() && clicked_tile.valid()) {
                        impl_->m6_drag_active = true;
                        impl_->m6_drag_start = clicked_tile;
                        impl_->m6_drag_end = clicked_tile;
                        impl_->hud.setM6DragState(true, clicked_tile, clicked_tile);
                    } else if (impl_->hud.hasActiveM7Tool() && clicked_tile.valid()) {
                        impl_->m7_drag_active = true;
                        impl_->m7_drag_start = clicked_tile;
                        impl_->m7_drag_end = clicked_tile;
                        impl_->hud.setM7DragState(true, clicked_tile, clicked_tile);
                    }
                } else if (event.button.button == SDL_BUTTON_MIDDLE) {
                    impl_->map_middle_down = true;
                    impl_->map_drag_last_pos = pos;
                    impl_->map_pan_accum_x = 0.0f;
                    impl_->map_pan_accum_y = 0.0f;
                } else if (event.button.button == SDL_BUTTON_RIGHT) {
                    impl_->map_right_down = true;
                    impl_->map_right_down_pos = pos;
                    impl_->map_right_dragged = false;
                    impl_->map_drag_last_pos = pos;
                    impl_->map_pan_accum_x = 0.0f;
                    impl_->map_pan_accum_y = 0.0f;
                    impl_->m6_right_consumed_cancel = false;
                    impl_->m7_right_consumed_cancel = false;
                    if (impl_->m6_drag_active) {
                        impl_->m6_drag_active = false;
                        impl_->m6_drag_cancelled = true;
                        impl_->m6_right_consumed_cancel = true;
                        impl_->hud.clearM6DragState();
                    } else if (impl_->m7_drag_active) {
                        impl_->m7_drag_active = false;
                        impl_->m7_drag_cancelled = true;
                        impl_->m7_right_consumed_cancel = true;
                        impl_->hud.clearM7DragState();
                    }
                }
                return true;
            }

            io.AddMousePosEvent(pos.x, pos.y);
            const bool capture = (impl_->game_owned_buttons == 0) &&
                                 ((impl_->ui_owned_buttons != 0) || impl_->pointHitsHud(pos));
            if (capture) {
                impl_->ui_owned_buttons |= mask;
                impl_->game_owned_buttons &= ~mask;
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }

            impl_->game_owned_buttons |= mask;
            impl_->ui_owned_buttons &= ~mask;
            return false;
        }

        case SDL_MOUSEBUTTONUP: {
            const ImVec2 pos(static_cast<float>(event.button.x), static_cast<float>(event.button.y));
            impl_->last_mouse_pos = pos;
            impl_->mouse_pos_updated_by_event = true;
            const uint32_t mask = mouseButtonMask(event.button.button);

            if (in_lifecycle) {
                io.AddMousePosEvent(pos.x, pos.y);
                impl_->ui_owned_buttons &= ~mask;
                impl_->game_owned_buttons &= ~mask;
                impl_->takeover_owned_buttons &= ~mask;
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }

            if (impl_->last_ui_takeover_active) {
                if ((impl_->game_owned_buttons & mask) != 0) {
                    impl_->game_owned_buttons &= ~mask;
                    return false;
                }
                if ((impl_->ui_owned_buttons & mask) != 0) {
                    io.AddMousePosEvent(pos.x, pos.y);
                    impl_->ui_owned_buttons &= ~mask;
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    return true;
                }
                if ((impl_->takeover_owned_buttons & mask) == 0) {
                    return false;
                }
                impl_->takeover_owned_buttons &= ~mask;
                if (event.button.button == SDL_BUTTON_LEFT && impl_->map_left_down) {
                    const bool was_click = !impl_->map_left_dragged &&
                        std::hypot(pos.x - impl_->map_left_down_pos.x, pos.y - impl_->map_left_down_pos.y) <
                            kMapClickDragThresholdPx;
                    impl_->map_left_down = false;
                    impl_->map_left_dragged = false;
                    if (impl_->m6_drag_active) {
                        const WorldCoord cur = logicalToWorldSafe(impl_->last_viewport, pos.x, pos.y);
                        if (cur.valid()) {
                            impl_->m6_drag_end = cur;
                        }
                        const WorldCoord a = impl_->m6_drag_start;
                        const WorldCoord b = impl_->m6_drag_end.valid() ? impl_->m6_drag_end : a;
                        impl_->m6_drag_active = false;
                        impl_->hud.clearM6DragState();
                        impl_->hud.commitM6MapAction(a, b, impl_->last_construction_snapshot, impl_->pending_commands);
                    } else if (impl_->m6_drag_cancelled) {
                        impl_->m6_drag_cancelled = false;
                    } else if (impl_->m7_drag_active) {
                        const WorldCoord cur = logicalToWorldSafe(impl_->last_viewport, pos.x, pos.y);
                        if (cur.valid()) {
                            impl_->m7_drag_end = cur;
                        }
                        const WorldCoord a = impl_->m7_drag_start;
                        const WorldCoord b = impl_->m7_drag_end.valid() ? impl_->m7_drag_end : a;
                        impl_->m7_drag_active = false;
                        impl_->hud.clearM7DragState();
                        impl_->hud.commitM7MapAction(a, b, impl_->last_zones_burrows_snapshot, impl_->pending_commands);
                    } else if (impl_->m7_drag_cancelled) {
                        impl_->m7_drag_cancelled = false;
                    } else if (impl_->hud.isM6MaterialPickerOpen()) {
                        // 选材弹窗开启时点击地图空白区不触发 SelectMapTile
                    } else if (was_click) {
                        const WorldCoord coord = logicalToWorldSafe(impl_->last_viewport, pos.x, pos.y);
                        if (coord.valid()) {
                            UiCommand cmd{};
                            cmd.type = CommandType::SelectMapTile;
                            cmd.target_coord = coord;
                            impl_->pending_commands.push_back(std::move(cmd));
                        }
                    }
                } else if (event.button.button == SDL_BUTTON_MIDDLE && impl_->map_middle_down) {
                    impl_->map_middle_down = false;
                    impl_->map_pan_accum_x = 0.0f;
                    impl_->map_pan_accum_y = 0.0f;
                } else if (event.button.button == SDL_BUTTON_RIGHT && impl_->map_right_down) {
                    const bool was_click = !impl_->map_right_dragged &&
                        std::hypot(pos.x - impl_->map_right_down_pos.x, pos.y - impl_->map_right_down_pos.y) <
                            kMapClickDragThresholdPx;
                    impl_->map_right_down = false;
                    impl_->map_right_dragged = false;
                    impl_->map_pan_accum_x = 0.0f;
                    impl_->map_pan_accum_y = 0.0f;
                    if (impl_->m6_right_consumed_cancel || impl_->m7_right_consumed_cancel) {
                        impl_->m6_right_consumed_cancel = false;
                        impl_->m7_right_consumed_cancel = false;
                    } else if (was_click) {
                        if (impl_->hud.isSystemMenuOpen()) {
                            impl_->hud.setSystemMenuOpen(false);
                        } else if (impl_->hud.isSettingsOpen()) {
                            impl_->hud.setSettingsOpen(false);
                        } else if (impl_->hud.isM6MaterialPickerOpen()) {
                            impl_->hud.closeM6MaterialPicker();
                        } else if (impl_->m6_drag_active) {
                            impl_->m6_drag_active = false;
                            impl_->m6_drag_cancelled = true;
                            impl_->hud.clearM6DragState();
                        } else if (impl_->m7_drag_active) {
                            impl_->m7_drag_active = false;
                            impl_->m7_drag_cancelled = true;
                            impl_->hud.clearM7DragState();
                        } else if (impl_->hud.hasActiveM6Tool()) {
                            impl_->hud.clearActiveM6Tool();
                        } else if (impl_->hud.hasActiveM7Tool()) {
                            impl_->hud.clearActiveM7Tool();
                        } else if (impl_->hud.isM6DrawerOpen()) {
                            impl_->hud.closeM6Drawer();
                        } else if (impl_->hud.isM7DrawerOpen()) {
                            impl_->hud.closeM7Drawer();
                        } else if (impl_->hud.hasActiveM8Inspector()) {
                            impl_->hud.closeM8Inspectors();
                        } else if (impl_->hud.hasActiveMainPanel()) {
                            impl_->hud.closeAllMainPanels();
                        } else if (impl_->last_has_map_selection) {
                            UiCommand cmd{};
                            cmd.type = CommandType::ClearMapSelection;
                            impl_->pending_commands.push_back(std::move(cmd));
                            impl_->last_has_map_selection = false;
                        }
                    }
                }
                impl_->game_owned_buttons &= ~mask;
                return true;
            }

            io.AddMousePosEvent(pos.x, pos.y);
            if ((impl_->ui_owned_buttons & mask) != 0) {
                impl_->ui_owned_buttons &= ~mask;
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }
            if ((impl_->game_owned_buttons & mask) != 0) {
                impl_->game_owned_buttons &= ~mask;
                return false;
            }
            return false;
        }

        case SDL_MOUSEWHEEL: {
            if (event.wheel.mouseX > 0 || event.wheel.mouseY > 0) {
                impl_->last_mouse_pos = ImVec2(static_cast<float>(event.wheel.mouseX),
                                               static_cast<float>(event.wheel.mouseY));
                impl_->mouse_pos_updated_by_event = true;
            }
            if (in_lifecycle) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }
            if (impl_->last_ui_takeover_active) {
                if (impl_->ui_owned_buttons != 0 || impl_->pointHitsHud(impl_->last_mouse_pos)) {
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    return true;
                }
                const float raw_wy = (std::fabs(event.wheel.preciseY) > 1e-4f)
                    ? event.wheel.preciseY
                    : static_cast<float>(event.wheel.y);
                int32_t wy = (raw_wy > 0.0f)
                    ? std::max<int32_t>(1, static_cast<int32_t>(std::lround(raw_wy)))
                    : (raw_wy < 0.0f ? std::min<int32_t>(-1, static_cast<int32_t>(std::lround(raw_wy))) : 0);
                wy = std::clamp<int32_t>(wy, -4, 4);
                if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                    wy = -wy;
                }
                if (wy != 0) {
                    if (impl_->hasCtrlOrShiftHeld()) {
                        UiCommand cmd{};
                        cmd.type = CommandType::StepZLevel;
                        cmd.pan_dz = (wy > 0) ? 1 : -1;
                        impl_->pending_commands.push_back(std::move(cmd));
                    } else {
                        UiCommand cmd{};
                        cmd.type = CommandType::ZoomViewport;
                        cmd.zoom_delta = wy * 16;
                        cmd.target_coord = logicalToWorldSafe(
                            impl_->last_viewport, impl_->last_mouse_pos.x, impl_->last_mouse_pos.y);
                        impl_->pending_commands.push_back(std::move(cmd));
                    }
                }
                return true;
            }

            const bool capture = (impl_->game_owned_buttons == 0) &&
                                 (impl_->ui_owned_buttons != 0 || impl_->pointHitsHud(impl_->last_mouse_pos));
            if (capture) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }
            return false;
        }

        case SDL_KEYDOWN: {
            const SDL_Keysym& ks = event.key.keysym;

            if (in_lifecycle) {
                if (isDfcnReservedHotkey(event)) {
                    if (event.key.repeat == 0) {
                        if (impl_->hud.isCapturingHotkey()) {
                            impl_->hud.notifyRejectedHotkeyCapture(
                                uiText(impl_->i18n,
                                       "已拒绝：Shift+F1/F5/F6/F8 为 DFCN 汉化保留热键",
                                       "Rejected: Shift+F1/F5/F6/F8 are reserved for DFCN"));
                        }
                        impl_->recordHeldKey(ks, Impl::KeyOwner::Game);
                    }
                    return false;
                }
                if (event.key.repeat == 0) {
                    if (impl_->hud.isCapturingHotkey()) {
                        impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                        if (isModifierOnlyKey(ks.sym)) {
                            return true;
                        }
                        if (ks.sym == SDLK_ESCAPE) {
                            impl_->hud.cancelHotkeyCapture();
                            return true;
                        }
                        const uint16_t mods = ks.mod & kHotkeyModMask;
                        if ((ks.sym == SDLK_BACKSPACE || ks.sym == SDLK_DELETE) && mods == 0) {
                            if (impl_->hud.applyCapturedHotkeyChord("", impl_->config, impl_->i18n.isEnglishUi())) {
                                impl_->enqueueSaveConfig();
                            }
                            return true;
                        }
                        const std::string candidate = buildCaptureCandidateChord(ks);
                        if (impl_->hud.applyCapturedHotkeyChord(candidate, impl_->config, impl_->i18n.isEnglishUi())) {
                            impl_->enqueueSaveConfig();
                        }
                        return true;
                    }
                    if (ks.sym == SDLK_ESCAPE && hasNoModifierKeys(ks.mod) && !io.WantTextInput &&
                        impl_->hud.isSettingsOpen()) {
                        impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                        impl_->hud.setSettingsOpen(false);
                        return true;
                    }
                    impl_->recordHeldKey(ks, Impl::KeyOwner::Ui);
                } else if (auto it = impl_->findHeldKey(ks); it != impl_->held_keys.end()) {
                    if (it->owner == Impl::KeyOwner::Game) {
                        return false;
                    }
                    if (it->owner == Impl::KeyOwner::Hotkey) {
                        return true;
                    }
                }
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }

            if (event.key.repeat == 0) {
                // 1. 显式放行 DFCN 保留热键（Shift + F1/F5/F6/F8），归属原版，绝不进 ImGui
                if (isDfcnReservedHotkey(event)) {
                    if (impl_->hud.isCapturingHotkey()) {
                        impl_->hud.notifyRejectedHotkeyCapture(
                            uiText(impl_->i18n,
                                   "已拒绝：Shift+F1/F5/F6/F8 为 DFCN 汉化保留热键",
                                   "Rejected: Shift+F1/F5/F6/F8 are reserved for DFCN"));
                    }
                    impl_->recordHeldKey(ks, Impl::KeyOwner::Game);
                    return false;
                }

                // 2. 设置抽屉交互式热键录制拦截
                if (impl_->hud.isCapturingHotkey()) {
                    impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                    if (isModifierOnlyKey(ks.sym)) {
                        return true;
                    }
                    if (ks.sym == SDLK_ESCAPE) {
                        impl_->hud.cancelHotkeyCapture();
                        return true;
                    }
                    const uint16_t mods = ks.mod & kHotkeyModMask;
                    if ((ks.sym == SDLK_BACKSPACE || ks.sym == SDLK_DELETE) && mods == 0) {
                        if (impl_->hud.applyCapturedHotkeyChord("", impl_->config, impl_->i18n.isEnglishUi())) {
                            impl_->enqueueSaveConfig();
                        }
                        return true;
                    }
                    const std::string candidate = buildCaptureCandidateChord(ks);
                    if (impl_->hud.applyCapturedHotkeyChord(candidate, impl_->config, impl_->i18n.isEnglishUi())) {
                        impl_->enqueueSaveConfig();
                    }
                    return true;
                }

                // 3. 可配置全局与模块热键匹配
                std::string chord;
                if (buildCanonicalChordFromKeyEvent(ks, chord)) {
                    HotkeyAction matched_action = HotkeyAction::ToggleHud;
                    bool matched = false;
                    for (HotkeyAction action : kAllHotkeyActions) {
                        if (impl_->config.hotkeys.get(action) == chord) {
                            matched_action = action;
                            matched = true;
                            break;
                        }
                    }
                    if (matched && (!io.WantTextInput || isFunctionKeyChord(chord))) {
                        switch (matched_action) {
                            case HotkeyAction::ToggleHud:
                                impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                                impl_->config.hud_visible = !impl_->config.hud_visible;
                                if (!impl_->config.hud_visible) {
                                    impl_->hud.setSettingsOpen(false);
                                    impl_->hud.setSystemMenuOpen(false);
                                    impl_->hud.cancelHotkeyCapture();
                                    impl_->hud.closeAllMainPanels();
                                    impl_->hud.closeM6All();
                                    impl_->hud.closeM7All();
                                    impl_->hud.closeM8All();
                                    impl_->resetMapDragState();
                                    impl_->hud.closePreview();
                                    impl_->hud.setOverlayOpen(false);
                                    if (impl_->last_ui_takeover_active) {
                                        impl_->hud.clearInteractiveRects();
                                    } else {
                                        impl_->hud.resetInteractiveRectsToWakeCapsule(
                                            impl_->last_display_size,
                                            FontManager::clampScale(impl_->config.ui_scale),
                                            impl_->config.hotkeys.toggle_hud,
                                            impl_->i18n.isEnglishUi());
                                    }
                                }
                                impl_->enqueueSaveConfig();
                                return true;

                            case HotkeyAction::ToggleGlossary:
                                impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                                impl_->config.glossary_mode =
                                    (impl_->config.glossary_mode == GlossaryMode::GlossaryLookup)
                                        ? GlossaryMode::Original
                                        : GlossaryMode::GlossaryLookup;
                                impl_->enqueueSaveConfig();
                                return true;

                            case HotkeyAction::ToggleLabor:
                            case HotkeyAction::ToggleOrders:
                            case HotkeyAction::ToggleMilitary:
                            case HotkeyAction::ToggleOverlay:
                                if (impl_->config.hud_visible &&
                                    impl_->last_world_loaded &&
                                    (impl_->last_ui_takeover_active || impl_->last_in_dwarfmode_default)) {
                                    impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                                    if (matched_action == HotkeyAction::ToggleLabor) {
                                        impl_->hud.setLaborMatrixOpen(!impl_->hud.isLaborMatrixOpen());
                                    } else if (matched_action == HotkeyAction::ToggleOrders) {
                                        impl_->hud.setWorkOrdersOpen(!impl_->hud.isWorkOrdersOpen());
                                    } else if (matched_action == HotkeyAction::ToggleMilitary) {
                                        impl_->hud.setMilitaryOpen(!impl_->hud.isMilitaryOpen());
                                    } else {
                                        const bool next = !impl_->hud.isOverlayOpen();
                                        impl_->hud.setOverlayOpen(next);
                                        if (next) {
                                            impl_->hud.closePreview();
                                            impl_->hud.closeAllMainPanels();
                                        }
                                    }
                                    return true;
                                }
                                break;
                        }
                    }
                }

                // 3b. 无修饰 Esc 优先级仲裁
                if (ks.sym == SDLK_ESCAPE && hasNoModifierKeys(ks.mod) && !io.WantTextInput) {
                    if (impl_->last_ui_takeover_active) {
                        impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                        if (impl_->hud.isSystemMenuOpen()) {
                            impl_->hud.setSystemMenuOpen(false);
                        } else if (impl_->hud.isSettingsOpen()) {
                            impl_->hud.setSettingsOpen(false);
                        } else if (impl_->hud.isM6MaterialPickerOpen()) {
                            impl_->hud.closeM6MaterialPicker();
                        } else if (impl_->m6_drag_active) {
                            impl_->m6_drag_active = false;
                            impl_->m6_drag_cancelled = true;
                            impl_->hud.clearM6DragState();
                        } else if (impl_->m7_drag_active) {
                            impl_->m7_drag_active = false;
                            impl_->m7_drag_cancelled = true;
                            impl_->hud.clearM7DragState();
                        } else if (impl_->hud.hasActiveM6Tool()) {
                            impl_->hud.clearActiveM6Tool();
                        } else if (impl_->hud.hasActiveM7Tool()) {
                            impl_->hud.clearActiveM7Tool();
                        } else if (impl_->hud.isM6DrawerOpen()) {
                            impl_->hud.closeM6Drawer();
                        } else if (impl_->hud.isM7DrawerOpen()) {
                            impl_->hud.closeM7Drawer();
                        } else if (impl_->hud.hasActiveM8Inspector()) {
                            impl_->hud.closeM8Inspectors();
                        } else if (impl_->hud.hasActiveMainPanel()) {
                            impl_->hud.closeAllMainPanels();
                        } else if (impl_->last_has_map_selection) {
                            UiCommand cmd{};
                            cmd.type = CommandType::ClearMapSelection;
                            impl_->pending_commands.push_back(std::move(cmd));
                            impl_->last_has_map_selection = false;
                        } else {
                            impl_->hud.setSystemMenuOpen(true);
                        }
                        return true;
                    }
                    if (impl_->config.hud_visible &&
                        (impl_->hud.hasActiveM8Inspector() || impl_->hud.hasActiveMainPanel())) {
                        impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                        if (impl_->hud.hasActiveM8Inspector()) {
                            impl_->hud.closeM8Inspectors();
                        } else {
                            impl_->hud.closeAllMainPanels();
                        }
                        return true;
                    }
                }

                // 3c. 接管模式下全屏相机平移/切层/缩放与暂停热键（文本输入与系统菜单开启时不抢占）
                if (impl_->last_ui_takeover_active && !io.WantTextInput && !impl_->hud.isSystemMenuOpen()) {
                    if (impl_->handleTakeoverNavKey(ks, false)) {
                        impl_->recordHeldKey(ks, Impl::KeyOwner::TakeoverNav);
                        return true;
                    }
                }

                // 4. 其它普通按键首次按下：按当前焦点锁存归属
                if (io.WantCaptureKeyboard || io.WantTextInput) {
                    impl_->recordHeldKey(ks, Impl::KeyOwner::Ui);
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    return true;
                }

                if (impl_->last_ui_takeover_active) {
                    impl_->recordHeldKey(ks, Impl::KeyOwner::Hotkey);
                    return true;
                }

                impl_->recordHeldKey(ks, Impl::KeyOwner::Game);
                return false;
            }

            // 长按连发：严格遵循首次按下锁存的归属
            if (auto it = impl_->findHeldKey(ks); it != impl_->held_keys.end()) {
                if (it->owner == Impl::KeyOwner::TakeoverNav) {
                    if (impl_->last_ui_takeover_active && !io.WantTextInput &&
                        !impl_->hud.isCapturingHotkey() && !impl_->hud.isSystemMenuOpen()) {
                        impl_->handleTakeoverNavKey(ks, true);
                    }
                    return true;
                }
                if (it->owner == Impl::KeyOwner::Hotkey) {
                    return true;
                }
                if (it->owner == Impl::KeyOwner::Ui) {
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    return true;
                }
                return false;
            }

            // 未见首次按下的孤立 repeat
            if (isDfcnReservedHotkey(event)) {
                return false;
            }
            if (impl_->last_ui_takeover_active && !io.WantTextInput &&
                !impl_->hud.isCapturingHotkey() && !impl_->hud.isSystemMenuOpen()) {
                if (impl_->handleTakeoverNavKey(ks, true)) {
                    return true;
                }
            }
            if (io.WantCaptureKeyboard || io.WantTextInput) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }
            return impl_->last_ui_takeover_active;
        }

        case SDL_KEYUP: {
            const SDL_Keysym& ks = event.key.keysym;
            if (in_lifecycle) {
                if (auto it = impl_->findHeldKey(ks); it != impl_->held_keys.end()) {
                    const Impl::KeyOwner owner = it->owner;
                    impl_->held_keys.erase(it);
                    if (owner == Impl::KeyOwner::Game) {
                        return false;
                    }
                    if (owner == Impl::KeyOwner::Hotkey) {
                        return true;
                    }
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    return true;
                }
                if (isDfcnReservedHotkey(event)) {
                    return false;
                }
                ImGui_ImplSDL2_ProcessEvent(&event);
                return true;
            }
            if (auto it = impl_->findHeldKey(ks); it != impl_->held_keys.end()) {
                const Impl::KeyOwner owner = it->owner;
                impl_->held_keys.erase(it);
                if (owner == Impl::KeyOwner::Hotkey || owner == Impl::KeyOwner::TakeoverNav) {
                    return true;
                }
                if (owner == Impl::KeyOwner::Ui) {
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    return true;
                }
                return false;
            }
            if (isDfcnReservedHotkey(event)) {
                return false;
            }
            return impl_->last_ui_takeover_active;
        }

        case SDL_TEXTINPUT:
        case SDL_TEXTEDITING:
            if (impl_->hud.isCapturingHotkey()) {
                return true;
            }
            ImGui_ImplSDL2_ProcessEvent(&event);
            return in_lifecycle || impl_->last_ui_takeover_active || io.WantCaptureKeyboard || io.WantTextInput;

        default:
            ImGui_ImplSDL2_ProcessEvent(&event);
            return false;
    }
}

bool UiFrontend::wantCaptureMouse() const noexcept {
    if (impl_ == nullptr || !impl_->initialized || impl_->last_native_popup_active) {
        return false;
    }
    if (impl_->last_takeover_scope == TakeoverScope::SystemLifecycle || impl_->last_ui_takeover_active) {
        return true;
    }
    if (impl_->game_owned_buttons != 0) {
        return false;
    }
    if (impl_->ui_owned_buttons != 0) {
        return true;
    }
    ScopedImGuiContext ctx_guard(impl_->imgui_ctx);
    return impl_->pointHitsHud(impl_->last_mouse_pos);
}

bool UiFrontend::wantCaptureKeyboard() const noexcept {
    if (impl_ == nullptr || !impl_->initialized || impl_->last_native_popup_active) {
        return false;
    }
    if (impl_->last_takeover_scope == TakeoverScope::SystemLifecycle || impl_->hud.isCapturingHotkey()) {
        return true;
    }
    ScopedImGuiContext ctx_guard(impl_->imgui_ctx);
    return ImGui::GetIO().WantCaptureKeyboard;
}

bool UiFrontend::wantTextInput() const noexcept {
    if (impl_ == nullptr || !impl_->initialized || impl_->last_native_popup_active) {
        return false;
    }
    ScopedImGuiContext ctx_guard(impl_->imgui_ctx);
    return ImGui::GetIO().WantTextInput;
}

void UiFrontend::applyConfig(const ModConfig& config) {
    if (impl_ == nullptr) {
        return;
    }

    ModConfig next = config;
    next.ui_scale = FontManager::clampScale(next.ui_scale);

    const bool scale_changed = std::fabs(next.ui_scale - impl_->config.ui_scale) > 0.001f;
    const bool font_changed = (next.custom_font_path != impl_->config.custom_font_path);
    const bool theme_changed = (next.theme != impl_->config.theme);
    const bool glossary_changed = (next.custom_glossary_path != impl_->config.custom_glossary_path);

    impl_->config = std::move(next);
    impl_->i18n.setUiLanguage(impl_->config.ui_language);
    impl_->hud.syncScaleDraft(impl_->config.ui_scale);
    if (!impl_->config.hud_visible) {
        impl_->hud.setSettingsOpen(false);
        impl_->hud.setSystemMenuOpen(false);
        impl_->hud.cancelHotkeyCapture();
        impl_->hud.closeAllMainPanels();
        impl_->hud.closeM6All();
        impl_->hud.closeM7All();
        impl_->hud.closeM8All();
        impl_->resetMapDragState();
        impl_->hud.closePreview();
        impl_->hud.setOverlayOpen(false);
    }

    if (scale_changed || font_changed) {
        impl_->font_rebuild_pending = true;
    }
    if (theme_changed || scale_changed) {
        impl_->theme_dirty = true;
    }
    if (glossary_changed && impl_->initialized) {
        impl_->i18n.reloadUserGlossary(impl_->game_root_path, impl_->config.custom_glossary_path);
    }
}

ModConfig UiFrontend::currentConfig() const {
    if (impl_ == nullptr) {
        return {};
    }
    return impl_->config;
}

LocalizationStatus UiFrontend::localizationStatus() const {
    if (impl_ == nullptr) {
        return {};
    }
    LocalizationStatus st = impl_->i18n.status();
    st.active_font_path = impl_->fonts.activeFontPath();
    return st;
}

FrontendDemandState UiFrontend::demandState() const noexcept {
    if (impl_ == nullptr || !impl_->initialized) {
        return {};
    }
    FrontendDemandState state = impl_->hud.demandState();
    if (impl_->config.hud_visible && impl_->config.minimap_visible) {
        state.flags |= kDemandMinimap;
    }
    return state;
}

void UiFrontend::renderFrame(SDL_Window* window,
                             SDL_Renderer* renderer,
                             const FortressSnapshot& snapshot,
                             const TelemetryMetrics& telemetry,
                             std::vector<UiCommand>& out_commands) {
    if (impl_ == nullptr || !impl_->initialized || window == nullptr || renderer == nullptr) {
        return;
    }

    impl_->i18n.trimDynamicCacheIfNeeded();

    impl_->last_world_loaded = snapshot.world_loaded;
    impl_->last_in_dwarfmode_default = snapshot.in_dwarfmode_default;
    const bool entering_lifecycle =
        impl_->last_takeover_scope != TakeoverScope::SystemLifecycle &&
        snapshot.takeover_scope == TakeoverScope::SystemLifecycle;
    const bool leaving_lifecycle =
        impl_->last_takeover_scope == TakeoverScope::SystemLifecycle &&
        snapshot.takeover_scope != TakeoverScope::SystemLifecycle;
    if (entering_lifecycle) {
        impl_->resetMapDragState();
        impl_->hud.setHoveredMapTile({});
        impl_->hud.setSystemMenuOpen(false);
        if (SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE) {
            SDL_ShowCursor(SDL_ENABLE);
        }
    }
    if (leaving_lifecycle) {
        impl_->hud.resetLifecycleState();
    }
    if (!impl_->last_ui_takeover_active && snapshot.ui_takeover_active) {
        if (SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE) {
            SDL_ShowCursor(SDL_ENABLE);
        }
    }
    if (impl_->last_ui_takeover_active && !snapshot.ui_takeover_active) {
        impl_->resetMapDragState();
        impl_->hud.setHoveredMapTile({});
    }
    if (snapshot.native_popup_active && !impl_->last_native_popup_active) {
        impl_->resetMapDragState();
        impl_->ui_owned_buttons = 0;
        impl_->held_keys.clear();
        impl_->pending_commands.clear();
        ScopedImGuiContext popup_ctx(impl_->imgui_ctx);
        ImGui::GetIO().ClearInputKeys();
        ImGui::GetIO().ClearInputMouse();
    }
    impl_->last_native_popup_active = snapshot.native_popup_active;
    impl_->last_takeover_scope = snapshot.takeover_scope;
    impl_->last_ui_takeover_active = snapshot.ui_takeover_active;
    impl_->last_in_fortress_mode = snapshot.in_fortress_mode;
    impl_->last_viewport = snapshot.viewport;
    impl_->last_construction_snapshot = snapshot.construction;
    impl_->last_zones_burrows_snapshot = snapshot.zones_burrows;
    impl_->last_has_map_selection = snapshot.selected_unit.present ||
                                    snapshot.selected_building.present ||
                                    snapshot.selected_map_coord.valid();

    const auto t_start = std::chrono::steady_clock::now();

    // 冲刷来自事件回调（如 F9 / F10）的待派发命令
    if (!impl_->pending_commands.empty()) {
        out_commands.insert(out_commands.end(),
                            std::make_move_iterator(impl_->pending_commands.begin()),
                            std::make_move_iterator(impl_->pending_commands.end()));
        impl_->pending_commands.clear();
    }

    ScopedImGuiContext ctx_guard(impl_->imgui_ctx);

    if (snapshot.ui_takeover_active &&
        snapshot.takeover_scope != TakeoverScope::SystemLifecycle &&
        impl_->last_mouse_pos.x > -1e5f && impl_->last_mouse_pos.y > -1e5f &&
        !impl_->hasMapButtonHeld()) {
        if (impl_->pointHitsHud(impl_->last_mouse_pos)) {
            impl_->hud.setHoveredMapTile({});
        } else {
            impl_->hud.setHoveredMapTile(
                logicalToWorldSafe(snapshot.viewport, impl_->last_mouse_pos.x, impl_->last_mouse_pos.y));
        }
    }

    // 仅在配置显式变更或设备重置时于 NewFrame 之前重建字体图集；构建失败则安全跳过本帧
    if (impl_->font_rebuild_pending) {
        const bool rebuilt = impl_->fonts.rebuild(impl_->config.ui_scale,
                                                  impl_->config.custom_font_path,
                                                  impl_->i18n.dfcnRuntimeDir(),
                                                  true);
        impl_->font_rebuild_pending = false;
        if (!rebuilt) {
            return;
        }
    }

    // SDL_RENDER_DEVICE_RESET 后重建图集、标题主图并清空小地图代次缓存，使本帧立即重传纹理
    if (impl_->assets_rebuild_pending) {
        impl_->assets_rebuild_pending = false;
        impl_->icons.shutdown(true);
        impl_->icons.init(renderer, impl_->game_root_path, impl_->hack_root_path);
    }

    if (impl_->fonts.bodyFont() == nullptr || !impl_->fonts.bodyFont()->IsLoaded()) {
        return;
    }

    if (impl_->theme_dirty) {
        impl_->palette = applyTheme(impl_->config.theme, impl_->config.ui_scale);
        impl_->theme_dirty = false;
    }
    impl_->palette.parchment_tex = impl_->icons.parchmentTexture();

    const ImVec2 saved_mouse_pos = impl_->last_mouse_pos;
    const bool had_event_mouse_update = impl_->mouse_pos_updated_by_event;
    impl_->mouse_pos_updated_by_event = false;

    ImGui_ImplSDLRenderer2_NewFrame();
    ImGui_ImplSDL2_NewFrame();

    int logical_w = 0;
    int logical_h = 0;
    SDL_RenderGetLogicalSize(renderer, &logical_w, &logical_h);

    int win_w = 0;
    int win_h = 0;
    SDL_GetWindowSize(window, &win_w, &win_h);

    int out_w = 0;
    int out_h = 0;
    SDL_GetRendererOutputSize(renderer, &out_w, &out_h);

    const bool has_logical = (logical_w > 0 && logical_h > 0 &&
                              win_w > 0 && win_h > 0 &&
                              out_w > 0 && out_h > 0);
    if (has_logical) {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(logical_w), static_cast<float>(logical_h));
        io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

        // 仅在支持全局鼠标轮询的桌面驱动下修正 ImGui_ImplSDL2_NewFrame 写入的窗口像素坐标；
        // 绝不在 dummy/wayland/offscreen 驱动下用 SDL_GetMouseState 覆盖事件流坐标。
        if (driverUsesGlobalMouseState()) {
            const bool is_focused = (SDL_GetKeyboardFocus() == window);
            if (is_focused && impl_->ui_owned_buttons == 0) {
                int gx = 0;
                int gy = 0;
                SDL_GetGlobalMouseState(&gx, &gy);
                const bool global_moved = (!impl_->has_last_global_mouse ||
                                           gx != impl_->last_global_mouse_x ||
                                           gy != impl_->last_global_mouse_y);
                impl_->last_global_mouse_x = gx;
                impl_->last_global_mouse_y = gy;
                impl_->has_last_global_mouse = true;

                const bool has_saved_pos = (saved_mouse_pos.x > -1e5f && saved_mouse_pos.y > -1e5f);
                if (has_saved_pos && (had_event_mouse_update || !global_moved)) {
                    io.AddMousePosEvent(saved_mouse_pos.x, saved_mouse_pos.y);
                } else {
                    int win_x = 0;
                    int win_y = 0;
                    SDL_GetWindowPosition(window, &win_x, &win_y);
                    float lx = 0.0f;
                    float ly = 0.0f;
                    SDL_RenderWindowToLogical(renderer, gx - win_x, gy - win_y, &lx, &ly);
                    io.AddMousePosEvent(lx, ly);
                    impl_->last_mouse_pos = ImVec2(lx, ly);
                }
            }
        }
    }

    const ImVec2 display_size = ImGui::GetIO().DisplaySize;
    if (display_size.x > 1.0f && display_size.y > 1.0f) {
        impl_->last_display_size = display_size;
    }

    ImGui::NewFrame();

    if (!snapshot.native_popup_active && display_size.x > 1.0f && display_size.y > 1.0f) {
        if (impl_->config.minimap_visible && snapshot.minimap != nullptr) {
            impl_->icons.updateMinimap(renderer, snapshot.minimap.get());
        }
        const LocalizationStatus loc_status = localizationStatus();
        const UiLanguage prev_ui_lang = impl_->config.ui_language;
        const HudUpdateResult hud_res = impl_->hud.render(display_size,
                                                          snapshot,
                                                          telemetry,
                                                          impl_->last_local_render_us,
                                                          impl_->config,
                                                          impl_->i18n,
                                                          impl_->fonts,
                                                          impl_->palette,
                                                          impl_->icons,
                                                          loc_status,
                                                          out_commands);
        if (hud_res.config_changed || impl_->config.ui_language != prev_ui_lang) {
            impl_->i18n.setUiLanguage(impl_->config.ui_language);
        }
        if (hud_res.theme_dirty) {
            impl_->theme_dirty = true;
        }
        if (hud_res.font_rebuild_needed) {
            impl_->font_rebuild_pending = true;
        }
    }

    ImGui::Render();

    ImDrawData* dd = ImGui::GetDrawData();
    if (dd != nullptr && has_logical) {
        int ox_i = 0;
        int oy_i = 0;
        int ex_i = 0;
        int ey_i = 0;
        SDL_RenderLogicalToWindow(renderer, 0.0f, 0.0f, &ox_i, &oy_i);
        SDL_RenderLogicalToWindow(renderer,
                                  static_cast<float>(logical_w),
                                  static_cast<float>(logical_h),
                                  &ex_i,
                                  &ey_i);

        const float ox = static_cast<float>(ox_i);
        const float oy = static_cast<float>(oy_i);
        const float ex = static_cast<float>(ex_i);
        const float ey = static_cast<float>(ey_i);

        if (ex > ox && ey > oy) {
            const float dpi_x = static_cast<float>(out_w) / static_cast<float>(win_w);
            const float dpi_y = static_cast<float>(out_h) / static_cast<float>(win_h);
            const float px0 = ox * dpi_x;
            const float py0 = oy * dpi_y;
            const float psx = ((ex - ox) * dpi_x) / static_cast<float>(logical_w);
            const float psy = ((ey - oy) * dpi_y) / static_cast<float>(logical_h);

            const SDL_bool saved_int_scale = SDL_RenderGetIntegerScale(renderer);
            const SDL_bool clip_enabled = SDL_RenderIsClipEnabled(renderer);
            SDL_Rect old_clip{};
            if (clip_enabled == SDL_TRUE) {
                SDL_RenderGetClipRect(renderer, &old_clip);
            }

            // 临时切到纯净物理像素空间提交绘制，避免 SDLRenderer2 后端重置 Viewport 丢失黑边偏移
            SDL_RenderSetLogicalSize(renderer, 0, 0);
            SDL_RenderSetScale(renderer, 1.0f, 1.0f);

            for (int n = 0; n < dd->CmdListsCount; ++n) {
                ImDrawList* draw_list = dd->CmdLists[n];
                for (int i = 0; i < draw_list->VtxBuffer.Size; ++i) {
                    ImDrawVert& v = draw_list->VtxBuffer.Data[i];
                    v.pos.x = px0 + v.pos.x * psx;
                    v.pos.y = py0 + v.pos.y * psy;
                }
                for (int i = 0; i < draw_list->CmdBuffer.Size; ++i) {
                    ImDrawCmd& cmd = draw_list->CmdBuffer.Data[i];
                    cmd.ClipRect.x = px0 + cmd.ClipRect.x * psx;
                    cmd.ClipRect.y = py0 + cmd.ClipRect.y * psy;
                    cmd.ClipRect.z = px0 + cmd.ClipRect.z * psx;
                    cmd.ClipRect.w = py0 + cmd.ClipRect.w * psy;
                }
            }
            dd->DisplayPos = ImVec2(0.0f, 0.0f);
            dd->DisplaySize = ImVec2(static_cast<float>(out_w), static_cast<float>(out_h));
            dd->FramebufferScale = ImVec2(1.0f, 1.0f);

            ImGui_ImplSDLRenderer2_RenderDrawData(dd, renderer);

            // 仅通过 IntegerScale + LogicalSize 恢复逻辑画布，绝不再调用 SDL_RenderSetViewport
            SDL_RenderSetIntegerScale(renderer, saved_int_scale);
            SDL_RenderSetLogicalSize(renderer, logical_w, logical_h);
            SDL_RenderSetClipRect(renderer, (clip_enabled == SDL_TRUE) ? &old_clip : nullptr);
        }
    } else if (dd != nullptr) {
        ImGui_ImplSDLRenderer2_RenderDrawData(dd, renderer);
    }

    const auto t_end = std::chrono::steady_clock::now();
    impl_->last_local_render_us =
        std::chrono::duration<double, std::micro>(t_end - t_start).count();
}

} // namespace modern_ui
