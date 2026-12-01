#pragma once
#include "modern_ui/contracts.h"
#include <mutex>
#include <vector>
#include <algorithm>
#include <cmath>
namespace DFHack { class color_ostream; }
namespace modern_ui {
class ConfigStore;
// Simulation-owned selection and deferred save action. The world identity is never dereferenced.
struct MapSelectionState {
    WorldCoord selected_coord;
    int32_t selected_unit_id = -1;
    int32_t selected_building_id = -1;
};
struct SystemSaveState {
    const void* world_identity = nullptr;
    int32_t site_id = -1;
    bool arm_autosave_before_core = false;
    bool pending = false;
    bool previous_request = false;
    bool quit_after_title = false;
    SystemSaveAction action = SystemSaveAction::SaveAndContinue;
};
// Match renderer integer tile origins and choose the nearest camera tile center.
inline int32_t zoomAnchoredWindow(int32_t window, int32_t target, int32_t old_zoom,
                                 int32_t new_zoom, int32_t max_window) noexcept {
    if(old_zoom <= 0 || new_zoom <= 0) return std::clamp(window, 0, std::max(0, max_window));
    const double pixel = static_cast<double>((int64_t{target} - window) * old_zoom * 32 / 128) + (old_zoom / 4) * 0.5;
    const double offset = (pixel - (new_zoom / 4) * 0.5) * 4.0 / new_zoom;
    const double anchored = std::round(static_cast<double>(target) - offset);
    return static_cast<int32_t>(std::clamp(anchored, 0.0, static_cast<double>(std::max(0, max_window))));
}
class CommandQueue {
public:
    void push(std::vector<UiCommand> commands);
    std::vector<UiCommand> drain();
    void clear();
private:
    std::mutex mutex_;
    std::vector<UiCommand> pending_;
};
class CommandExecutor {
public:
    // Simulation thread only; config is the canonical state owned by the bridge.
    // Returns true when cached simulation aggregates need refresh.
    // Camera, selection, clock and save values are collected on every update.
    static bool execute(const std::vector<UiCommand>& commands, const ViewportState& viewport,
                        ConfigStore& store, ModConfig& config, MapSelectionState& selection,
                        SystemSaveState& save, DFHack::color_ostream& out);
    static void preUpdateSystemSave(SystemSaveState& save);
    static void updateSystemSave(MapSelectionState& selection, SystemSaveState& save, DFHack::color_ostream& out);
};
}
