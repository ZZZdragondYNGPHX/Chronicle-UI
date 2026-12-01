#pragma once

#include <string>
#include <vector>

struct ImFont;

namespace modern_ui {

// 字体图集管理器：FreeType LightHinting + 中文全字集自动探测与按需重建
class FontManager {
public:
    FontManager() = default;

    // 仅在 init() 或用户显式更改缩放/自定义字体路径时调用（必须在 ImGui::NewFrame 之前）
    bool rebuild(float ui_scale,
                 const std::string& custom_font_path,
                 const std::string& dfcn_runtime_dir,
                 bool recreate_renderer_texture);

    ImFont* bodyFont() const noexcept { return body_font_; }
    ImFont* titleFont() const noexcept { return title_font_; }
    float activeScale() const noexcept { return active_scale_; }
    const std::string& activeFontPath() const noexcept { return active_font_path_; }

    static float clampScale(float scale) noexcept;

private:
    std::vector<std::string> collectCandidatePaths(const std::string& custom_font_path,
                                                   const std::string& dfcn_runtime_dir) const;

    ImFont* body_font_ = nullptr;
    ImFont* title_font_ = nullptr;
    float active_scale_ = 1.0f;
    std::string active_font_path_;
};

} // namespace modern_ui
