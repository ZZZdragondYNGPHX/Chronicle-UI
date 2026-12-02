#pragma once

#include <string>
#include <vector>

struct ImFont;

namespace modern_ui {

// 字体图集管理器：FreeType LightHinting + 4 档字阶（展示/标题/正文/注脚）+ 中文自动探测与按需重建
class FontManager {
public:
    FontManager() = default;

    // 仅在 init() 或用户显式更改缩放/自定义字体路径时调用（必须在 ImGui::NewFrame 之前）
    bool rebuild(float ui_scale,
                 const std::string& custom_font_path,
                 const std::string& dfcn_runtime_dir,
                 bool recreate_renderer_texture);

    ImFont* displayFont() const noexcept { return display_font_; }
    ImFont* titleFont() const noexcept { return title_font_; }
    ImFont* bodyFont() const noexcept { return body_font_; }
    ImFont* captionFont() const noexcept { return caption_font_; }
    float activeScale() const noexcept { return active_scale_; }
    const std::string& activeFontPath() const noexcept { return active_font_path_; }

    static float clampScale(float scale) noexcept;

private:
    std::vector<std::string> collectCandidatePaths(const std::string& custom_font_path,
                                                   const std::string& dfcn_runtime_dir) const;

    ImFont* display_font_ = nullptr;
    ImFont* title_font_ = nullptr;
    ImFont* body_font_ = nullptr;
    ImFont* caption_font_ = nullptr;
    float active_scale_ = 1.0f;
    std::string active_font_path_;
};

} // namespace modern_ui
