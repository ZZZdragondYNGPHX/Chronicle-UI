#pragma once

#include "modern_ui/contracts.h"
#include "imgui.h"

#include <array>
#include <cstdint>
#include <string>

struct SDL_Renderer;
struct SDL_Texture;

namespace modern_ui {

enum class IconId : uint8_t {
    Dig = 0,
    Build,
    Mechanism,
    Stockpile,
    Zone,
    Burrow,
    Labor,
    Orders,
    Military,
    Layers,
    Stocks,
    Nobles,
    Trade,
    Diplomacy,
    Missions,
    Justice,
    Artifacts,
    Logs,
    SystemMenu,
    Settings,
    Glossary,
    Play,
    Pause,
    SpeedFast,
    ZUp,
    ZDown,
    ZoomIn,
    ZoomOut,
    Population,
    Drink,
    Food,
    Wood,
    Fuel,
    Bed,
    Wounded,
    MoodHappy,
    MoodNeutral,
    MoodStressed,
    MoodCrisis,
    SeasonSpring,
    SeasonSummer,
    SeasonAutumn,
    SeasonWinter,
    AlertCrisis,
    AlertWarning,
    AlertInfo,
    Minimap,
    Clear,
    CatTerrain,
    CatWorkshop,
    CatFurnace,
    CatFurniture,
    CatDoors,
    CatFarmRoad,
    CatTraps,
    CatMechanical,
    Count,
};

// 图标图集、标题主视觉与实时小地图 SDL_Texture 管理器
class IconAtlas {
public:
    IconAtlas() = default;
    ~IconAtlas();

    IconAtlas(const IconAtlas&) = delete;
    IconAtlas& operator=(const IconAtlas&) = delete;

    // 按 <game_root>/data/modern-ui/assets -> <hack_root>/../data/modern-ui/assets -> MODERN_UI_SOURCE_DIR/data/assets 顺序加载
    bool init(SDL_Renderer* renderer, const std::string& game_root, const std::string& hack_root);
    void shutdown(bool destroy_textures = true);

    bool hasAtlas() const noexcept { return atlas_tex_ != nullptr; }
    bool hasIconMips() const noexcept { return atlas_tex_32_ != nullptr && atlas_tex_16_ != nullptr; }
    bool hasTitleHero() const noexcept { return title_hero_tex_ != nullptr; }
    bool hasParchmentTexture() const noexcept { return parchment_tex_ != nullptr; }

    ImTextureID titleHeroTexture() const noexcept;
    ImVec2 titleHeroSize() const noexcept { return title_hero_size_; }
    ImTextureID parchmentTexture() const noexcept;

    // 仅当 generation 或宽高变更时重建/上传小地图纹理（采用 Nearest 采样保持像素锐利）
    void updateMinimap(SDL_Renderer* renderer, const MinimapSnapshot* snapshot);
    ImTextureID minimapTexture() const noexcept;
    ImVec2 minimapSize() const noexcept { return minimap_valid_ ? ImVec2(static_cast<float>(minimap_w_), static_cast<float>(minimap_h_)) : ImVec2(0.0f, 0.0f); }

    // 绘制指定图标；按目标尺寸自动选择 16/32/64 级 mip，图集未加载时自动绘制简洁矢量几何占位
    void drawIcon(ImDrawList* dl, IconId id, ImVec2 p0, ImVec2 p1, ImU32 tint = IM_COL32_WHITE) const;

private:
    struct IconSlot {
        ImVec2 uv0{0.0f, 0.0f};
        ImVec2 uv1{0.0f, 0.0f};
        ImVec2 uv0_32{0.0f, 0.0f};
        ImVec2 uv1_32{0.0f, 0.0f};
        ImVec2 uv0_16{0.0f, 0.0f};
        ImVec2 uv1_16{0.0f, 0.0f};
        bool valid = false;
    };

    SDL_Texture* atlas_tex_ = nullptr;
    SDL_Texture* atlas_tex_32_ = nullptr;
    SDL_Texture* atlas_tex_16_ = nullptr;
    int atlas_w_ = 0;
    int atlas_h_ = 0;
    std::array<IconSlot, static_cast<size_t>(IconId::Count)> slots_{};

    SDL_Texture* parchment_tex_ = nullptr;

    SDL_Texture* title_hero_tex_ = nullptr;
    ImVec2 title_hero_size_{0.0f, 0.0f};

    SDL_Texture* minimap_tex_ = nullptr;
    SDL_Renderer* minimap_renderer_ = nullptr;
    uint64_t minimap_generation_ = 0;
    int minimap_w_ = 0;
    int minimap_h_ = 0;
    bool minimap_valid_ = false;
};

} // namespace modern_ui
