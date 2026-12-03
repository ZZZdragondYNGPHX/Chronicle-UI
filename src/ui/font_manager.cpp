#include "font_manager.h"

#include "imgui.h"
#include "imgui_impl_sdlrenderer2.h"
#ifdef IMGUI_ENABLE_FREETYPE
#include "imgui_freetype.h"
#endif
#include <SDL.h>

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

bool uploadFontsTextureChecked(ImFontAtlas* atlas) {
    if (atlas == nullptr) {
        return false;
    }
    unsigned char* pixels = nullptr;
    int width = 0;
    int height = 0;
    atlas->GetTexDataAsRGBA32(&pixels, &width, &height);
    if (pixels == nullptr || width <= 0 || height <= 0) {
        return false;
    }
    SDL_ClearError();
    const bool created = ImGui_ImplSDLRenderer2_CreateFontsTexture();
    const char* err = SDL_GetError();
    if (!created || (err != nullptr && err[0] != '\0') || atlas->TexID == 0) {
        ImGui_ImplSDLRenderer2_DestroyFontsTexture();
        return false;
    }
    return true;
}

std::string findFirstUsableSerifHeadingFont() {
    static constexpr std::array<const char*, 4> kSerifHeadingFonts = {
        "/usr/share/fonts/noto-cjk/NotoSerifCJK-SemiBold.ttc",
        "/usr/share/fonts/noto-cjk/NotoSerifCJK-Bold.ttc",
        "/usr/share/fonts/noto-cjk/NotoSerifCJK-Medium.ttc",
        "C:/Windows/Fonts/simsun.ttc",
    };
    for (const char* path : kSerifHeadingFonts) {
        if (isFontFileUsable(path)) {
            return std::string(path);
        }
    }
    return {};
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
    const float display_size = 21.0f * active_scale_;
    const float title_size   = 17.5f * active_scale_;
    const float body_size    = 15.0f * active_scale_;
    const float caption_size = 11.5f * active_scale_;

    display_font_ = nullptr;
    title_font_ = nullptr;
    body_font_ = nullptr;
    caption_font_ = nullptr;
    active_font_path_.clear();
    io.FontDefault = nullptr;

    bool built = false;
    // Font configs retain these pointers across atlas rebuilds.
    static const ImVector<ImWchar> ui_ranges = [atlas] {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(atlas->GetGlyphRangesChineseFull());
        builder.AddText("←↑→↓≤≥☼♀♂");
        ImVector<ImWchar> ranges;
        builder.BuildRanges(&ranges);
        return ranges;
    }();
    // 展示、标题与注脚字阶采用简体常用字集 + 全量静态 UI 补齐字形，避免 200% 缩放时 4 档全量图集溢出
    static const ImVector<ImWchar> compact_ui_ranges = [atlas] {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(atlas->GetGlyphRangesChineseSimplifiedCommon());
        builder.AddText("←↑→↓≤≥☼♀♂·•—…「」『』【】《》矮凿锤锻窖熔炉盾矛弩掘蓄曜驿栈厩阱闸厢舆拟帧渲"
                        "伦冥凹卓囚坞垛垩婴孵宠屉屏崩崽嵌巢徽拽挚擎擒昵晰杖枢栅棱棺椁槛樵沛泞泵渊溃"
                        "溢滞濒烹爵牦狩玄琢瓷皿盔矢砂砧砸硅碱祈祷篷糙绷综缚胫荚菇褐谍账轴辑逻酪钾铋"
                        "锌锚锭镁镍镐镶阈阉雌靴靶鞣颁频饪驯骸黏黝龛");
        ImVector<ImWchar> ranges;
        builder.BuildRanges(&ranges);
        return ranges;
    }();

    constexpr int kMaxAtlasDim = 4096;
    const bool has_valid_custom_font = isFontFileUsable(custom_font_path);
    const std::string serif_heading_path = has_valid_custom_font ? std::string{} : findFirstUsableSerifHeadingFont();

    struct AttemptPlan {
        bool use_serif_heading = false;
        bool body_full_ranges = true;
    };

    const std::vector<std::string> candidates = collectCandidatePaths(custom_font_path, dfcn_runtime_dir);
    for (const std::string& candidate : candidates) {
        const bool try_serif_mix = (!has_valid_custom_font && !serif_heading_path.empty() && serif_heading_path != candidate);
        std::array<AttemptPlan, 3> plans{};
        size_t plan_count = 0;
        if (try_serif_mix) {
            plans[plan_count++] = {true, true};   // ① 衬线标题(tier_ranges) + 无衬线正文(full_ranges)
            plans[plan_count++] = {true, false};  // ② 衬线标题(tier_ranges) + 无衬线正文(tier_ranges)
            plans[plan_count++] = {false, false}; // ③ 单无衬线体(tier_ranges)
        } else {
            plans[plan_count++] = {false, true};  // 单字体(full_ranges)
            plans[plan_count++] = {false, false}; // 单字体(tier_ranges)
        }

        for (size_t attempt = 0; attempt < plan_count; ++attempt) {
            const AttemptPlan& plan = plans[attempt];
            const std::string& heading_path = plan.use_serif_heading ? serif_heading_path : candidate;

            resetAtlasForFreeType(atlas);
            const ImWchar* full_ranges = ui_ranges.Data;
            const ImWchar* tier_ranges = compact_ui_ranges.Data;
            const ImWchar* body_ranges = plan.body_full_ranges ? full_ranges : tier_ranges;

            ImFontConfig base_cfg;
            base_cfg.OversampleH = 1;
            base_cfg.OversampleV = 1;
            base_cfg.PixelSnapH = true;
#ifdef IMGUI_ENABLE_FREETYPE
            base_cfg.FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;
#endif
            body_font_ = atlas->AddFontFromFileTTF(candidate.c_str(), body_size, &base_cfg, body_ranges);
            if (body_font_ != nullptr) {
                ImFontConfig title_cfg = base_cfg;
                title_font_ = atlas->AddFontFromFileTTF(heading_path.c_str(), title_size, &title_cfg, tier_ranges);
                if (title_font_ == nullptr && heading_path != candidate) {
                    title_font_ = atlas->AddFontFromFileTTF(candidate.c_str(), title_size, &title_cfg, tier_ranges);
                }
                if (title_font_ == nullptr) {
                    title_font_ = body_font_;
                }

                ImFontConfig display_cfg = base_cfg;
                display_font_ = atlas->AddFontFromFileTTF(heading_path.c_str(), display_size, &display_cfg, tier_ranges);
                if (display_font_ == nullptr && heading_path != candidate) {
                    display_font_ = atlas->AddFontFromFileTTF(candidate.c_str(), display_size, &display_cfg, tier_ranges);
                }
                if (display_font_ == nullptr) {
                    display_font_ = body_font_;
                }

                ImFontConfig caption_cfg = base_cfg;
                caption_font_ = atlas->AddFontFromFileTTF(candidate.c_str(), caption_size, &caption_cfg, tier_ranges);
                if (caption_font_ == nullptr) {
                    caption_font_ = body_font_;
                }

                // DFCN's CJK font omits native quality and item sex markers.
                static const ImWchar symbol_ranges[] = {0x263c, 0x263c, 0x2640, 0x2640, 0x2642, 0x2642, 0};
                for (const char* symbols : {"/usr/share/fonts/inter/Inter.ttc",
                                            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                            "/usr/share/fonts/TTF/DejaVuSans.ttf",
                                            "C:/Windows/Fonts/seguisym.ttf"}) {
                    if (!isFontFileUsable(symbols)) {
                        continue;
                    }
                    ImFontConfig symbol_cfg = base_cfg;
                    symbol_cfg.MergeMode = true;
                    symbol_cfg.DstFont = body_font_;
                    atlas->AddFontFromFileTTF(symbols, body_size, &symbol_cfg, symbol_ranges);
                    if (title_font_ != body_font_) {
                        symbol_cfg.DstFont = title_font_;
                        atlas->AddFontFromFileTTF(symbols, title_size, &symbol_cfg, symbol_ranges);
                    }
                    if (display_font_ != body_font_) {
                        symbol_cfg.DstFont = display_font_;
                        atlas->AddFontFromFileTTF(symbols, display_size, &symbol_cfg, symbol_ranges);
                    }
                    if (caption_font_ != body_font_) {
                        symbol_cfg.DstFont = caption_font_;
                        atlas->AddFontFromFileTTF(symbols, caption_size, &symbol_cfg, symbol_ranges);
                    }
                    break;
                }

                io.FontDefault = body_font_;
                const bool atlas_ok = atlas->Build();
                const bool dim_ok = (atlas->TexWidth > 0 && atlas->TexWidth <= kMaxAtlasDim &&
                                     atlas->TexHeight > 0 && atlas->TexHeight <= kMaxAtlasDim);
                if (atlas_ok && dim_ok && body_font_ != nullptr && body_font_->IsLoaded()) {
                    const bool tex_ok = recreate_renderer_texture ? uploadFontsTextureChecked(atlas) : true;
                    if (tex_ok) {
                        if (title_font_ == nullptr || !title_font_->IsLoaded()) {
                            title_font_ = body_font_;
                        }
                        if (display_font_ == nullptr || !display_font_->IsLoaded()) {
                            display_font_ = body_font_;
                        }
                        if (caption_font_ == nullptr || !caption_font_->IsLoaded()) {
                            caption_font_ = body_font_;
                        }
                        active_font_path_ = candidate;
                        built = true;
                        break;
                    }
                }
            }

            // 当前尝试失败（例如图集超 4096 上限、渲染纹理上传失败或损坏文件），立即清空并回退到下一档或下一个候选
            display_font_ = nullptr;
            title_font_ = nullptr;
            body_font_ = nullptr;
            caption_font_ = nullptr;
            io.FontDefault = nullptr;
        }
        if (built) {
            break;
        }
    }

    // 4. 全部外部候选失败时兜底回退到 ImGui 内置默认字体
    if (!built) {
        resetAtlasForFreeType(atlas);
        ImFontConfig default_cfg;
        default_cfg.SizePixels = body_size;
        body_font_ = atlas->AddFontDefault(&default_cfg);
        title_font_ = body_font_;
        display_font_ = body_font_;
        caption_font_ = body_font_;
        io.FontDefault = body_font_;

        const bool atlas_ok = atlas->Build();
        if (atlas_ok && body_font_ != nullptr && body_font_->IsLoaded()) {
            const bool tex_ok = recreate_renderer_texture ? uploadFontsTextureChecked(atlas) : true;
            if (tex_ok) {
                active_font_path_ = "(ImGui Default)";
                built = true;
            }
        }
        if (!built) {
            display_font_ = nullptr;
            title_font_ = nullptr;
            body_font_ = nullptr;
            caption_font_ = nullptr;
            io.FontDefault = nullptr;
            active_font_path_.clear();
        }
    }

    return built;
}

} // namespace modern_ui
