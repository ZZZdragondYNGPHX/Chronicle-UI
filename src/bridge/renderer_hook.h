#pragma once
#include "modern_ui/contracts.h"
#include <filesystem>
#include <memory>
namespace DFHack { class color_ostream; }
namespace modern_ui {
struct BridgeStatus {
    bool enabled = false;
    bool event_shim_connected = false;
    bool legacy_passthrough = false;
    bool vanilla_tiles_suppressed = false;
    uint64_t suppressed_ui_frames = 0;
    uint64_t world_canvas_frames = 0;
    TelemetryMetrics telemetry;
    FortressSnapshot snapshot;
    ModConfig config;
    LocalizationStatus localization;
};
bool initializeBridge(const std::filesystem::path& game_root,const std::filesystem::path& hack_root,DFHack::color_ostream& out);
bool setBridgeEnabled(bool enabled,DFHack::color_ostream& out);
bool setLegacyPassthrough(bool passthrough,DFHack::color_ostream& out);
void requestBridgeSimSpeed(void* enabler_instance,int32_t target_fps);
void updateBridge(DFHack::color_ostream& out);
// Simulation state-change callback only (map/world load and unload).
void resetBridgeSimulationState();
BridgeStatus bridgeStatus();
bool saveBridgeConfig(const ModConfig& config,DFHack::color_ostream& out);
// Native game input and renderer capture, queued by DFHack RPC for the SDL thread.
bool requestBridgeAutomation(const std::vector<std::string>& args,DFHack::color_ostream& out);
// Unload handshake: ask SDL thread to destroy its frontend before code can unload.
bool prepareBridgeUnload();
void shutdownBridge();
}
