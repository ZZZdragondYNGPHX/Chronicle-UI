// Loaded only into the isolated PoC game. No DF memory offsets are assumed.
#include <SDL.h>
#include <dlfcn.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
using Present = void (*)(SDL_Renderer*);
Present real_present;
SDL_Texture* texture;
SDL_Renderer* owner;
SDL_RendererInfo info{};
std::vector<double> timings;
unsigned frames = 0, failed_frames = 0;
int geometry_result = -1, texture_result = -1;
bool pixels_changed = false;
std::string error;
void remember_error() {
    if (error.empty()) error = SDL_GetError();
}
struct Symbol { const char* label; const char* name; void* address; };
Symbol symbols[] = {
    {"enabler", "enabler", nullptr}, {"gps", "gps", nullptr},
    {"hooks_sdl_event", "_Z15hooks_sdl_eventPv", nullptr},
    {"hooks_sdl_loop_fn", "_Z17hooks_sdl_loop_fnv", nullptr},
    {"DFHack::Core::getInstance", "_ZN6DFHack4Core11getInstanceEv", nullptr},
    {"DFHack::Core::getTopViewscreen", "_ZN6DFHack4Core16getTopViewscreenEv", nullptr},
};

void report() {
    const char* path = std::getenv("DF_UI_PROBE_RESULTS");
    if (!path) return;
    std::string tmp = std::string(path) + ".tmp";
    FILE* out = std::fopen(tmp.c_str(), "w");
    if (!out) { std::perror("probe report"); return; }
    std::fprintf(out, "{\"frames\":%u,\"failed_frames\":%u,\"renderer\":\"%s\",\"renderer_flags\":%u,"
        "\"hardware_accelerated\":%s,\"max_texture_width\":%d,\"max_texture_height\":%d,"
        "\"texture_result\":%d,\"geometry_result\":%d,\"pixels_changed\":%s,\"symbols\":{",
        frames, failed_frames, info.name ? info.name : "unknown", info.flags,
        info.flags & SDL_RENDERER_ACCELERATED ? "true" : "false",
        info.max_texture_width, info.max_texture_height, texture_result,
        geometry_result, pixels_changed ? "true" : "false");
    for (size_t i = 0; i < sizeof(symbols)/sizeof(symbols[0]); ++i) {
        std::fprintf(out, "%s\"%s\":%s", i ? "," : "", symbols[i].label,
            symbols[i].address ? "true" : "false");
    }
    std::fprintf(out, "},\"frame_overlay_us\":[");
    for (size_t i = 0; i < timings.size(); ++i)
        std::fprintf(out, "%s%.3f", i ? "," : "", timings[i]);
    std::fprintf(out, "],\"sdl_error\":\"");
    for (unsigned char c : error) {
        if (c == '"' || c == '\\') std::fputc('\\', out);
        if (c >= 32) std::fputc(c, out);
    }
    std::fprintf(out, "\"}\n");
    std::fclose(out);
    if (std::rename(tmp.c_str(), path)) std::perror("probe report rename");
}
}

extern "C" void SDL_RenderPresent(SDL_Renderer* renderer) {
    if (!real_present) {
        real_present = reinterpret_cast<Present>(dlsym(RTLD_NEXT, "SDL_RenderPresent"));
        if (!real_present) { std::fputs("SDL_RenderPresent resolution failed\n", stderr); std::abort(); }
        for (auto& symbol : symbols) symbol.address = dlsym(RTLD_DEFAULT, symbol.name);
    }
    if (owner != renderer) {
        owner = renderer;
        // Renderer owns any old texture and may already have destroyed it.
        texture = nullptr;
        if (SDL_GetRendererInfo(renderer, &info)) remember_error();
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 2, 2);
        if (texture) {
            const Uint32 white[] = {0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};
            texture_result = SDL_UpdateTexture(texture, nullptr, white, 2 * sizeof(Uint32));
            if (!texture_result) texture_result = SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            if (texture_result) remember_error();
        } else remember_error();
    }
    if (!texture) ++failed_frames;
    if (texture && timings.size() < 240) {
        SDL_Rect viewport, clip;
        float sx, sy;
        SDL_RenderGetViewport(renderer, &viewport);
        SDL_RenderGetScale(renderer, &sx, &sy);
        bool clipped = SDL_RenderIsClipEnabled(renderer);
        SDL_RenderGetClipRect(renderer, &clip);
        SDL_RenderSetScale(renderer, 1, 1);
        SDL_RenderSetViewport(renderer, nullptr);
        SDL_RenderSetClipRect(renderer, nullptr);
        const SDL_Vertex vertices[] = {
            {{8, 8}, {255, 32, 128, 128}, {0, 0}},
            {{72, 8}, {255, 32, 128, 128}, {1, 0}},
            {{8, 72}, {255, 32, 128, 128}, {0, 1}},
        };
        SDL_Rect sample{16, 16, 1, 1};
        Uint32 before = 0, after = 0;
        int read_before = -1, read_after = -1;
        if (timings.empty()) read_before = SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32, &before, 4);
        // Execute the game's queued scene before timing our overlay.
        bool failed = SDL_RenderFlush(renderer) != 0;
        if (failed) remember_error();
        auto start = Clock::now();
        geometry_result = SDL_RenderGeometry(renderer, texture, vertices, 3, nullptr, 0);
        if (geometry_result) { failed = true; remember_error(); }
        // Flush includes SDL's deferred command execution, excluding the real present.
        int flush_result = SDL_RenderFlush(renderer);
        if (flush_result) { failed = true; remember_error(); }
        if (!geometry_result) geometry_result = flush_result;
        if (failed) ++failed_frames;
        auto end = Clock::now();
        if (timings.empty()) {
            read_after = SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGBA32, &after, 4);
            pixels_changed = !read_before && !read_after && before != after;
        }
        timings.push_back(std::chrono::duration<double, std::micro>(end - start).count());
        SDL_RenderSetScale(renderer, sx, sy);
        SDL_RenderSetViewport(renderer, &viewport);
        SDL_RenderSetClipRect(renderer, clipped ? &clip : nullptr);
    }
    ++frames;
    if (frames == 1 || frames % 30 == 0) report();
    real_present(renderer);
}
