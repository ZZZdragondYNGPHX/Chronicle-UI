#pragma once

#include "modern_ui/contracts.h"
#include "imgui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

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
static_assert(static_cast<size_t>(IconId::Count) == 56u, "IconId::Count must remain strictly 56");

// 建筑、挖掘与地形蓝图彩色插画图集枚举（buildings_atlas.png/json，精确 120 项）
enum class BuildingSpriteId : uint16_t {
    // 25 挖掘与标记工具
    DesigMine = 0,
    DesigChannel,
    DesigUpStair,
    DesigDownStair,
    DesigUpDownStair,
    DesigRamp,
    DesigChopTrees,
    DesigGatherPlants,
    DesigSmoothStone,
    DesigEngraveStone,
    DesigCarveFortification,
    DesigCarveTrack,
    DesigTrafficHigh,
    DesigTrafficNormal,
    DesigTrafficLow,
    DesigTrafficRestricted,
    DesigItemForbid,
    DesigItemReclaim,
    DesigItemDump,
    DesigItemUndump,
    DesigItemMelt,
    DesigItemUnmelt,
    DesigItemHide,
    DesigItemUnhide,
    DesigErase,

    // 16 地形建造
    ConsWall,
    ConsFloor,
    ConsRamp,
    ConsUpStair,
    ConsDownStair,
    ConsUpDownStair,
    ConsFortification,
    ConsTrackNS,
    ConsTrackEW,
    ConsTrackNSEW,
    ConsTrackNE,
    ConsTrackNW,
    ConsTrackSE,
    ConsTrackSW,
    ConsTrackRampNS,
    ConsTrackRampEW,

    // 23 生产车间
    WsCarpenter,
    WsFarmer,
    WsMason,
    WsCraftsdwarf,
    WsJeweler,
    WsMetalsmith,
    WsMagmaForge,
    WsBowyer,
    WsMechanic,
    WsSiege,
    WsButcher,
    WsLeatherworks,
    WsTanner,
    WsClothier,
    WsFishery,
    WsStill,
    WsLoom,
    WsQuern,
    WsKennels,
    WsKitchen,
    WsAshery,
    WsDyer,
    WsMillstone,

    // 7 冶炼熔炉
    FurWood,
    FurSmelter,
    FurGlass,
    FurKiln,
    FurMagmaSmelter,
    FurMagmaGlass,
    FurMagmaKiln,

    // 17 生活家具
    FurnBed,
    FurnTable,
    FurnChair,
    FurnCabinet,
    FurnBox,
    FurnCoffin,
    FurnArmorStand,
    FurnWeaponRack,
    FurnStatue,
    FurnWell,
    FurnArcheryTarget,
    FurnTractionBench,
    FurnNestBox,
    FurnHive,
    FurnBookcase,
    FurnSlab,
    FurnTradeDepot,

    // 12 门窗格栅
    DoorDoor,
    DoorFloodgate,
    DoorHatch,
    DoorWallGrate,
    DoorFloorGrate,
    DoorVertBars,
    DoorFloorBars,
    DoorCage,
    DoorChain,
    DoorSupport,
    DoorGlassWindow,
    DoorGemWindow,

    // 4 农田道路桥
    FarmPlot,
    RoadDirt,
    RoadPaved,
    Bridge,

    // 9 陷阱与攻城器械
    TrapLever,
    TrapPressurePlate,
    TrapCage,
    TrapStoneFall,
    TrapWeapon,
    TrapTrackStop,
    SiegeCatapult,
    SiegeBallista,
    SiegeBoltThrower,

    // 7 机械动力组件
    MechGear,
    MechHorizAxle,
    MechVertAxle,
    MechWaterWheel,
    MechWindmill,
    MechScrewPump,
    MechRollers,

    Count,
};
static_assert(static_cast<size_t>(BuildingSpriteId::Count) == 120u,
              "BuildingSpriteId::Count must be exactly 120");

// 角色、访客、敌对与动物肖像图集枚举（portraits_atlas.png/json，精确 32 项）
enum class PortraitSpriteId : uint8_t {
    DwarfMinerM = 0,
    DwarfMinerF,
    DwarfMasonM,
    DwarfMasonF,
    DwarfCarpenterM,
    DwarfCarpenterF,
    DwarfSmithM,
    DwarfSmithF,
    DwarfFarmerM,
    DwarfFarmerF,
    DwarfBrewerCookM,
    DwarfBrewerCookF,
    DwarfCraftJewelerM,
    DwarfCraftJewelerF,
    DwarfDoctorScholarM,
    DwarfDoctorScholarF,
    DwarfSoldierMeleeM,
    DwarfSoldierMeleeF,
    DwarfMarksmanM,
    DwarfMarksmanF,
    DwarfNobleM,
    DwarfNobleF,
    DwarfChild,
    DwarfBaby,
    VisitorHuman,
    VisitorElf,
    HostileGoblin,
    HostileBeast,
    AnimalDog,
    AnimalCat,
    AnimalLivestock,
    AnimalFowlWild,
    Count,
};
static_assert(static_cast<size_t>(PortraitSpriteId::Count) == 32u,
              "PortraitSpriteId::Count must be exactly 32");

// 物品类别、装备槽位、医疗/关系/排班/动作、活动区与贵族纹章图集枚举（items_zones_atlas.png/json，精确 96 项）
enum class ItemZoneSpriteId : uint8_t {
    // 32 物品类别
    ItemBar = 0,
    ItemBoulder,
    ItemOreEconomic,
    ItemBlocks,
    ItemWood,
    ItemCharcoal,
    ItemFoodMeal,
    ItemDrinkBarrel,
    ItemSeeds,
    ItemPlant,
    ItemMeatFish,
    ItemCheeseEgg,
    ItemWeapon,
    ItemArmor,
    ItemAmmo,
    ItemShield,
    ItemFurniture,
    ItemCrafts,
    ItemGem,
    ItemCoins,
    ItemLeather,
    ItemCloth,
    ItemSheet,
    ItemContainer,
    ItemAnimals,
    ItemCorpse,
    ItemRefuse,
    ItemSplint,
    ItemThread,
    ItemCrutch,
    ItemPlaster,
    ItemSoap,

    // 10 装备槽位剪影
    SlotWeapon,
    SlotShield,
    SlotHelm,
    SlotArmor,
    SlotLegs,
    SlotGloves,
    SlotBoots,
    SlotQuiver,
    SlotPack,
    SlotFlask,

    // 24 医疗 / 关系 / 排班 / 动作
    MedDiagnose,
    MedRecovery,
    MedImmobilize,
    MedDressing,
    MedSuture,
    MedCrutch,
    RelSpouse,
    RelFamily,
    RelLover,
    RelFriend,
    RelDeity,
    RelGrudge,
    DutyOff,
    DutyTrain,
    DutyDefend,
    DutyPatrol,
    DutyReady,
    ActFocus,
    ActFollow,
    ActRename,
    ActCopy,
    ActSuspend,
    ActDeconstruct,
    ActExpel,

    // 23 活动区
    ZoneMeeting,
    ZoneBedroom,
    ZoneDining,
    ZoneDormitory,
    ZoneOffice,
    ZoneTomb,
    ZoneHospital,
    ZoneTemple,
    ZoneTavern,
    ZoneLibrary,
    ZoneGuildhall,
    ZonePenPasture,
    ZonePitPond,
    ZoneAnimalTrain,
    ZoneWaterSource,
    ZoneGatherFruit,
    ZoneSand,
    ZoneClay,
    ZoneFishing,
    ZoneDump,
    ZoneBarracks,
    ZoneArchery,
    ZoneDungeon,

    // 7 贵族纹章
    NobleMayor,
    NobleManager,
    NobleBookkeeper,
    NobleBroker,
    NobleChiefMed,
    NobleSheriff,
    NobleBaron,

    Count,
};
static_assert(static_cast<size_t>(ItemZoneSpriteId::Count) == 96u,
              "ItemZoneSpriteId::Count must be exactly 96");

// 领域枚举/字符串 -> 图集精灵映射辅助函数
BuildingSpriteId buildingSpriteForDesignation(DesignationTool tool) noexcept;
BuildingSpriteId buildingSpriteForBlueprint(BlueprintKind kind, int32_t subtype) noexcept;
PortraitSpriteId portraitForUnit(std::string_view race_name,
                                 std::string_view raw_profession,
                                 int8_t sex,
                                 bool is_animal,
                                 int32_t age_years) noexcept;
ItemZoneSpriteId itemZoneSpriteForStockCategory(std::string_view category_key) noexcept;
ItemZoneSpriteId itemZoneSpriteForCivzone(CivzoneKind kind) noexcept;
ItemZoneSpriteId itemZoneSpriteForEquipSlot(size_t slot_idx) noexcept;

// 多图集图标/插画、标题主视觉与实时小地图 SDL_Texture 管理器
class IconAtlas {
public:
    IconAtlas() = default;
    ~IconAtlas();

    IconAtlas(const IconAtlas&) = delete;
    IconAtlas& operator=(const IconAtlas&) = delete;

    // 按 <game_root>/data/chronicle-ui/assets -> <hack_root>/../data/chronicle-ui/assets -> MODERN_UI_SOURCE_DIR/data/assets 顺序加载
    // 返回 ui_atlas 是否加载成功；新增 3 套扩展图集均为可选，缺失时不影响返回值并在绘制时优雅退化
    bool init(SDL_Renderer* renderer, const std::string& game_root, const std::string& hack_root);
    void shutdown(bool destroy_textures = true);

    bool hasAtlas() const noexcept { return ui_atlas_.loaded(); }
    bool hasIconMips() const noexcept { return ui_atlas_.hasMips(); }
    bool hasBuildingsAtlas() const noexcept { return buildings_atlas_.loaded(); }
    bool hasBuildingsMips() const noexcept { return buildings_atlas_.hasMips(); }
    bool hasPortraitsAtlas() const noexcept { return portraits_atlas_.loaded(); }
    bool hasPortraitsMips() const noexcept { return portraits_atlas_.hasMips(); }
    bool hasItemsZonesAtlas() const noexcept { return items_zones_atlas_.loaded(); }
    bool hasItemsZonesMips() const noexcept { return items_zones_atlas_.hasMips(); }
    bool hasTitleHero() const noexcept { return title_hero_tex_ != nullptr; }
    bool hasParchmentTexture() const noexcept { return parchment_tex_ != nullptr; }

    ImTextureID titleHeroTexture() const noexcept;
    ImVec2 titleHeroSize() const noexcept { return title_hero_size_; }
    ImTextureID parchmentTexture() const noexcept;

    // 仅当 generation 或宽高变更时重建/上传小地图纹理（采用 Nearest 采样保持像素锐利）
    void updateMinimap(SDL_Renderer* renderer, const MinimapSnapshot* snapshot);
    ImTextureID minimapTexture() const noexcept;
    ImVec2 minimapSize() const noexcept { return minimap_valid_ ? ImVec2(static_cast<float>(minimap_w_), static_cast<float>(minimap_h_)) : ImVec2(0.0f, 0.0f); }

    // 绘制指定图标/精灵；按目标尺寸自动选择 1x / 0.5x / 0.25x 三级 mip，图集未加载时绘制清晰古籍矢量徽标
    void drawIcon(ImDrawList* dl, IconId id, ImVec2 p0, ImVec2 p1, ImU32 tint = IM_COL32_WHITE) const;
    void drawBuildingIcon(ImDrawList* dl, BuildingSpriteId id, ImVec2 p0, ImVec2 p1, ImU32 tint = IM_COL32_WHITE) const;
    void drawPortrait(ImDrawList* dl, PortraitSpriteId id, ImVec2 p0, ImVec2 p1, ImU32 tint = IM_COL32_WHITE) const;
    void drawItemZoneIcon(ImDrawList* dl, ItemZoneSpriteId id, ImVec2 p0, ImVec2 p1, ImU32 tint = IM_COL32_WHITE) const;

private:
    struct SpriteSlot {
        ImVec2 uv0{0.0f, 0.0f};
        ImVec2 uv1{0.0f, 0.0f};
        ImVec2 uv0_half{0.0f, 0.0f};
        ImVec2 uv1_half{0.0f, 0.0f};
        ImVec2 uv0_quarter{0.0f, 0.0f};
        ImVec2 uv1_quarter{0.0f, 0.0f};
        bool valid = false;
    };

    struct SpriteSheetAtlas {
        SDL_Texture* tex_1x = nullptr;
        SDL_Texture* tex_half = nullptr;
        SDL_Texture* tex_quarter = nullptr;
        int width = 0;
        int height = 0;
        int cell_size = 0;
        std::vector<SpriteSlot> slots;

        bool loaded() const noexcept { return tex_1x != nullptr; }
        bool hasMips() const noexcept { return tex_half != nullptr && tex_quarter != nullptr; }
        void shutdown(bool destroy_textures) noexcept;
        bool draw(ImDrawList* dl, size_t idx, ImVec2 p0, ImVec2 p1, ImU32 tint) const;
    };

    SpriteSheetAtlas ui_atlas_{};
    SpriteSheetAtlas buildings_atlas_{};
    SpriteSheetAtlas portraits_atlas_{};
    SpriteSheetAtlas items_zones_atlas_{};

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
