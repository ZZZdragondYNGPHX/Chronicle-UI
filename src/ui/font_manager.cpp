#include "font_manager.h"

#include "imgui.h"
#include "imgui_impl_sdlrenderer2.h"
#ifdef IMGUI_ENABLE_FREETYPE
#include "imgui_freetype.h"
#endif

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace modern_ui {

namespace fs = std::filesystem;

namespace {

bool isFontFileUsable(const std::string& path) noexcept {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    const fs::path p(path);
    if (!fs::is_regular_file(p, ec) || ec) {
        return false;
    }
    const std::uintmax_t size = fs::file_size(p, ec);
    if (ec || size < 256) {
        return false;
    }

    std::ifstream file(p, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    std::array<unsigned char, 4> magic{};
    file.read(reinterpret_cast<char*>(magic.data()), static_cast<std::streamsize>(magic.size()));
    if (file.gcount() != 4) {
        return false;
    }

    const bool is_ttf = (magic[0] == 0x00 && magic[1] == 0x01 && magic[2] == 0x00 && magic[3] == 0x00);
    const bool is_otf = (magic[0] == 'O' && magic[1] == 'T' && magic[2] == 'T' && magic[3] == 'O');
    const bool is_ttc = (magic[0] == 't' && magic[1] == 't' && magic[2] == 'c' && magic[3] == 'f');
    const bool is_apple_true = (magic[0] == 't' && magic[1] == 'r' && magic[2] == 'u' && magic[3] == 'e');
    const bool is_apple_typ1 = (magic[0] == 't' && magic[1] == 'y' && magic[2] == 'p' && magic[3] == '1');
    return is_ttf || is_otf || is_ttc || is_apple_true || is_apple_typ1;
}

void resetAtlasForFreeType(ImFontAtlas* atlas) {
    atlas->Clear();
#ifdef IMGUI_ENABLE_FREETYPE
    atlas->FontBuilderIO = ImGuiFreeType::GetBuilderForFreeType();
    atlas->FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;
#endif
}

} // namespace

float FontManager::clampScale(float scale) noexcept {
    return std::clamp(scale, 0.8f, 2.0f);
}

std::vector<std::string> FontManager::collectCandidatePaths(const std::string& custom_font_path,
                                                            const std::string& dfcn_runtime_dir) const {
    std::vector<std::string> candidates;
    candidates.reserve(6);

    auto appendIfUsable = [&candidates](const std::string& path) {
        if (!isFontFileUsable(path)) {
            return;
        }
        if (std::find(candidates.begin(), candidates.end(), path) == candidates.end()) {
            candidates.push_back(path);
        }
    };

    // 1. 用户自定义字体优先
    appendIfUsable(custom_font_path);

    // 2. 系统高清 CJK 字体
    static constexpr std::array<const char*, 4> kSystemCjkFonts = {
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Medium.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
    };
    for (const char* candidate : kSystemCjkFonts) {
        appendIfUsable(candidate);
    }

    // 3. 已发现的 DFCN 目录字体
    if (!dfcn_runtime_dir.empty()) {
        fs::path dfcn_font = fs::path(dfcn_runtime_dir) / "font.otf";
        appendIfUsable(dfcn_font.string());
    }

    return candidates;
}

bool FontManager::rebuild(float ui_scale,
                          const std::string& custom_font_path,
                          const std::string& dfcn_runtime_dir,
                          bool recreate_renderer_texture) {
    ImGuiIO& io = ImGui::GetIO();
    ImFontAtlas* atlas = io.Fonts;
    if (atlas == nullptr) {
        return false;
    }

    if (recreate_renderer_texture) {
        ImGui_ImplSDLRenderer2_DestroyFontsTexture();
    }

    active_scale_ = clampScale(ui_scale);
    const float body_size = 16.0f * active_scale_;
    const float title_size = 18.5f * active_scale_;

    body_font_ = nullptr;
    title_font_ = nullptr;
    active_font_path_.clear();
    io.FontDefault = nullptr;

    bool built = false;
    const std::vector<std::string> candidates = collectCandidatePaths(custom_font_path, dfcn_runtime_dir);
    for (const std::string& candidate : candidates) {
        resetAtlasForFreeType(atlas);
        const ImWchar* ranges = atlas->GetGlyphRangesChineseFull();

        ImFontConfig body_cfg;
        body_cfg.OversampleH = 1;
        body_cfg.OversampleV = 1;
        body_cfg.PixelSnapH = true;
#ifdef IMGUI_ENABLE_FREETYPE
        body_cfg.FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;
#endif
        body_font_ = atlas->AddFontFromFileTTF(candidate.c_str(), body_size, &body_cfg, ranges);
        if (body_font_ != nullptr) {
            ImFontConfig title_cfg = body_cfg;
            title_font_ = atlas->AddFontFromFileTTF(candidate.c_str(), title_size, &title_cfg, ranges);
            if (title_font_ == nullptr) {
                title_font_ = body_font_;
            }

            io.FontDefault = body_font_;
            const bool atlas_ok = atlas->Build();
            if (atlas_ok && body_font_ != nullptr && body_font_->IsLoaded()) {
                if (title_font_ == nullptr || !title_font_->IsLoaded()) {
                    title_font_ = body_font_;
                }
                active_font_path_ = candidate;
                built = true;
                break;
            }
        }

        // 当前候选字体加载或构建失败（例如非字体/损坏文件），立即清空并尝试下一个候选
        body_font_ = nullptr;
        title_font_ = nullptr;
        io.FontDefault = nullptr;
    }

    // 4. 全部外部候选失败时兜底回退到 ImGui 内置默认字体
    if (!built) {
        resetAtlasForFreeType(atlas);
        ImFontConfig default_cfg;
        default_cfg.SizePixels = body_size;
        body_font_ = atlas->AddFontDefault(&default_cfg);
        title_font_ = body_font_;
        io.FontDefault = body_font_;

        const bool atlas_ok = atlas->Build();
        if (atlas_ok && body_font_ != nullptr && body_font_->IsLoaded()) {
            active_font_path_ = "(ImGui Default)";
            built = true;
        } else {
            body_font_ = nullptr;
            title_font_ = nullptr;
            io.FontDefault = nullptr;
            active_font_path_.clear();
            built = false;
        }
    }

    if (!built) {
        return false;
    }

    if (recreate_renderer_texture) {
        return ImGui_ImplSDLRenderer2_CreateFontsTexture();
    }
    return true;
}

} // namespace modern_ui
