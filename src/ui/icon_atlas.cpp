#include "icon_atlas.h"

#include "lodepng.h"
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <vector>

namespace modern_ui {

namespace fs = std::filesystem;

namespace {

constexpr size_t iconIndex(IconId id) noexcept {
    return static_cast<size_t>(id);
}

ImTextureID toImTextureId(SDL_Texture* tex) noexcept {
    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(tex));
}

struct IconNameEntry {
    std::string_view key;
    IconId id;
};

constexpr std::array<IconNameEntry, static_cast<size_t>(IconId::Count)> kIconKeyTable = {{
    {"dig",            IconId::Dig},
    {"build",          IconId::Build},
    {"mechanism",      IconId::Mechanism},
    {"stockpile",      IconId::Stockpile},
    {"zone",           IconId::Zone},
    {"burrow",         IconId::Burrow},
    {"labor",          IconId::Labor},
    {"orders",         IconId::Orders},
    {"military",       IconId::Military},
    {"layers",         IconId::Layers},
    {"stocks",         IconId::Stocks},
    {"nobles",         IconId::Nobles},
    {"trade",          IconId::Trade},
    {"diplomacy",      IconId::Diplomacy},
    {"missions",       IconId::Missions},
    {"justice",        IconId::Justice},
    {"artifacts",      IconId::Artifacts},
    {"logs",           IconId::Logs},
    {"system_menu",    IconId::SystemMenu},
    {"settings",       IconId::Settings},
    {"glossary",       IconId::Glossary},
    {"play",           IconId::Play},
    {"pause",          IconId::Pause},
    {"speed_fast",     IconId::SpeedFast},
    {"z_up",           IconId::ZUp},
    {"z_down",         IconId::ZDown},
    {"zoom_in",        IconId::ZoomIn},
    {"zoom_out",       IconId::ZoomOut},
    {"population",     IconId::Population},
    {"drink",          IconId::Drink},
    {"food",           IconId::Food},
    {"wood",           IconId::Wood},
    {"fuel",           IconId::Fuel},
    {"bed",            IconId::Bed},
    {"wounded",        IconId::Wounded},
    {"mood_happy",     IconId::MoodHappy},
    {"mood_neutral",   IconId::MoodNeutral},
    {"mood_stressed",  IconId::MoodStressed},
    {"mood_crisis",    IconId::MoodCrisis},
    {"season_spring",  IconId::SeasonSpring},
    {"season_summer",  IconId::SeasonSummer},
    {"season_autumn",  IconId::SeasonAutumn},
    {"season_winter",  IconId::SeasonWinter},
    {"alert_crisis",   IconId::AlertCrisis},
    {"alert_warning",  IconId::AlertWarning},
    {"alert_info",     IconId::AlertInfo},
    {"minimap",        IconId::Minimap},
    {"clear",          IconId::Clear},
    {"cat_terrain",    IconId::CatTerrain},
    {"cat_workshop",   IconId::CatWorkshop},
    {"cat_furnace",    IconId::CatFurnace},
    {"cat_furniture",  IconId::CatFurniture},
    {"cat_doors",      IconId::CatDoors},
    {"cat_farm_road",  IconId::CatFarmRoad},
    {"cat_traps",      IconId::CatTraps},
    {"cat_mechanical", IconId::CatMechanical},
}};

bool lookupIconId(std::string_view key, IconId& out_id) noexcept {
    for (const auto& entry : kIconKeyTable) {
        if (entry.key == key) {
            out_id = entry.id;
            return true;
        }
    }
    return false;
}

bool isRegularFile(const fs::path& p) noexcept {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && !ec;
}

SDL_Texture* createRgbaTexture(SDL_Renderer* renderer,
                               const unsigned char* rgba,
                               int w,
                               int h) {
    if (renderer == nullptr || rgba == nullptr || w <= 0 || h <= 0) {
        return nullptr;
    }
    SDL_Texture* tex = SDL_CreateTexture(renderer,
                                         SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC,
                                         w,
                                         h);
    if (tex == nullptr) {
        return nullptr;
    }
    if (SDL_UpdateTexture(tex, nullptr, rgba, w * 4) != 0) {
        SDL_DestroyTexture(tex);
        return nullptr;
    }
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
    return tex;
}

bool decodePngRgba(const fs::path& png_path,
                   std::vector<unsigned char>& out_rgba,
                   int& out_w,
                   int& out_h) {
    out_rgba.clear();
    out_w = 0;
    out_h = 0;
    if (!isRegularFile(png_path)) {
        return false;
    }
    unsigned w = 0;
    unsigned h = 0;
    const unsigned err = lodepng::decode(out_rgba, w, h, png_path.string());
    if (err != 0 || w == 0 || h == 0 ||
        out_rgba.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
        out_rgba.clear();
        return false;
    }
    out_w = static_cast<int>(w);
    out_h = static_cast<int>(h);
    return true;
}

SDL_Texture* loadPngTexture(SDL_Renderer* renderer,
                            const fs::path& png_path,
                            int& out_w,
                            int& out_h) {
    out_w = 0;
    out_h = 0;
    if (renderer == nullptr) {
        return nullptr;
    }
    std::vector<unsigned char> rgba;
    int w = 0;
    int h = 0;
    if (!decodePngRgba(png_path, rgba, w, h)) {
        return nullptr;
    }
    SDL_Texture* tex = createRgbaTexture(renderer, rgba.data(), w, h);
    if (tex == nullptr) {
        return nullptr;
    }
    out_w = w;
    out_h = h;
    return tex;
}

// 严格在每个单元格内部执行 2x2 预乘 Alpha 盒式下采样，杜绝邻格渗色
std::vector<unsigned char> downsampleAtlasCellsHalf(const std::vector<unsigned char>& src,
                                                    int src_w,
                                                    int src_h,
                                                    int src_cell) {
    const int dst_w = src_w / 2;
    const int dst_h = src_h / 2;
    const int dst_cell = src_cell / 2;
    std::vector<unsigned char> dst(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4u, 0u);

    const int cols = src_w / src_cell;
    const int rows = src_h / src_cell;
    for (int row = 0; row < rows; ++row) {
        const int src_cell_y0 = row * src_cell;
        const int dst_cell_y0 = row * dst_cell;
        for (int col = 0; col < cols; ++col) {
            const int src_cell_x0 = col * src_cell;
            const int dst_cell_x0 = col * dst_cell;
            for (int dy = 0; dy < dst_cell; ++dy) {
                const int sy0 = src_cell_y0 + dy * 2;
                const int sy1 = sy0 + 1;
                const int dst_y = dst_cell_y0 + dy;
                for (int dx = 0; dx < dst_cell; ++dx) {
                    const int sx0 = src_cell_x0 + dx * 2;
                    const int sx1 = sx0 + 1;

                    float a_sum = 0.0f;
                    float r_pre = 0.0f;
                    float g_pre = 0.0f;
                    float b_pre = 0.0f;
                    const int sample_coords[4][2] = {
                        {sx0, sy0}, {sx1, sy0}, {sx0, sy1}, {sx1, sy1}
                    };
                    for (int k = 0; k < 4; ++k) {
                        const size_t sidx = (static_cast<size_t>(sample_coords[k][1]) * static_cast<size_t>(src_w) +
                                             static_cast<size_t>(sample_coords[k][0])) * 4u;
                        const float a = static_cast<float>(src[sidx + 3u]) / 255.0f;
                        a_sum += a;
                        r_pre += (static_cast<float>(src[sidx + 0u]) / 255.0f) * a;
                        g_pre += (static_cast<float>(src[sidx + 1u]) / 255.0f) * a;
                        b_pre += (static_cast<float>(src[sidx + 2u]) / 255.0f) * a;
                    }

                    const float a_out = std::clamp(a_sum * 0.25f, 0.0f, 1.0f);
                    float r_out = 1.0f;
                    float g_out = 1.0f;
                    float b_out = 1.0f;
                    if (a_sum > 1e-6f) {
                        r_out = std::clamp(r_pre / a_sum, 0.0f, 1.0f);
                        g_out = std::clamp(g_pre / a_sum, 0.0f, 1.0f);
                        b_out = std::clamp(b_pre / a_sum, 0.0f, 1.0f);
                    }

                    const size_t didx = (static_cast<size_t>(dst_y) * static_cast<size_t>(dst_w) +
                                         static_cast<size_t>(dst_cell_x0 + dx)) * 4u;
                    dst[didx + 0u] = static_cast<unsigned char>(std::lround(r_out * 255.0f));
                    dst[didx + 1u] = static_cast<unsigned char>(std::lround(g_out * 255.0f));
                    dst[didx + 2u] = static_cast<unsigned char>(std::lround(b_out * 255.0f));
                    dst[didx + 3u] = static_cast<unsigned char>(std::lround(a_out * 255.0f));
                }
            }
        }
    }
    return dst;
}

uint32_t hashTile2D(int x, int y, uint32_t seed) noexcept {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u +
                 static_cast<uint32_t>(y) * 668265263u +
                 seed * 2246822519u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    return h ^ (h >> 16u);
}

float tileValueNoise(float x, float y, int period_x, int period_y, uint32_t seed) noexcept {
    const float fx = std::floor(x);
    const float fy = std::floor(y);
    const int ix = static_cast<int>(fx);
    const int iy = static_cast<int>(fy);
    const float tx = x - fx;
    const float ty = y - fy;
    const float ux = tx * tx * (3.0f - 2.0f * tx);
    const float uy = ty * ty * (3.0f - 2.0f * ty);

    const int mask_x = period_x - 1;
    const int mask_y = period_y - 1;
    const int x0 = ix & mask_x;
    const int y0 = iy & mask_y;
    const int x1 = (x0 + 1) & mask_x;
    const int y1 = (y0 + 1) & mask_y;

    auto sample = [seed](int gx, int gy) noexcept -> float {
        return static_cast<float>(hashTile2D(gx, gy, seed) & 0xFFFFu) / 65535.0f;
    };

    const float v00 = sample(x0, y0);
    const float v10 = sample(x1, y0);
    const float v01 = sample(x0, y1);
    const float v11 = sample(x1, y1);
    const float vx0 = v00 + (v10 - v00) * ux;
    const float vx1 = v01 + (v11 - v01) * ux;
    return vx0 + (vx1 - vx0) * uy;
}

// 确定性程序化生成 256x256 无缝平铺做旧羊皮纸纤维微纹理（仅轻微有机纸纤与古籍横纹）
SDL_Texture* createProceduralParchmentTexture(SDL_Renderer* renderer) {
    if (renderer == nullptr) {
        return nullptr;
    }
    constexpr int kSize = 256;
    constexpr float kTwoPi = 6.28318530718f;
    std::vector<unsigned char> rgba(static_cast<size_t>(kSize) * static_cast<size_t>(kSize) * 4u, 255u);

    for (int y = 0; y < kSize; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(kSize);
        // 极轻古籍手工抄纸横纹（每 256px 周期 32 道）
        const float laid_line = std::sin(v * kTwoPi * 32.0f) * 0.5f;
        for (int x = 0; x < kSize; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(kSize);
            // 多频周期值噪声（X/Y 各自按 2 的幂严格无缝环绕）
            const float n_broad = tileValueNoise(u * 8.0f,  v * 8.0f,  8,  8,  101u) - 0.5f;
            const float n_mid   = tileValueNoise(u * 16.0f, v * 16.0f, 16, 16, 202u) - 0.5f;
            const float n_fine  = tileValueNoise(u * 64.0f, v * 64.0f, 64, 64, 303u) - 0.5f;
            // 水平拉长纤维感
            const float n_fiber = tileValueNoise(u * 16.0f, v * 64.0f, 16, 64, 404u) - 0.5f;

            // 组合扰动 [-1, 1]，在温暖卷轴基色 #DECBA4 附近做柔和肌理变化（叠加低透明后约 ±2.5%）
            const float grain = n_broad * 0.44f + n_mid * 0.28f + n_fine * 0.16f + n_fiber * 0.12f;
            const float delta = grain * 34.0f + laid_line * 4.5f;

            // 轻微有机暖棕纤维点（低概率，避免噪点感）
            const uint32_t speck_h = hashTile2D(x, y, 707u) & 0xFFu;
            const float speck = (speck_h < 5u) ? -12.0f : ((speck_h > 251u) ? 7.0f : 0.0f);

            const float r = std::clamp(222.0f + delta * 1.00f + speck * 0.90f, 178.0f, 246.0f);
            const float g = std::clamp(203.0f + delta * 0.96f + speck * 0.98f, 158.0f, 234.0f);
            const float b = std::clamp(164.0f + delta * 0.92f + speck * 1.08f, 122.0f, 202.0f);

            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(kSize) + static_cast<size_t>(x)) * 4u;
            rgba[idx + 0u] = static_cast<unsigned char>(std::lround(r));
            rgba[idx + 1u] = static_cast<unsigned char>(std::lround(g));
            rgba[idx + 2u] = static_cast<unsigned char>(std::lround(b));
            rgba[idx + 3u] = 255u;
        }
    }

    return createRgbaTexture(renderer, rgba.data(), kSize, kSize);
}

// 轻量 JSON 游标，仅用于解析 ui_atlas.json 的固定字段
class MiniJsonCursor {
public:
    explicit MiniJsonCursor(std::string_view src) noexcept : src_(src) {}

    void skipWs() noexcept {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_])) != 0) {
            ++pos_;
        }
    }

    bool consume(char ch) noexcept {
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parseString(std::string& out) {
        skipWs();
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    return false;
                }
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    default:   out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseInt(int& out) noexcept {
        skipWs();
        if (pos_ >= src_.size()) {
            return false;
        }
        bool neg = false;
        if (src_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= src_.size() || std::isdigit(static_cast<unsigned char>(src_[pos_])) == 0) {
            return false;
        }
        int64_t val = 0;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])) != 0) {
            val = val * 10 + (src_[pos_] - '0');
            ++pos_;
        }
        out = static_cast<int>(neg ? -val : val);
        return true;
    }

    bool skipValue() {
        skipWs();
        if (pos_ >= src_.size()) {
            return false;
        }
        const char c = src_[pos_];
        if (c == '"') {
            std::string ignored;
            return parseString(ignored);
        }
        if (c == '{') {
            ++pos_;
            if (consume('}')) {
                return true;
            }
            while (true) {
                std::string k;
                if (!parseString(k) || !consume(':') || !skipValue()) {
                    return false;
                }
                if (consume('}')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
            }
        }
        if (c == '[') {
            ++pos_;
            if (consume(']')) {
                return true;
            }
            while (true) {
                if (!skipValue()) {
                    return false;
                }
                if (consume(']')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
            }
        }
        while (pos_ < src_.size()) {
            const char ch = src_[pos_];
            if (ch == ',' || ch == '}' || ch == ']' || std::isspace(static_cast<unsigned char>(ch)) != 0) {
                return true;
            }
            ++pos_;
        }
        return true;
    }

private:
    std::string_view src_;
    size_t pos_ = 0;
};

struct ParsedAtlasMeta {
    int width = 0;
    int height = 0;
    int cell_size = 0;
    struct GridCoord {
        int col = -1;
        int row = -1;
        bool present = false;
    };
    std::array<GridCoord, static_cast<size_t>(IconId::Count)> coords{};
};

bool parseAtlasJson(const fs::path& json_path, ParsedAtlasMeta& out_meta) {
    out_meta = ParsedAtlasMeta{};
    std::ifstream file(json_path);
    if (!file.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    const std::string text = ss.str();

    MiniJsonCursor cur(text);
    if (!cur.consume('{')) {
        return false;
    }
    if (cur.consume('}')) {
        return false;
    }

    while (true) {
        std::string key;
        if (!cur.parseString(key) || !cur.consume(':')) {
            return false;
        }
        if (key == "width") {
            if (!cur.parseInt(out_meta.width)) {
                return false;
            }
        } else if (key == "height") {
            if (!cur.parseInt(out_meta.height)) {
                return false;
            }
        } else if (key == "cell_size") {
            if (!cur.parseInt(out_meta.cell_size)) {
                return false;
            }
        } else if (key == "icons") {
            if (!cur.consume('{')) {
                return false;
            }
            if (!cur.consume('}')) {
                while (true) {
                    std::string icon_key;
                    if (!cur.parseString(icon_key) || !cur.consume(':') || !cur.consume('{')) {
                        return false;
                    }
                    int col = -1;
                    int row = -1;
                    if (!cur.consume('}')) {
                        while (true) {
                            std::string field;
                            if (!cur.parseString(field) || !cur.consume(':')) {
                                return false;
                            }
                            if (field == "col") {
                                if (!cur.parseInt(col)) {
                                    return false;
                                }
                            } else if (field == "row") {
                                if (!cur.parseInt(row)) {
                                    return false;
                                }
                            } else if (!cur.skipValue()) {
                                return false;
                            }
                            if (cur.consume('}')) {
                                break;
                            }
                            if (!cur.consume(',')) {
                                return false;
                            }
                        }
                    }
                    IconId id = IconId::Count;
                    if (lookupIconId(icon_key, id) && col >= 0 && row >= 0) {
                        out_meta.coords[iconIndex(id)] = {col, row, true};
                    }
                    if (cur.consume('}')) {
                        break;
                    }
                    if (!cur.consume(',')) {
                        return false;
                    }
                }
            }
        } else if (!cur.skipValue()) {
            return false;
        }

        if (cur.consume('}')) {
            break;
        }
        if (!cur.consume(',')) {
            return false;
        }
    }

    return out_meta.width > 0 && out_meta.height > 0 && out_meta.cell_size > 0;
}

// 无图集时绘制简洁克制的矢量几何图标，保证无头回归测试与离线环境 100% 清晰可读
void drawFallbackVectorIcon(ImDrawList* dl, IconId id, ImVec2 p0, ImVec2 p1, ImU32 tint) {
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    const float s = std::min(w, h);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float r = s * 0.34f;
    const float stroke = std::max(1.2f, s * 0.09f);

    switch (id) {
        case IconId::Play:
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.65f, c.y - r * 0.85f),
                                  ImVec2(c.x - r * 0.65f, c.y + r * 0.85f),
                                  ImVec2(c.x + r * 0.90f, c.y),
                                  tint);
            break;
        case IconId::Pause: {
            const float bw = r * 0.42f;
            dl->AddRectFilled(ImVec2(c.x - r * 0.72f, c.y - r * 0.82f),
                              ImVec2(c.x - r * 0.72f + bw, c.y + r * 0.82f), tint, stroke * 0.5f);
            dl->AddRectFilled(ImVec2(c.x + r * 0.72f - bw, c.y - r * 0.82f),
                              ImVec2(c.x + r * 0.72f, c.y + r * 0.82f), tint, stroke * 0.5f);
            break;
        }
        case IconId::SpeedFast:
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.90f, c.y - r * 0.72f),
                                  ImVec2(c.x - r * 0.90f, c.y + r * 0.72f),
                                  ImVec2(c.x + r * 0.05f, c.y),
                                  tint);
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.05f, c.y - r * 0.72f),
                                  ImVec2(c.x - r * 0.05f, c.y + r * 0.72f),
                                  ImVec2(c.x + r * 0.90f, c.y),
                                  tint);
            break;
        case IconId::ZUp:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y + r * 0.25f), ImVec2(c.x, c.y - r * 0.50f), tint, stroke * 1.1f);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.50f), ImVec2(c.x + r * 0.75f, c.y + r * 0.25f), tint, stroke * 1.1f);
            break;
        case IconId::ZDown:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y - r * 0.25f), ImVec2(c.x, c.y + r * 0.50f), tint, stroke * 1.1f);
            dl->AddLine(ImVec2(c.x, c.y + r * 0.50f), ImVec2(c.x + r * 0.75f, c.y - r * 0.25f), tint, stroke * 1.1f);
            break;
        case IconId::ZoomIn:
            dl->AddCircle(c, r * 0.85f, tint, 16, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.42f, c.y), ImVec2(c.x + r * 0.42f, c.y), tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.42f), ImVec2(c.x, c.y + r * 0.42f), tint, stroke);
            break;
        case IconId::ZoomOut:
            dl->AddCircle(c, r * 0.85f, tint, 16, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.42f, c.y), ImVec2(c.x + r * 0.42f, c.y), tint, stroke);
            break;
        case IconId::Clear:
            dl->AddLine(ImVec2(c.x - r * 0.65f, c.y - r * 0.65f), ImVec2(c.x + r * 0.65f, c.y + r * 0.65f), tint, stroke * 1.1f);
            dl->AddLine(ImVec2(c.x + r * 0.65f, c.y - r * 0.65f), ImVec2(c.x - r * 0.65f, c.y + r * 0.65f), tint, stroke * 1.1f);
            break;
        case IconId::Dig:
        case IconId::CatTerrain:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y + r * 0.75f), ImVec2(c.x + r * 0.55f, c.y - r * 0.55f), tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.15f, c.y - r * 0.80f), ImVec2(c.x + r * 0.80f, c.y + r * 0.15f), tint, stroke * 1.2f);
            break;
        case IconId::Build:
        case IconId::CatWorkshop:
        case IconId::CatFurniture:
            dl->AddRect(ImVec2(c.x - r * 0.80f, c.y - r * 0.70f), ImVec2(c.x + r * 0.80f, c.y + r * 0.70f), tint, stroke, 0, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.80f, c.y), ImVec2(c.x + r * 0.80f, c.y), tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.70f), ImVec2(c.x, c.y), tint, stroke);
            break;
        case IconId::Mechanism:
        case IconId::Settings:
        case IconId::CatMechanical:
            dl->AddCircle(c, r * 0.78f, tint, 12, stroke);
            dl->AddCircleFilled(c, r * 0.28f, tint, 10);
            break;
        case IconId::Military:
        case IconId::Burrow: {
            const ImVec2 pts[5] = {
                ImVec2(c.x, c.y - r * 0.88f),
                ImVec2(c.x + r * 0.76f, c.y - r * 0.48f),
                ImVec2(c.x + r * 0.60f, c.y + r * 0.36f),
                ImVec2(c.x, c.y + r * 0.90f),
                ImVec2(c.x - r * 0.60f, c.y + r * 0.36f),
            };
            dl->AddPolyline(pts, 5, tint, ImDrawFlags_Closed, stroke);
            break;
        }
        case IconId::Population:
        case IconId::Labor:
            dl->AddCircle(ImVec2(c.x, c.y - r * 0.40f), r * 0.36f, tint, 12, stroke);
            dl->AddRect(ImVec2(c.x - r * 0.65f, c.y + r * 0.12f), ImVec2(c.x + r * 0.65f, c.y + r * 0.82f), tint, r * 0.30f, ImDrawFlags_RoundCornersTop, stroke);
            break;
        case IconId::AlertCrisis:
        case IconId::AlertWarning:
            dl->AddTriangle(ImVec2(c.x, c.y - r * 0.85f),
                            ImVec2(c.x + r * 0.88f, c.y + r * 0.75f),
                            ImVec2(c.x - r * 0.88f, c.y + r * 0.75f),
                            tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.25f), ImVec2(c.x, c.y + r * 0.25f), tint, stroke);
            dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.50f), stroke * 0.65f, tint);
            break;
        case IconId::AlertInfo:
            dl->AddCircle(c, r * 0.85f, tint, 16, stroke);
            dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.35f), stroke * 0.65f, tint);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.05f), ImVec2(c.x, c.y + r * 0.45f), tint, stroke);
            break;
        case IconId::Wounded:
            dl->AddLine(ImVec2(c.x - r * 0.68f, c.y), ImVec2(c.x + r * 0.68f, c.y), tint, stroke * 1.4f);
            dl->AddLine(ImVec2(c.x, c.y - r * 0.68f), ImVec2(c.x, c.y + r * 0.68f), tint, stroke * 1.4f);
            break;
        case IconId::SystemMenu:
        case IconId::Orders:
        case IconId::Logs:
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y - r * 0.48f), ImVec2(c.x + r * 0.75f, c.y - r * 0.48f), tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y), ImVec2(c.x + r * 0.75f, c.y), tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.75f, c.y + r * 0.48f), ImVec2(c.x + r * 0.75f, c.y + r * 0.48f), tint, stroke);
            break;
        case IconId::Layers:
        case IconId::Minimap:
            dl->AddQuad(ImVec2(c.x, c.y - r * 0.80f),
                        ImVec2(c.x + r * 0.85f, c.y - r * 0.18f),
                        ImVec2(c.x, c.y + r * 0.44f),
                        ImVec2(c.x - r * 0.85f, c.y - r * 0.18f),
                        tint, stroke);
            dl->AddLine(ImVec2(c.x - r * 0.72f, c.y + r * 0.22f), ImVec2(c.x, c.y + r * 0.76f), tint, stroke);
            dl->AddLine(ImVec2(c.x, c.y + r * 0.76f), ImVec2(c.x + r * 0.72f, c.y + r * 0.22f), tint, stroke);
            break;
        default: {
            // 通用克制圆角几何徽标（棱形 + 圆心）
            dl->AddQuad(ImVec2(c.x, c.y - r * 0.82f),
                        ImVec2(c.x + r * 0.82f, c.y),
                        ImVec2(c.x, c.y + r * 0.82f),
                        ImVec2(c.x - r * 0.82f, c.y),
                        tint, stroke);
            dl->AddCircleFilled(c, r * 0.22f, tint, 8);
            break;
        }
    }
}

} // namespace

IconAtlas::~IconAtlas() {
    shutdown();
}

bool IconAtlas::init(SDL_Renderer* renderer, const std::string& game_root, const std::string& hack_root) {
    shutdown();
    if (renderer == nullptr) {
        return false;
    }

    std::vector<fs::path> search_dirs;
    search_dirs.reserve(3);
    if (!game_root.empty()) {
        search_dirs.push_back(fs::path(game_root) / "data" / "modern-ui" / "assets");
    }
    if (!hack_root.empty()) {
        search_dirs.push_back(fs::path(hack_root).parent_path() / "data" / "modern-ui" / "assets");
    }
#ifdef MODERN_UI_SOURCE_DIR
    search_dirs.push_back(fs::path(MODERN_UI_SOURCE_DIR) / "data" / "assets");
#endif

    // 生成 256x256 确定性无缝平铺羊皮纸纤维微纹理（独立于外部图集）
    parchment_tex_ = createProceduralParchmentTexture(renderer);

    // 查找并加载图标图集（并严格在单元格内构建 32/16 多级 Mip 纹理）
    for (const fs::path& dir : search_dirs) {
        const fs::path png_path = dir / "ui_atlas.png";
        const fs::path json_path = dir / "ui_atlas.json";
        if (!isRegularFile(png_path) || !isRegularFile(json_path)) {
            continue;
        }

        ParsedAtlasMeta meta;
        if (!parseAtlasJson(json_path, meta)) {
            continue;
        }

        std::vector<unsigned char> rgba_64;
        int tex_w = 0;
        int tex_h = 0;
        if (!decodePngRgba(png_path, rgba_64, tex_w, tex_h)) {
            continue;
        }

        // 将全透明像素的 RGB 归一化为白色（与 32px/16px Mip 层一致），消除线性采样暗灰边
        for (size_t idx = 0; idx + 3u < rgba_64.size(); idx += 4u) {
            if (rgba_64[idx + 3u] == 0u) {
                rgba_64[idx + 0u] = 255u;
                rgba_64[idx + 1u] = 255u;
                rgba_64[idx + 2u] = 255u;
            }
        }

        SDL_Texture* tex_64 = createRgbaTexture(renderer, rgba_64.data(), tex_w, tex_h);
        if (tex_64 == nullptr) {
            continue;
        }

        atlas_tex_ = tex_64;
        atlas_w_ = tex_w;
        atlas_h_ = tex_h;
        slots_.fill(IconSlot{});

        int tex_w_32 = 0;
        int tex_h_32 = 0;
        int cell_32 = 0;
        int tex_w_16 = 0;
        int tex_h_16 = 0;
        int cell_16 = 0;

        if (meta.cell_size >= 4 && (meta.cell_size % 4) == 0 &&
            (tex_w % meta.cell_size) == 0 && (tex_h % meta.cell_size) == 0) {
            const std::vector<unsigned char> rgba_32 =
                downsampleAtlasCellsHalf(rgba_64, tex_w, tex_h, meta.cell_size);
            tex_w_32 = tex_w / 2;
            tex_h_32 = tex_h / 2;
            cell_32 = meta.cell_size / 2;
            atlas_tex_32_ = createRgbaTexture(renderer, rgba_32.data(), tex_w_32, tex_h_32);

            if (atlas_tex_32_ != nullptr) {
                const std::vector<unsigned char> rgba_16 =
                    downsampleAtlasCellsHalf(rgba_32, tex_w_32, tex_h_32, cell_32);
                tex_w_16 = tex_w_32 / 2;
                tex_h_16 = tex_h_32 / 2;
                cell_16 = cell_32 / 2;
                atlas_tex_16_ = createRgbaTexture(renderer, rgba_16.data(), tex_w_16, tex_h_16);
            }
        }

        auto makeCellUv = [](int col, int row, int cell_sz, int w, int h, ImVec2& out_uv0, ImVec2& out_uv1) {
            const float inv_w = 1.0f / static_cast<float>(w);
            const float inv_h = 1.0f / static_cast<float>(h);
            const float px0 = static_cast<float>(col * cell_sz);
            const float py0 = static_cast<float>(row * cell_sz);
            const float cell = static_cast<float>(cell_sz);
            // 每级 Mip 独立半像素内缩，杜绝双线性采样跨格渗色
            out_uv0 = ImVec2((px0 + 0.5f) * inv_w, (py0 + 0.5f) * inv_h);
            out_uv1 = ImVec2((px0 + cell - 0.5f) * inv_w, (py0 + cell - 0.5f) * inv_h);
        };

        for (size_t i = 0; i < slots_.size(); ++i) {
            const auto& g = meta.coords[i];
            if (!g.present) {
                continue;
            }
            const int px0 = g.col * meta.cell_size;
            const int py0 = g.row * meta.cell_size;
            if (px0 < 0 || py0 < 0 || px0 + meta.cell_size > tex_w || py0 + meta.cell_size > tex_h) {
                continue;
            }
            IconSlot slot{};
            makeCellUv(g.col, g.row, meta.cell_size, tex_w, tex_h, slot.uv0, slot.uv1);
            if (atlas_tex_32_ != nullptr && cell_32 > 0) {
                makeCellUv(g.col, g.row, cell_32, tex_w_32, tex_h_32, slot.uv0_32, slot.uv1_32);
            } else {
                slot.uv0_32 = slot.uv0;
                slot.uv1_32 = slot.uv1;
            }
            if (atlas_tex_16_ != nullptr && cell_16 > 0) {
                makeCellUv(g.col, g.row, cell_16, tex_w_16, tex_h_16, slot.uv0_16, slot.uv1_16);
            } else {
                slot.uv0_16 = slot.uv0_32;
                slot.uv1_16 = slot.uv1_32;
            }
            slot.valid = true;
            slots_[i] = slot;
        }
        break;
    }

    // 独立查找并加载标题主视觉横幅
    for (const fs::path& dir : search_dirs) {
        const fs::path hero_path = dir / "title_hero.png";
        if (!isRegularFile(hero_path)) {
            continue;
        }
        int hw = 0;
        int hh = 0;
        SDL_Texture* hero_tex = loadPngTexture(renderer, hero_path, hw, hh);
        if (hero_tex != nullptr) {
            title_hero_tex_ = hero_tex;
            title_hero_size_ = ImVec2(static_cast<float>(hw), static_cast<float>(hh));
            break;
        }
    }

    return atlas_tex_ != nullptr;
}

void IconAtlas::shutdown(bool destroy_textures) {
    if (atlas_tex_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(atlas_tex_);
        }
        atlas_tex_ = nullptr;
    }
    if (atlas_tex_32_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(atlas_tex_32_);
        }
        atlas_tex_32_ = nullptr;
    }
    if (atlas_tex_16_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(atlas_tex_16_);
        }
        atlas_tex_16_ = nullptr;
    }
    atlas_w_ = 0;
    atlas_h_ = 0;
    slots_.fill(IconSlot{});

    if (parchment_tex_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(parchment_tex_);
        }
        parchment_tex_ = nullptr;
    }

    if (title_hero_tex_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(title_hero_tex_);
        }
        title_hero_tex_ = nullptr;
    }
    title_hero_size_ = ImVec2(0.0f, 0.0f);

    if (minimap_tex_ != nullptr) {
        if (destroy_textures) {
            SDL_DestroyTexture(minimap_tex_);
        }
        minimap_tex_ = nullptr;
    }
    minimap_renderer_ = nullptr;
    minimap_generation_ = 0;
    minimap_w_ = 0;
    minimap_h_ = 0;
    minimap_valid_ = false;
}

ImTextureID IconAtlas::titleHeroTexture() const noexcept {
    return toImTextureId(title_hero_tex_);
}

ImTextureID IconAtlas::parchmentTexture() const noexcept {
    return toImTextureId(parchment_tex_);
}

void IconAtlas::updateMinimap(SDL_Renderer* renderer, const MinimapSnapshot* snapshot) {
    if (renderer == nullptr || snapshot == nullptr || snapshot->width <= 0 || snapshot->height <= 0) {
        minimap_valid_ = false;
        return;
    }

    const size_t expected_bytes =
        static_cast<size_t>(snapshot->width) * static_cast<size_t>(snapshot->height) * 4u;
    if (snapshot->rgba.size() < expected_bytes) {
        minimap_valid_ = false;
        return;
    }

    const bool need_recreate = (minimap_tex_ == nullptr) ||
                               (minimap_renderer_ != renderer) ||
                               (minimap_w_ != snapshot->width) ||
                               (minimap_h_ != snapshot->height);
    if (need_recreate) {
        if (minimap_tex_ != nullptr) {
            SDL_DestroyTexture(minimap_tex_);
            minimap_tex_ = nullptr;
        }
        minimap_tex_ = SDL_CreateTexture(renderer,
                                         SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STREAMING,
                                         snapshot->width,
                                         snapshot->height);
        if (minimap_tex_ == nullptr) {
            minimap_renderer_ = nullptr;
            minimap_w_ = 0;
            minimap_h_ = 0;
            minimap_generation_ = 0;
            minimap_valid_ = false;
            return;
        }
        SDL_SetTextureBlendMode(minimap_tex_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(minimap_tex_, SDL_ScaleModeNearest);
        minimap_renderer_ = renderer;
        minimap_w_ = snapshot->width;
        minimap_h_ = snapshot->height;
        minimap_generation_ = 0;
    }

    if (need_recreate || !minimap_valid_ || minimap_generation_ != snapshot->generation) {
        if (SDL_UpdateTexture(minimap_tex_, nullptr, snapshot->rgba.data(), snapshot->width * 4) == 0) {
            minimap_generation_ = snapshot->generation;
            minimap_valid_ = true;
        }
    }
}

ImTextureID IconAtlas::minimapTexture() const noexcept {
    return minimap_valid_ ? toImTextureId(minimap_tex_) : static_cast<ImTextureID>(0);
}

void IconAtlas::drawIcon(ImDrawList* dl, IconId id, ImVec2 p0, ImVec2 p1, ImU32 tint) const {
    if (dl == nullptr || p1.x <= p0.x || p1.y <= p0.y || id == IconId::Count) {
        return;
    }
    const size_t idx = iconIndex(id);
    if (atlas_tex_ != nullptr && idx < slots_.size() && slots_[idx].valid) {
        const float target_sz = std::max(p1.x - p0.x, p1.y - p0.y);
        SDL_Texture* tex = atlas_tex_;
        ImVec2 uv0 = slots_[idx].uv0;
        ImVec2 uv1 = slots_[idx].uv1;
        if (target_sz <= 20.0f && atlas_tex_16_ != nullptr) {
            tex = atlas_tex_16_;
            uv0 = slots_[idx].uv0_16;
            uv1 = slots_[idx].uv1_16;
        } else if (target_sz <= 40.0f && atlas_tex_32_ != nullptr) {
            tex = atlas_tex_32_;
            uv0 = slots_[idx].uv0_32;
            uv1 = slots_[idx].uv1_32;
        }
        dl->AddImage(toImTextureId(tex), p0, p1, uv0, uv1, tint);
        return;
    }
    drawFallbackVectorIcon(dl, id, p0, p1, tint);
}

} // namespace modern_ui
