#pragma once
#include "modern_ui/contracts.h"
#include <algorithm>
#include <cstdint>
#include <string_view>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>
namespace DFHack { class color_ostream; }
namespace modern_ui {
inline constexpr uint32_t kPhase9DemandMask = kDemandPhase9Nobles | kDemandPhase9Trade |
    kDemandPhase9Diplomacy | kDemandPhase9Missions | kDemandPhase9Justice | kDemandPhase9LogsArtifacts;
inline bool phase9Demanded(const FrontendDemandState& demand) noexcept { return (demand.flags & kPhase9DemandMask)!=0; }
inline bool phase9PrecisionValid(int value) noexcept { return value>=0 && value<=4; }
inline bool phase9IndexValid(int index,size_t count) noexcept { return index>=0 && static_cast<size_t>(index)<count; }
// prison_counter advances once per ten game ticks: 120 units per day, rounded up.
inline int32_t phase9PrisonDays(int32_t counter) noexcept { return counter>0?static_cast<int32_t>((int64_t{counter}+119)/120):0; }
// massst uses kilograms and milligrams; all capacity comparisons retain milligram precision.
inline int64_t phase9MassMg(int whole,int fraction) noexcept { return std::max<int64_t>(0,int64_t{whole}*1000000+fraction); }
// Unit size_cur uses 10 cm³ units, approximated as 10,000 mg each.
inline int64_t phase9UnitFallbackMassMg(int32_t size_cur) noexcept { return std::max<int64_t>(0,int64_t{size_cur})*10000; }
inline int32_t phase9MassKg(int64_t mg) noexcept { return static_cast<int32_t>(std::clamp<int64_t>(mg/1000000,0,INT32_MAX)); }
inline bool phase9CapacityAllows(int64_t load,int64_t removed,int64_t added,int64_t capacity) noexcept {
    return load>=0 && removed>=0 && removed<=load && added>=0 && capacity>=0 &&
        load-removed<=capacity && added<=capacity-(load-removed);
}
inline bool phase9RefreshDue(bool present,uint64_t revision,uint64_t current,bool was_open,uint64_t sequence,uint64_t last) noexcept {
    return !present || revision!=current || !was_open || sequence-last>=32;
}
inline std::string_view phase9LogCategory(std::string_view key) noexcept {
    if(key=="CITIZEN_DEATH" || key=="PET_DEATH" || key=="CITIZEN_MISSING" || key=="PET_MISSING") return "DeathMissing";
    if(key.find("COMBAT")!=key.npos || key.find("BATTLE")!=key.npos || key.find("DODGE")!=key.npos || key.find("STRIKE")!=key.npos || key.find("WRESTL")!=key.npos) return "Combat";
    if(key.find("ARTIFACT")!=key.npos || key.find("MOOD")!=key.npos) return "MoodArtifact";
    if(key.find("CARAVAN")!=key.npos || key.find("TRADE")!=key.npos || key.find("DIPLOMA")!=key.npos || key.find("PETITION")!=key.npos || key.find("LIAISON")!=key.npos) return "TradeDiplomacy";
    return "General";
}
// Mirrors caravan/common.lua; a negative rating means no learned appraisal skill.
struct Phase9Appraisal { int64_t value=0; std::string display="???"; bool exact=false; };
inline Phase9Appraisal phase9Appraise(int64_t value,int rating) {
    if(rating<0) return {};
    constexpr int64_t thresholds[]={0,10,25,50,100,200,500,1000,1500,2000,2500,3000,4000,5000,10000};
    if(rating>=15 || value<thresholds[rating]) return {value,std::to_string(value),true};
    const auto threshold=thresholds[rating]+50;
    int64_t base=999,granularity=1000,estimate=threshold*30;
    bool guess=value>threshold*30;
    if(!guess) {estimate=value;if(value<=threshold) {base=5;granularity=10;} else if(value<=threshold*3) {base=50;granularity=100;} else {base=500;granularity=1000;}}
    estimate=std::max(granularity,((estimate+base)/granularity)*granularity);
    return {estimate,guess?std::to_string(estimate)+"?":"~"+std::to_string(estimate),false};
}
struct Phase9CaravanProbe {
    uintptr_t ptr=0;
    int32_t entity_id=-1;
    uintptr_t sell_prices=0, buy_prices=0;
    int16_t time_remaining=0;
};
class Phase9CaravanVisitTracker {
    struct Visit {
        uintptr_t ptr;
        int32_t entity_id;
        uintptr_t sell_prices, buy_prices;
        int16_t last_time_remaining;
        uint64_t token;
    };
    std::unordered_map<uintptr_t,Visit> active;
    uint64_t next_token=0;
public:
    void sync(const std::vector<Phase9CaravanProbe>& live) {
        std::unordered_map<uintptr_t,Visit> current;
        for(const auto& probe:live) {
            if(!probe.ptr) continue;
            const auto previous=active.find(probe.ptr);
            uint64_t token=0;
            if(previous!=active.end()) {
                const auto& old=previous->second;
                if(old.entity_id==probe.entity_id && old.sell_prices==probe.sell_prices &&
                   old.buy_prices==probe.buy_prices && probe.time_remaining<=old.last_time_remaining)
                    token=old.token;
            }
            if(!token) {
                // Exhaustion must never wrap back to a previously issued visit token.
                if(next_token==UINT64_MAX) throw std::overflow_error("caravan visit tokens exhausted");
                token=++next_token;
            }
            current.emplace(probe.ptr,Visit{probe.ptr,probe.entity_id,probe.sell_prices,probe.buy_prices,probe.time_remaining,token});
        }
        active=std::move(current);
    }
    uint64_t tokenFor(uintptr_t ptr) const noexcept {
        const auto it=active.find(ptr);
        return it==active.end()?0:it->second.token;
    }
};
struct Phase9Cache {
    uint64_t generation=0, revision=1;
    uint64_t nobles_revision=0, trade_revision=0, diplomacy_revision=0, missions_revision=0, justice_revision=0, logs_revision=0;
    uint64_t nobles_sequence=0, trade_sequence=0, diplomacy_sequence=0, missions_sequence=0, justice_sequence=0, logs_sequence=0;
    uint32_t previous_flags=0;
    int32_t selected_trade_depot_id=-1;
    std::shared_ptr<const Phase9NoblesSnapshot> nobles;
    std::shared_ptr<const Phase9TradeSnapshot> trade;
    std::shared_ptr<const Phase9DiplomacySnapshot> diplomacy;
    std::shared_ptr<const Phase9MissionsSnapshot> missions;
    std::shared_ptr<const Phase9JusticeSnapshot> justice;
    std::shared_ptr<const Phase9LogsArtifactsSnapshot> logs;
};
void collectPhase9(Phase9Cache& cache,FortressSnapshot& snapshot,const FrontendDemandState& demand,uint64_t sequence,bool dirty);
bool executePhase9Command(const UiCommand& command,DFHack::color_ostream& out);
}
