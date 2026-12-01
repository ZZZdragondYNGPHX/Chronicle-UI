#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace modern_ui {

struct WorldCoord;

// ============================================================================
// Phase 9 — M9 贵族内政、贸易商队、外交请愿、世界远征、司法地牢、传世神器与战报日志契约
// ============================================================================

enum class CaravanTradeAction : uint8_t {
    Trade = 0,      // 双方公平/让利交易 (校验商人利润、负重上限、道德禁忌与出口禁令)
    OfferGift = 1,  // 将选中的本要塞站内货物无偿赠予商队 (提升商队心情与文明好感)
    SeizeGoods = 2, // 强行扣押非母国商队的选中货物 (标记被盗、触怒商队)
};

enum class SquadMissionKind : uint8_t {
    Pillage = 0,         // 劫掠物资与牲畜 (SITE_INVASION + PILLAGE)
    Raid = 1,            // 突袭侦察/袭扰 (SITE_INVASION + RAID)
    DemandTribute = 2,   // 勒索一次性贡品 (SITE_INVASION + DEMAND_TRIBUTE)
    RecoverArtifact = 3, // 寻回流落外地的神器 (RECOVER_ARTIFACT)
};

// ----------------------------------------------------------------------------
// 1) 贵族与行政官面板快照模型 (Nobles & Administrators)
// ----------------------------------------------------------------------------

struct NoblePositionEntry {
    int32_t entity_id = -1;       // plotinfo->group_id (本要塞政府) 或 plotinfo->civ_id (母国文明)
    bool is_civ_level = false;    // true 表示母国文明级头衔 (如君主/公爵/伯爵/男爵)
    int32_t assignment_id = -1;   // entity_position_assignment::id (-1 表示尚未生成槽位但可创建的职位)
    int32_t position_id = -1;     // entity_position::id
    std::string position_code;    // 如 "EXPEDITION_LEADER", "MAYOR", "MANAGER", "BOOKKEEPER", "BROKER", "CHIEF_MEDICAL_DWARF", "SHERIFF", "CAPTAIN_OF_THE_GUARD"
    std::string raw_title;        // 英文头衔名
    std::string display_title;    // UTF-8 头衔名
    int32_t holder_unit_id = -1;  // -1 表示空缺或不在本地地图
    int32_t holder_hf_id = -1;    // -1 表示空缺
    std::string holder_name;
    bool holder_on_site = false;
    bool is_elected = false;
    bool can_appoint = false;
    std::string cannot_appoint_reason;
    // 房间与家具等级/件数需求满足状态
    int32_t req_office = 0;
    int32_t cur_office = 0;
    int32_t req_bedroom = 0;
    int32_t cur_bedroom = 0;
    int32_t req_dining = 0;
    int32_t cur_dining = 0;
    int32_t req_tomb = 0;
    int32_t cur_tomb = 0;
    int32_t req_boxes = 0;
    int32_t cur_boxes = 0;
    int32_t req_cabinets = 0;
    int32_t cur_cabinets = 0;
    int32_t req_racks = 0;
    int32_t cur_racks = 0;
    int32_t req_stands = 0;
    int32_t cur_stands = 0;
    bool demands_satisfied = true;
    // 通过种族/种姓/性别/成年市民校验的合法候选人 unit_id 升序列表
    std::vector<int32_t> eligible_unit_ids;
};

struct NobleCandidateEntry {
    int32_t unit_id = -1;
    int32_t hf_id = -1;
    std::string display_name;
    std::string raw_profession;
    int32_t organizer_rating = -1;     // ORGANIZATIONAL (管理员/账房相关)
    int32_t record_keeper_rating = -1; // RECORD_KEEPING (账房总管核心技能)
    int32_t appraiser_rating = -1;     // APPRAISAL (贸易总管估价核心技能)
    int32_t negotiator_rating = -1;    // NEGOTIATION / PERSUASION / JUDGE_INTENT 最高值
    int32_t diagnostician_rating = -1; // DIAGNOSTICIAN (首席医师核心技能)
    int32_t combat_guard_rating = -1;  // 警长/卫队长格斗与威慑相关最高等级
};

struct NobleMandateEntry {
    int32_t mandate_index = -1;
    int32_t noble_unit_id = -1;
    std::string noble_name;
    std::string mode_key;         // "Export" (禁止出口) | "Make" (勒令制造) | "Guild" (行会诉求)
    std::string item_summary;
    int16_t amount_remaining = 0;
    int16_t amount_total = 0;
    int32_t days_remaining = 0;
};

struct Phase9NoblesSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    int32_t fortress_rank = 0;               // 0..5 (哨站..大都会)
    int32_t citizen_count = 0;
    int32_t bookkeeper_precision_level = 0;  // 0..4 对应 nearest_10 .. all_accurate (-1 为 NONE)
    int32_t bookkeeper_accuracy_pct = 0;     // plotinfo->nobles.bookkeeper_precision (0..100)
    bool has_bookkeeper = false;
    bool has_manager = false;
    bool has_broker = false;
    bool has_chief_medical_dwarf = false;
    bool has_sheriff_or_captain = false;
    int32_t unsatisfied_demand_count = 0;
    int32_t active_mandate_count = 0;
    std::vector<NoblePositionEntry> positions;
    std::vector<NobleCandidateEntry> candidates;
    std::vector<NobleMandateEntry> mandates;
};

// ----------------------------------------------------------------------------
// 2) 贸易站搬运与商队以物易物面板快照模型 (Trade Depot & Caravan Barter)
// ----------------------------------------------------------------------------

struct TradeDepotEntry {
    int32_t building_id = -1;
    std::string display_name;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    bool constructed = false;
    bool trader_requested = false; // trade_flags.bits.trader_requested
    bool anyone_can_trade = false; // trade_flags.bits.anyone_can_trade
    bool broker_present = false;
    std::string broker_name;
    int32_t broker_appraisal_skill = 0;
    bool appraisal_exact = false;
    int32_t in_depot_item_count = 0;
    int32_t pending_haul_item_count = 0;
};

struct DepotMarkableItemEntry {
    int32_t item_id = -1;
    std::string category_key; // "BAR", "CRAFTS", "FOOD", "WEAPON", "ARMOR", "FURNITURE", "GEM", "CONTAINER", "OTHER"
    std::string raw_name;
    std::string display_name;
    int32_t stack_size = 1;
    int32_t exact_value = 0;
    std::string value_display; // 有估价技能时显示精确值，否则显示模糊星级/区间
    int32_t weight_kg = 0;
    int32_t quality = 0;
    bool in_depot = false;         // 已运抵选中贸易站内
    bool marked_for_depot = false; // 已下达 BringItemToDepot 搬运任务或已在站内待交易
    bool is_container = false;
    bool export_banned = false;    // 命中贵族禁止出口政令 (Mandate::Export)
};

struct BarterGoodEntry {
    int32_t item_id = -1;
    int32_t container_item_id = -1; // -1 表示顶层货物；>=0 表示容器内子物品
    std::string category_key;
    std::string raw_name;
    std::string display_name;
    int32_t stack_size = 1;
    int32_t exact_value = 0;
    std::string value_display;
    bool value_exact = false;
    int32_t weight_kg = 0;
    int64_t weight_mg = 0;
    int32_t quality = 0;
    bool is_container = false;
    bool ethical_violation = false; // 触犯商队种族伦理禁忌（如向精灵出售木制品或关笼活体动物）
    bool export_banned = false;     // 命中本要塞贵族出口禁令
};

struct CaravanSummaryEntry {
    int32_t caravan_index = -1; // 在 plotinfo->caravans 中的下标
    int32_t entity_id = -1;
    uint64_t caravan_token = 0; // 单次商队到访唯一会话令牌（区分同文明不同批次）
    std::string civ_name;
    int8_t trade_state = 0;     // 0=None, 1=Approaching, 2=AtDepot, 3=Leaving, 4=Stuck
    int32_t days_remaining = 0;
    int32_t total_capacity_kg = 0;
    int32_t current_load_kg = 0;
    int64_t total_capacity_mg = 0;
    int64_t current_load_mg = 0;
    int32_t import_value = 0;
    int32_t export_value = 0;
    int32_t offer_value = 0;
    int32_t mood = 50;
    bool is_mountainhome = false;
    bool is_tribute = false;
    bool seized = false;
    bool offended = false;
    bool animal_ethics = false; // 拒绝购买笼装动物/动物制品
    bool wood_ethics = false;   // 拒绝购买木制/植物砍伐品
    bool still_unloading = false;
    bool ready_to_barter = false;
    std::string status_hint;
    std::vector<BarterGoodEntry> merchant_goods;
    std::vector<BarterGoodEntry> fortress_depot_goods;
};

struct Phase9TradeSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    int32_t active_depot_id = -1;
    int32_t at_depot_caravan_count = 0;
    std::vector<TradeDepotEntry> depots;
    std::vector<DepotMarkableItemEntry> depot_candidates;
    std::vector<CaravanSummaryEntry> caravans;
};

// ----------------------------------------------------------------------------
// 3) 外交联络官协定与访客请愿面板快照模型 (Diplomacy & Petitions)
// ----------------------------------------------------------------------------

struct ImportRequestItemEntry {
    int32_t category_id = -1; // df::entity_sell_category
    int32_t entry_index = -1;
    std::string category_key;
    std::string raw_name;
    std::string display_name;
    int8_t priority = 0;      // 0..4 (0=不请求, 1..4 递增溢价)
    int32_t price_pct = 100;
};

struct ExportQuotaItemEntry {
    int32_t entry_index = -1;
    std::string raw_name;
    std::string display_name;
    int8_t priority = 0;
    int32_t price_pct = 100; // (price * 100) / 128
};

struct CivRelationEntry {
    int32_t entity_id = -1;
    std::string civ_name;
    std::string race_name;
    std::string relation_key; // "Motherland" | "Peace" | "Allies" | "War"
    bool is_mountainhome = false;
    bool at_war = false;
};

struct PetitionEntry {
    int32_t agreement_id = -1;
    bool is_pending = false;   // 位于 plotinfo->petitions 待批复
    bool is_fulfilled = false; // 场所请愿已达标完成
    std::string kind_key;      // "Residency" | "Citizenship" | "Temple" | "Guildhall" | "Other"
    int32_t applicant_unit_id = -1;
    std::string applicant_name;
    std::string applicant_race;
    std::string target_detail; // 神明/教派名、行会职业或居留用途（佣兵/艺人/学者）
    int32_t tier = 1;          // 1=普通神殿/行会(2000价值), 2=宏伟神殿建筑群/大行会(10000价值)
    int32_t year = 0;
    std::string status_summary;
    bool can_approve = false;
    bool can_reject = false;
};

struct Phase9DiplomacySnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    bool active_meeting = false;
    int32_t meeting_index = -1;
    int32_t diplomat_civ_id = -1;
    std::string diplomat_civ_name;
    std::string diplomat_name;
    bool can_edit_import_requests = false;
    bool can_conclude_meeting = false;
    int32_t pending_petition_count = 0;
    int32_t unfulfilled_agreement_count = 0;
    std::vector<ImportRequestItemEntry> import_requests;
    std::vector<ExportQuotaItemEntry> export_quotas;
    std::vector<CivRelationEntry> relations;
    std::vector<PetitionEntry> petitions;
};

// ----------------------------------------------------------------------------
// 4) 世界地图军团远征与神器寻回面板快照模型 (World Map Squad Missions)
// ----------------------------------------------------------------------------

struct MissionSquadStatusEntry {
    int32_t squad_id = -1;
    std::string display_name;
    int32_t soldier_count = 0;
    int32_t assigned_army_controller_id = -1;
    bool on_mission = false;
    bool off_map_traveling = false;
    std::string mission_kind_key; // "None" | "Pillage" | "Raid" | "DemandTribute" | "RecoverArtifact" | "Other"
    int32_t target_site_id = -1;
    std::string target_site_name;
    int32_t target_artifact_id = -1;
    std::string target_artifact_name;
    bool can_dispatch = false;
    bool can_cancel_pre_departure = false;
};

struct WorldSiteTargetEntry {
    int32_t site_id = -1;
    std::string raw_name;
    std::string display_name;
    std::string site_type_key;
    std::string owner_civ_name;
    bool is_own_civ = false;
    bool at_war = false;
    int32_t region_x = 0;
    int32_t region_y = 0;
    int32_t distance_tiles = 0;
    int32_t known_artifact_count = 0;
};

struct RecoverableArtifactTarget {
    int32_t artifact_id = -1;
    std::string display_name;
    std::string item_summary;
    int32_t site_id = -1;
    std::string site_name;
    int32_t distance_tiles = 0;
};

struct Phase9MissionsSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    int32_t fort_site_id = -1;
    std::string fort_site_name;
    int32_t fort_region_x = 0;
    int32_t fort_region_y = 0;
    int32_t active_mission_count = 0;
    std::vector<MissionSquadStatusEntry> squads;
    std::vector<WorldSiteTargetEntry> target_sites;
    std::vector<RecoverableArtifactTarget> remote_artifacts;
};

// ----------------------------------------------------------------------------
// 5) 司法、审讯、定罪与地牢监禁面板快照模型 (Justice & Dungeon)
// ----------------------------------------------------------------------------

struct CrimeWitnessEntry {
    int32_t witness_unit_id = -1;
    int32_t witness_hf_id = -1;
    std::string witness_name;
    int32_t accused_unit_id = -1;
    std::string accused_name;
    int32_t reported_year = 0;
    bool interrogation_queued = false;
    bool already_interviewed = false;
};

struct CrimeSuspectOption {
    int32_t unit_id = -1;
    int32_t hf_id = -1;
    std::string display_name;
    std::string raw_profession;
    bool is_accused = false;
    bool interrogation_queued = false;
    bool already_interviewed = false;
};

struct CrimeCaseEntry {
    int32_t crime_id = -1;
    std::string crime_type_key;
    std::string crime_caption;
    bool discovered = false;
    bool needs_trial = false;
    bool sentenced = false;
    int32_t event_year = 0;
    int32_t discovered_year = 0;
    int32_t victim_unit_id = -1;
    std::string victim_name;
    int32_t accused_unit_id = -1;
    std::string accused_name;
    int32_t convicted_unit_id = -1;
    std::string convicted_name;
    std::string stolen_item_name;
    std::string punishment_summary;
    std::vector<CrimeWitnessEntry> witnesses;
    std::vector<CrimeSuspectOption> suspect_options;
};

struct ActiveSentenceEntry {
    int32_t criminal_unit_id = -1;
    std::string criminal_name;
    std::string officer_name;
    int16_t beating_strikes = 0;
    int16_t hammer_strikes = 0;
    int32_t prison_days_remaining = 0;
    int32_t chain_building_id = -1;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
};

struct Phase9JusticeSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    bool justice_active = false;
    int32_t sheriff_unit_id = -1;
    std::string sheriff_name;
    std::string sheriff_role_title;
    int32_t open_case_count = 0;
    int32_t dungeon_zone_count = 0;
    int32_t total_prison_cages = 0;
    int32_t free_prison_cages = 0;
    int32_t total_prison_chains = 0;
    int32_t free_prison_chains = 0;
    std::vector<CrimeCaseEntry> crimes;
    std::vector<ActiveSentenceEntry> active_sentences;
};

// ----------------------------------------------------------------------------
// 6) 传世神器台账与战报/历史事件日志快照模型 (Artifacts & Combat/Event Logs)
// ----------------------------------------------------------------------------

struct DisplayPedestalOption {
    int32_t building_id = -1;
    std::string display_name;
    std::string location_name;
    int32_t displayed_count = 0;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
};

struct ArtifactLedgerEntry {
    int32_t artifact_id = -1;
    int32_t item_id = -1;
    std::string display_name;
    std::string item_description;
    std::string creator_name;
    int32_t value = 0;
    bool on_local_map = false;
    int32_t x = -30000;
    int32_t y = -30000;
    int32_t z = -30000;
    int32_t holder_unit_id = -1;
    std::string holder_name;
    int32_t assigned_pedestal_id = -1;
    std::string assigned_pedestal_name;
    std::string remote_site_name;
    bool stolen_or_missing = false;
};

struct LogReportEntry {
    int32_t report_id = -1;
    std::string category_key; // "Combat" | "MoodArtifact" | "TradeDiplomacy" | "General"
    std::string type_key;     // ENUM_KEY_STR(announcement_type, type)
    std::string raw_text;
    int32_t year = 0;
    int32_t time = 0;
    int32_t repeat_count = 1; // r->repeat_count + 1
    bool is_announcement = false;
    int32_t pos_x = -30000;
    int32_t pos_y = -30000;
    int32_t pos_z = -30000;
    int32_t pos2_x = -30000;
    int32_t pos2_y = -30000;
    int32_t pos2_z = -30000;
};

struct Phase9LogsArtifactsSnapshot {
    uint64_t generation = 0;
    double collect_us = 0.0;
    int32_t local_artifact_count = 0;
    int32_t combat_report_count = 0;
    std::vector<ArtifactLedgerEntry> artifacts;
    std::vector<DisplayPedestalOption> pedestals;
    std::vector<LogReportEntry> reports;
};

// ----------------------------------------------------------------------------
// 7) Phase 9 命令载荷
// ----------------------------------------------------------------------------

struct Phase9CommandPayload {
    // 1) Nobles: AppointNoblePosition / SetBookkeeperPrecision
    int32_t entity_id = -1;
    int32_t assignment_id = -1;
    int32_t position_id = -1;
    int32_t unit_id = -1;           // -1 表示卸任空缺；>=0 表示任命目标成年市民
    int32_t precision_level = 4;    // 0..4 (nearest_10 .. all_accurate)

    // 2) Trade: SetTradeDepotFlags / SetItemTradeMark / ExecuteCaravanTrade
    int32_t depot_building_id = -1;
    bool trader_requested = false;
    bool anyone_can_trade = false;
    bool mark_for_trade = true;
    int32_t caravan_index = 0;
    int32_t caravan_entity_id = -1;
    uint64_t caravan_token = 0;
    CaravanTradeAction trade_action = CaravanTradeAction::Trade;
    std::vector<int32_t> merchant_item_ids; // 选中的商队货物 item_id 列表
    std::vector<int32_t> fortress_item_ids; // 选中的本要塞货物 item_id 列表（亦供批量搬运标记复用）

    // 3) Diplomacy & Petitions: SetDiplomacyImportPriority / ConcludeDiplomacyMeeting / ResolvePetition
    int32_t meeting_index = 0;
    int32_t sell_category_id = 0;
    int32_t sell_entry_index = 0;
    int8_t import_priority = 0;     // 0..4
    int32_t agreement_id = -1;
    bool approve_petition = true;

    // 4) World Map Missions: DispatchSquadMission / CancelSquadMission
    int32_t squad_id = -1;
    SquadMissionKind mission_kind = SquadMissionKind::Raid;
    int32_t target_site_id = -1;
    int32_t target_artifact_id = -1;

    // 5) Justice: ScheduleInterrogation / ConvictCrimeSuspect
    int32_t crime_id = -1;
    int32_t target_hf_id = -1;      // 证人/嫌疑人历史人物 ID (供传唤审讯队列)
    bool queue_interrogation = true;

    // 6) Artifacts: AssignArtifactPedestal
    int32_t artifact_item_id = -1;
    int32_t pedestal_building_id = -1; // -1 表示从展示台解绑；>=0 表示绑定至指定展示台
};

} // namespace modern_ui
