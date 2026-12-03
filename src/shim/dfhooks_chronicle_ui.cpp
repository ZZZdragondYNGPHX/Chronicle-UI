#include "dfhooks_chronicle_ui.h"
#include <mutex>
namespace {
bool (*event_callback)(const SDL_Event*)=nullptr;
void (*loop_callback)()=nullptr;
void (*sim_update_callback)()=nullptr;
// SDL callbacks share callback_mutex; simulation pre-Core update uses sim_callback_mutex.
std::mutex callback_mutex;
std::mutex sim_callback_mutex;
}
extern "C" MODERN_UI_SHIM_API const int32_t dfhooks_priority = 200;
extern "C" MODERN_UI_SHIM_API void chronicle_ui_register_sdl_event_callback(bool (*cb)(const SDL_Event*)) {
    std::lock_guard<std::mutex> lock(callback_mutex);
    event_callback=cb;
}
extern "C" MODERN_UI_SHIM_API void chronicle_ui_register_sdl_loop_callback(void (*cb)()) {
    std::lock_guard<std::mutex> lock(callback_mutex);
    loop_callback=cb;
}
extern "C" MODERN_UI_SHIM_API void chronicle_ui_register_sim_update_callback(void (*cb)()) {
    std::lock_guard<std::mutex> lock(sim_callback_mutex);
    sim_update_callback=cb;
}
extern "C" MODERN_UI_SHIM_API bool dfhooks_sdl_event(SDL_Event* event) {
    std::lock_guard<std::mutex> lock(callback_mutex);
    return event && event_callback ? event_callback(event) : false;
}
extern "C" MODERN_UI_SHIM_API void dfhooks_sdl_loop() {
    std::lock_guard<std::mutex> lock(callback_mutex);
    if(loop_callback) loop_callback();
}
extern "C" MODERN_UI_SHIM_API void dfhooks_update() {
    std::lock_guard<std::mutex> lock(sim_callback_mutex);
    if(sim_update_callback) sim_update_callback();
}
