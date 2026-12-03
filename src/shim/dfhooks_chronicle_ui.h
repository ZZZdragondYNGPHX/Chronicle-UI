#pragma once
#include <cstdint>
#if defined(_WIN32) && defined(MODERN_UI_SHIM_CONSUMER)
#define MODERN_UI_SHIM_API __declspec(dllimport)
#elif defined(_WIN32)
#define MODERN_UI_SHIM_API __declspec(dllexport)
#else
#define MODERN_UI_SHIM_API __attribute__((visibility("default")))
#endif
union SDL_Event;
extern "C" {
extern MODERN_UI_SHIM_API const int32_t dfhooks_priority;
MODERN_UI_SHIM_API void chronicle_ui_register_sdl_event_callback(bool (*callback)(const SDL_Event*));
MODERN_UI_SHIM_API void chronicle_ui_register_sdl_loop_callback(void (*callback)());
MODERN_UI_SHIM_API void chronicle_ui_register_sim_update_callback(void (*callback)());
MODERN_UI_SHIM_API bool dfhooks_sdl_event(SDL_Event* event);
MODERN_UI_SHIM_API void dfhooks_sdl_loop();
MODERN_UI_SHIM_API void dfhooks_update();
}
