#include "phase9_civic_trade_ledgers.h"
#include "ColorText.h"
#include "MiscUtils.h"
#include "modules/Buildings.h"
#include "modules/Items.h"
#include "modules/Job.h"
#include "modules/Maps.h"
#include "modules/Materials.h"
#include "modules/Translation.h"
#include "modules/Units.h"
#include "modules/World.h"
#include "df/abstract_building.h"
#include "df/abstract_building_contents.h"
#include "df/abstract_building_templest.h"
#include "df/abstract_building_guildhallst.h"
#include "df/agreement.h"
#include "df/agreement_details.h"
#include "df/agreement_details_data_location.h"
#include "df/agreement_details_data_residency.h"
#include "df/agreement_details_data_citizenship.h"
#include "df/agreement_party.h"
#include "df/army.h"
#include "df/army_controller.h"
#include "df/army_controller_goal_site_invasionst.h"
#include "df/army_controller_goal_recover_artifactst.h"
#include "df/artifact_record.h"
#include "df/building_actual.h"
#include "df/building_cagest.h"
#include "df/building_chainst.h"
#include "df/building_civzonest.h"
#include "df/building_display_furniturest.h"
#include "df/building_tradedepotst.h"
#include "df/buildingitemst.h"
#include "df/caravan_state.h"
#include "df/caste_raw.h"
#include "df/creature_raw.h"
#include "df/crime.h"
#include "df/entity_buy_prices.h"
#include "df/entity_buy_requests.h"
#include "df/entity_position.h"
#include "df/entity_position_assignment.h"
#include "df/entity_raw.h"
#include "df/entity_sell_prices.h"
#include "df/entity_sell_requests.h"
#include "df/entity_site_link.h"
#include "df/gamest.h"
#include "df/game_mode.h"
#include "df/general_ref_building_display_furniturest.h"
#include "df/general_ref_building_holderst.h"
#include "df/general_ref_entity_itemownerst.h"
#include "df/general_ref_entity_stolenst.h"
#include "df/global_objects.h"
#include "df/histfig_entity_link_former_memberst.h"
#include "df/histfig_entity_link_former_positionst.h"
#include "df/histfig_entity_link_memberst.h"
#include "df/histfig_entity_link_positionst.h"
#include "df/historical_entity.h"
#include "df/historical_figure.h"
#include "df/historical_figure_info.h"
#include "df/history_event_add_hf_entity_linkst.h"
#include "df/history_event_change_hf_statest.h"
#include "df/history_event_remove_hf_entity_linkst.h"
#include "df/incident_hfid.h"
#include "df/item.h"
#include "df/item_constructed.h"
#include "df/itemimprovement.h"
#include "df/builtin_mats.h"
#include "df/entity_recipe.h"
#include "df/plant_raw.h"
#include "df/plant_growth.h"
#include "df/nemesis_record.h"
#include "df/job.h"
#include "df/mandate.h"
#include "df/map_block.h"
#include "df/meeting_diplomat_info.h"
#include "df/meeting_event.h"
#include "df/plotinfost.h"
#include "df/punishment.h"
#include "df/report.h"
#include "df/specific_ref.h"
#include "df/squad.h"
#include "df/squad_order_raid_sitest.h"
#include "df/squad_order_retrieve_artifactst.h"
#include "df/squad_position.h"
#include "df/state_profilest.h"
#include "df/unit.h"
#include "df/unit_relationship_type.h"
#include "df/unit_soul.h"
#include "df/unit_skill.h"
#include "df/unit_inventory_item.h"
#include "df/witness_reportst.h"
#include "df/world.h"
#include "df/world_data.h"
#include "df/diplomacy_statest.h"
#include "df/army_nemesisst.h"
#include "df/army_camp_profilest.h"
#include "df/itemdef.h"
#include "df/material.h"
#include <map>
#include <chrono>
#include <set>
#include <unordered_set>

namespace modern_ui {
namespace {
using namespace DFHack;
// Accessed only on the simulation thread; tokens survive map unloads.
Phase9CaravanVisitTracker caravan_tracker;
void syncCaravanTokens() {
    std::vector<Phase9CaravanProbe> live;
    if(World::IsSiteLoaded() && df::global::world && df::global::plotinfo) {
        live.reserve(df::global::plotinfo->caravans.size());
        for(auto c:df::global::plotinfo->caravans) if(c)
            live.push_back({reinterpret_cast<uintptr_t>(c),c->entity,
                reinterpret_cast<uintptr_t>(c->sell_prices),reinterpret_cast<uintptr_t>(c->buy_prices),c->time_remaining});
    }
    caravan_tracker.sync(live);
}
using df::global::world;
using df::global::plotinfo;
using df::global::game;
using PF=df::entity_position_flags;
using PR=df::entity_position_responsibility;
using BT=df::building_type;
bool fail(color_ostream& out,const std::string& error) { out.printerr("chronicle-ui: {}\n",error); return false; }
template<class T,class V> bool has(const std::vector<T>& v,const V& value) { return std::find(v.begin(),v.end(),value)!=v.end(); }
template<class T> void insertId(std::vector<T>& v,T value) { if(!has(v,value)) v.insert(std::lower_bound(v.begin(),v.end(),value),value); }
template<class T> void insertObject(std::vector<T*>& v,T* value) {
    if(!has(v,value)) v.insert(std::lower_bound(v.begin(),v.end(),value,[](T* a,T* b){return a->id<b->id;}),value);
}
bool complete(df::building* b) { return b && !b->flags.bits.almost_deleted && b->getBuildStage()>=b->getMaxBuildStage(); }
bool local(df::unit* u) { return u && Units::isAlive(u) && !u->flags1.bits.inactive && Maps::isValidTilePos(Units::getPosition(u)); }
std::string name(df::unit* u) { if(!u) return {};auto visible=Units::getVisibleName(u);return DF2UTF(Translation::translateName(visible?visible:&u->name,false)); }
std::string hfName(int id) { auto h=df::historical_figure::find(id);return h?DF2UTF(Translation::translateName(&h->name,false)):std::string(); }
std::string entityName(int id) { auto e=df::historical_entity::find(id);return e?DF2UTF(Translation::translateName(&e->name,false)):std::string(); }
std::string siteName(int id) { auto s=df::world_site::find(id);return s?DF2UTF(Translation::translateName(&s->name,false)):std::string(); }
std::string bname(df::building* b) { return b?DF2UTF(Buildings::getName(b)):std::string(); }
std::string itemName(df::item* item) { return item?DF2UTF(Items::getDescription(item,0,true)):std::string(); }
df::unit* hfUnit(int hf) { auto h=df::historical_figure::find(hf);return h?df::unit::find(h->unit_id):nullptr; }
int skill(df::unit* u,df::job_skill id) { return u?Units::getNominalSkill(u,id):-1; }
bool hasAppraisal(df::unit* u) {
    if(!u || !u->status.current_soul) return false;
    for(auto skill:u->status.current_soul->skills) if(skill && skill->id==df::job_skill::APPRAISAL) return true;
    return false;
}
bool candidate(df::unit* u) { return local(u) && Units::isCitizen(u) && Units::isAdult(u) && !u->flags1.bits.caged && !u->flags1.bits.chained && !u->counters.unconscious; }
std::vector<df::unit*> candidates() { std::vector<df::unit*> r;for(auto u:world->units.active) if(candidate(u)) r.push_back(u);return r; }
bool eligible(df::unit* u,df::entity_position* p) {
    if(!candidate(u)) return false;
    if(p->flags.is_set(PF::GENDER_MALE) && u->sex!=1) return false;
    if(p->flags.is_set(PF::GENDER_FEMALE) && u->sex!=0) return false;
    auto raw=df::creature_raw::find(u->race);
    auto caste=raw && phase9IndexValid(u->caste,raw->caste.size())?raw->caste[u->caste]:nullptr;
    if(!p->allowed_creature.empty() && (!caste || !has(p->allowed_creature,caste->index))) return false;
    if(caste && has(p->rejected_creature,caste->index)) return false;
    auto matches=[&](const std::vector<std::string*>& classes) {
        if(!caste) return false;
        for(auto a:classes) if(a) for(auto b:caste->creature_class) if(b && *a==*b) return true;
        return false;
    };
    return (p->allowed_class.empty() || matches(p->allowed_class)) && !matches(p->rejected_class);
}
df::entity_position* position(df::historical_entity* ent,int id) {
    if(ent) for(auto p:ent->positions.own) if(p && p->id==id) return p;
    return nullptr;
}
bool localAssignment(df::historical_entity* ent,df::entity_position_assignment* a) {
    if(ent->id==plotinfo->group_id) return true;
    if(a && local(hfUnit(a->histfig))) return true;
    auto site=df::world_site::find(plotinfo->site_id);
    if(a && site) for(auto link:site->entity_links) if(link && link->entity_id==ent->id && link->position_profile_id==a->id) return true;
    return false;
}
bool hasDepot() { for(auto b:world->buildings.other.TRADE_DEPOT) if(complete(b)) return true;return false; }
int population() { int n=0;for(auto u:world->units.active) if(local(u) && Units::isCitizen(u)) ++n;return n; }
std::string appointmentReason(df::historical_entity* ent,df::entity_position* p,int pop,bool market) {
    if(p->flags.is_set(PF::HAS_BEEN_REPLACED)) return "该职位已被更高级职位替代";
    if(p->flags.is_set(PF::ELECTED)) return "该职位由市民选举产生";
    if(p->flags.is_set(PF::MILITARY_SCREEN_ONLY) || p->squad_size>0) return "请在军团界面任命军队指挥官";
    if(ent->id!=plotinfo->group_id) return "母国头衔由母国任命或继承";
    if(pop<p->requires_population) return "要塞人口尚未达到任命要求";
    if(p->flags.is_set(PF::REQUIRES_MARKET) && !market) return "需要完工的贸易站";
    if(p->appointed_by.empty()) return {};
    for(size_t idx=0;idx<p->appointed_by.size();++idx) {
        if(p->appointed_by[idx]==-1) return {};
        int aeid=idx<p->appointed_by_civ.size() && p->appointed_by_civ[idx]>=0?p->appointed_by_civ[idx]:ent->id;
        auto aent=df::historical_entity::find(aeid);if(!aent) continue;
        for(auto a:aent->positions.assignments) if(a && a->position_id==p->appointed_by[idx] && local(hfUnit(a->histfig))) return {};
    }
    return "有权任命该职位的上级官员当前不在要塞";
}
void roomDemands(NoblePositionEntry& r,df::entity_position* p,df::unit* holder) {
    r.req_office=p->required_office;r.req_bedroom=p->required_bedroom;r.req_dining=p->required_dining;r.req_tomb=p->required_tomb;
    r.req_boxes=p->required_boxes;r.req_cabinets=p->required_cabinets;r.req_racks=p->required_racks;r.req_stands=p->required_stands;
    std::unordered_set<int> counted;
    if(holder) for(auto b:world->buildings.other.ACTIVITY_ZONE) {
        auto z=virtual_cast<df::building_civzonest>(b);
        if(!z || z->assigned_unit_id!=holder->id) continue;
        int value=z->getPersonalValue(holder);
        switch(z->type) {
        case df::civzone_type::Office:r.cur_office=std::max(r.cur_office,value);break;
        case df::civzone_type::Bedroom:r.cur_bedroom=std::max(r.cur_bedroom,value);break;
        case df::civzone_type::DiningHall:r.cur_dining=std::max(r.cur_dining,value);break;
        case df::civzone_type::Tomb:r.cur_tomb=std::max(r.cur_tomb,value);break;
        default:continue;
        }
        for(auto f:z->contained_buildings) if(complete(f) && counted.insert(f->id).second) switch(f->getType()) {
            case BT::Box:++r.cur_boxes;break;case BT::Cabinet:++r.cur_cabinets;break;
            case BT::Weaponrack:++r.cur_racks;break;case BT::Armorstand:++r.cur_stands;break;default:break;
        }
    }
    r.demands_satisfied=r.cur_office>=r.req_office && r.cur_bedroom>=r.req_bedroom && r.cur_dining>=r.req_dining && r.cur_tomb>=r.req_tomb && r.cur_boxes>=r.req_boxes && r.cur_cabinets>=r.req_cabinets && r.cur_racks>=r.req_racks && r.cur_stands>=r.req_stands;
}
std::shared_ptr<Phase9NoblesSnapshot> collectNobles() {
    auto s=std::make_shared<Phase9NoblesSnapshot>();s->fortress_rank=plotinfo->fortress_rank;
    s->citizen_count=population();s->bookkeeper_precision_level=plotinfo->nobles.bookkeeper_settings;s->bookkeeper_accuracy_pct=plotinfo->nobles.bookkeeper_precision;
    auto people=candidates();bool market=hasDepot();
    for(auto u:people) {
        NobleCandidateEntry r;r.unit_id=u->id;r.hf_id=u->hist_figure_id;r.display_name=name(u);r.raw_profession=Units::getProfessionName(u,true);
        r.organizer_rating=skill(u,df::job_skill::ORGANIZATION);r.record_keeper_rating=skill(u,df::job_skill::RECORD_KEEPING);r.appraiser_rating=skill(u,df::job_skill::APPRAISAL);
        r.negotiator_rating=std::max({skill(u,df::job_skill::NEGOTIATION),skill(u,df::job_skill::PERSUASION),skill(u,df::job_skill::JUDGING_INTENT)});
        r.diagnostician_rating=skill(u,df::job_skill::DIAGNOSE);r.combat_guard_rating=std::max(skill(u,df::job_skill::WRESTLING),skill(u,df::job_skill::INTIMIDATION));s->candidates.push_back(std::move(r));
    }
    for(int eid:{plotinfo->group_id,plotinfo->civ_id}) {
        auto ent=df::historical_entity::find(eid);if(!ent) continue;
        for(auto p:ent->positions.own) if(p) {
            int count=0;
            auto add=[&](df::entity_position_assignment* a) {
                if(ent->id!=plotinfo->group_id && !localAssignment(ent,a)) return;
                NoblePositionEntry r;r.entity_id=eid;r.is_civ_level=eid!=plotinfo->group_id;r.assignment_id=a?a->id:-1;r.position_id=p->id;r.position_code=p->code;
                r.raw_title=p->name[0];r.display_title=DF2UTF(r.raw_title);r.is_elected=p->flags.is_set(PF::ELECTED);
                r.holder_hf_id=a?a->histfig:-1;auto u=hfUnit(r.holder_hf_id);r.holder_on_site=local(u);r.holder_unit_id=r.holder_on_site?u->id:-1;r.holder_name=hfName(r.holder_hf_id);
                if(r.holder_hf_id>=0) {
                    auto hf=df::historical_figure::find(r.holder_hf_id);int sex=hf?hf->sex:u?u->sex:-1;
                    if(sex==0 && !p->name_female[0].empty()) r.raw_title=p->name_female[0];
                    else if(sex==1 && !p->name_male[0].empty()) r.raw_title=p->name_male[0];
                    r.display_title=DF2UTF(r.raw_title);
                }
                r.cannot_appoint_reason=appointmentReason(ent,p,s->citizen_count,market);r.can_appoint=r.cannot_appoint_reason.empty();
                for(auto c:people) if(eligible(c,p) && df::historical_figure::find(c->hist_figure_id)) r.eligible_unit_ids.push_back(c->id);
                std::sort(r.eligible_unit_ids.begin(),r.eligible_unit_ids.end());roomDemands(r,p,r.holder_on_site?u:nullptr);
                if(r.holder_hf_id>=0) s->unsatisfied_demand_count+=(r.cur_office<r.req_office)+(r.cur_bedroom<r.req_bedroom)+(r.cur_dining<r.req_dining)+(r.cur_tomb<r.req_tomb)+(r.cur_boxes<r.req_boxes)+(r.cur_cabinets<r.req_cabinets)+(r.cur_racks<r.req_racks)+(r.cur_stands<r.req_stands);
                if(r.holder_on_site) { s->has_bookkeeper|=p->responsibilities[PR::ACCOUNTING];s->has_manager|=p->responsibilities[PR::MANAGE_PRODUCTION];s->has_broker|=p->responsibilities[PR::TRADE];s->has_chief_medical_dwarf|=p->responsibilities[PR::HEALTH_MANAGEMENT];s->has_sheriff_or_captain|=p->responsibilities[PR::LAW_ENFORCEMENT]; }
                s->positions.push_back(std::move(r));
            };
            for(auto a:ent->positions.assignments) if(a && a->position_id==p->id) {++count;add(a);}
            if(p->number>0 && count<p->number && eid==plotinfo->group_id && !p->flags.is_set(PF::HAS_BEEN_REPLACED)) add(nullptr);
        }
    }
    int index=0;for(auto m:world->mandates.all) { int i=index++;if(!m) continue;
        NobleMandateEntry r;r.mandate_index=i;r.noble_unit_id=m->unit?m->unit->id:-1;r.noble_name=name(m->unit);r.mode_key=ENUM_KEY_STR(mandate_type,m->mode);
        r.item_summary=ENUM_KEY_STR(item_type,m->item_type);MaterialInfo mat(m->mat_type,m->mat_index);if(mat.isValid()) r.item_summary+=" / "+DF2UTF(mat.toString());
        r.amount_remaining=m->amount_remaining;r.amount_total=m->amount_total;r.days_remaining=std::max(0,(m->timeout_limit-m->timeout_counter)/120);s->mandates.push_back(std::move(r));
    }
    s->active_mandate_count=static_cast<int>(s->mandates.size());return s;
}
template<class E> void history(E* e) { e->id=(*df::global::hist_event_next_id)++;e->year=*df::global::cur_year;e->seconds=*df::global::cur_year_tick;world->history.events.push_back(e); }
bool appoint(const Phase9CommandPayload& p,color_ostream& out) {
    if(p.unit_id < -1 || p.assignment_id < -1) return fail(out,"职位与候选人编号无效");
    auto ent=df::historical_entity::find(p.entity_id);auto pos=position(ent,p.position_id);
    if(!pos || (ent->id!=plotinfo->group_id && ent->id!=plotinfo->civ_id)) return fail(out,"职位不属于本要塞政府");
    auto reason=appointmentReason(ent,pos,population(),hasDepot());if(!reason.empty()) return fail(out,reason);
    if(!df::global::cur_year || !df::global::cur_year_tick || !df::global::hist_event_next_id) return fail(out,"历史事件计数器不可用");
    df::entity_position_assignment* a=nullptr;int count=0;
    for(auto v:ent->positions.assignments) if(v) {if(v->id==p.assignment_id) a=v;if(v->position_id==pos->id) ++count;}
    if((p.assignment_id>=0 && (!a || a->position_id!=pos->id)) || (p.assignment_id<0 && (pos->number<=0 || count>=pos->number))) return fail(out,"职位槽位已变化，请刷新后重试");
    auto unit=p.unit_id>=0?df::unit::find(p.unit_id):nullptr;
    auto nh=unit?df::historical_figure::find(unit->hist_figure_id):nullptr;
    if(p.unit_id>=0 && (!eligible(unit,pos) || !nh)) return fail(out,"候选人必须是符合该职位限制的清醒成年市民，且拥有历史人物记录");
    if(a && nh && a->histfig==nh->id) return false;
    if(nh && pos->number==1) for(auto v:ent->positions.assignments) if(v && v!=a && v->position_id==pos->id && v->histfig==nh->id) return fail(out,"该市民已经担任此单人职位");
    if(!nh && (!a || a->histfig<0)) return false;
    // All candidate and slot checks complete before touching the old holder.
    if(!a) {a=new df::entity_position_assignment();a->id=ent->positions.next_assignment_id++;a->position_id=pos->id;a->assigned_army_controller_id=-1;a->position_vector_idx=static_cast<int>(std::find(ent->positions.own.begin(),ent->positions.own.end(),pos)-ent->positions.own.begin());insertObject(ent->positions.assignments,a);}
    auto oh=df::historical_figure::find(a->histfig);auto old=oh?hfUnit(oh->id):nullptr;
    if(oh) {
        int start=*df::global::cur_year;
        std::erase_if(oh->entity_links,[&](auto link) {auto l=virtual_cast<df::histfig_entity_link_positionst>(link);if(!l || l->entity_id!=ent->id || l->assignment_id!=a->id) return false;start=l->start_year;delete l;return true;});
        auto former=df::allocate<df::histfig_entity_link_former_positionst>();former->entity_id=ent->id;former->assignment_id=a->id;former->start_year=start;former->end_year=*df::global::cur_year;former->link_strength=100;oh->entity_links.push_back(former);
        auto event=df::allocate<df::history_event_remove_hf_entity_linkst>();event->civ=ent->id;event->histfig=oh->id;event->link_type=df::histfig_entity_link_type::POSITION;event->position_id=pos->id;history(event);
        a->histfig2=oh->id;
    }
    a->histfig=-1;
    if(nh) {
        a->histfig=nh->id;a->histfig2=nh->id;
        auto l=df::allocate<df::histfig_entity_link_positionst>();l->entity_id=ent->id;l->assignment_id=a->id;l->assignment_vector_idx=static_cast<int>(std::find(ent->positions.assignments.begin(),ent->positions.assignments.end(),a)-ent->positions.assignments.begin());l->start_year=*df::global::cur_year;l->link_strength=100;nh->entity_links.push_back(l);
        auto event=df::allocate<df::history_event_add_hf_entity_linkst>();event->civ=ent->id;event->histfig=nh->id;event->link_type=df::histfig_entity_link_type::POSITION;event->position_id=pos->id;history(event);
    }
    // Inserting a slot can shift cached indexes in every existing position link.
    for(size_t i=0;i<ent->positions.assignments.size();++i) {auto slot=ent->positions.assignments[i];if(!slot) continue;auto hf=df::historical_figure::find(slot->histfig);if(hf) for(auto link:hf->entity_links) if(auto l=virtual_cast<df::histfig_entity_link_positionst>(link);l && l->entity_id==ent->id && l->assignment_id==slot->id) l->assignment_vector_idx=static_cast<int>(i);}
    if(old) Units::setAutomaticProfessions(old);
    if(unit) Units::setAutomaticProfessions(unit);
    // The untyped nobles.flags has no verified recalc bit; use the defined entity flags.
    plotinfo->nobles.manager_cooldown=0;plotinfo->nobles.bookkeeper_cooldown=0;ent->flags.bits.make_nems_check_positions=true;ent->flags.bits.possible_evaluate_position_profile=true;ent->flags.bits.possible_appointable_position_profile=true;ent->flags.bits.calculated_best_appointment_precedence=false;
    return true;
}
std::vector<df::item*> itemTree(df::item* root) {
    std::vector<df::item*> result;if(!root) return result;
    std::unordered_set<int> seen;result.push_back(root);seen.insert(root->id);
    for(size_t i=0;i<result.size();++i) {std::vector<df::item*> children;Items::getContainedItems(result[i],&children);for(auto child:children) if(child && seen.insert(child->id).second) result.push_back(child);}
    return result;
}
int64_t weightImpl(df::item* item,std::unordered_set<df::item*>& seen) {
    if(!item || !seen.insert(item).second) return 0;
    // DF's cached item mass already includes contents and carried units.
    if(item->flags.bits.weight_computed) return phase9MassMg(item->weight.whole,item->weight.fraction);
    item->calculateWeight();
    int64_t total=phase9MassMg(item->weight.whole,item->weight.fraction);
    for(auto ref:item->general_refs) {
        if(!ref) continue;
        switch(ref->getType()) {
        case df::general_ref_type::CONTAINS_ITEM:
            total+=weightImpl(ref->getItem(),seen);
            break;
        case df::general_ref_type::CONTAINS_UNIT:
        case df::general_ref_type::UNIT_RIDER:
            if(auto u=ref->getUnit()) {
                if(u->flags3.bits.weight_computed) total+=phase9MassMg(u->weight.whole,u->weight.fraction);
                else {
                    total+=phase9UnitFallbackMassMg(u->body.size_info.size_cur);
                    for(auto inv:u->inventory) if(inv) total+=weightImpl(inv->item,seen);
                }
            }
            break;
        default:break;
        }
    }
    return total;
}
int64_t weight(df::item* item) {
    std::unordered_set<df::item*> seen;
    return weightImpl(item,seen);
}
int value(df::item* item,df::caravan_state* caravan=nullptr) {
    int64_t total=0;for(auto i:itemTree(item)) total+=Items::getValue(i,caravan);return static_cast<int>(std::clamp<int64_t>(total,0,INT32_MAX));
}
bool banned(df::item* item) {for(auto i:itemTree(item)) if(!Items::checkMandates(i)) return true;return false;}
std::string category(df::item* i) {
    switch(i->getType()) {
    case df::item_type::BAR:return "BAR";case df::item_type::WEAPON:return "WEAPON";
    case df::item_type::ARMOR:case df::item_type::HELM:case df::item_type::SHOES:case df::item_type::GLOVES:case df::item_type::PANTS:case df::item_type::SHIELD:return "ARMOR";
    case df::item_type::FOOD:case df::item_type::MEAT:case df::item_type::FISH:case df::item_type::DRINK:case df::item_type::PLANT:return "FOOD";
    case df::item_type::SMALLGEM:case df::item_type::ROUGH:return "GEM";
    case df::item_type::BIN:case df::item_type::BARREL:case df::item_type::BOX:case df::item_type::BAG:case df::item_type::CAGE:return "CONTAINER";
    case df::item_type::FIGURINE:case df::item_type::AMULET:case df::item_type::RING:case df::item_type::BRACELET:return "CRAFTS";
    case df::item_type::BED:case df::item_type::CHAIR:case df::item_type::TABLE:case df::item_type::CABINET:return "FURNITURE";
    default:return "OTHER";
    }
}
df::building_tradedepotst* depot(int id) {auto b=virtual_cast<df::building_tradedepotst>(df::building::find(id));return complete(b)?b:nullptr;}
df::unit* officer(PR responsibility) {
    for(int eid:{plotinfo->group_id,plotinfo->civ_id}) {auto e=df::historical_entity::find(eid);if(!e) continue;
        for(auto a:e->positions.assignments) if(a && localAssignment(e,a)) {auto p=position(e,a->position_id);auto u=hfUnit(a->histfig);if(p && p->responsibilities[responsibility] && local(u)) return u;}}
    return nullptr;
}
df::unit* traderAtDepot(df::building_tradedepotst* b) {
    auto broker=officer(PR::TRADE);
    for(auto u:world->units.active) if(local(u) && Units::isCitizen(u) && (b->trade_flags.bits.anyone_can_trade || u==broker)) {
        auto pos=Units::getPosition(u);auto j=u->job.current_job;
        if(pos.z==b->z && pos.x>=b->x1 && pos.x<=b->x2 && pos.y>=b->y1 && pos.y<=b->y2 && j && j->job_type==df::job_type::TradeAtDepot && Job::getHolder(j)==b) return u;
    }
    return nullptr;
}
bool ethicReject(df::caravan_state* c,df::ethic_type type) {
    auto e=df::historical_entity::find(c->entity);if(!e || !e->entity_raw) return false;
    auto response=e->entity_raw->ethic[type];
    return (response>=df::ethic_response::MISGUIDED && response<=df::ethic_response::UNTHINKABLE) || (type==df::ethic_type::KILL_ANIMAL && (response==df::ethic_response::JUSTIFIED_IF_SELF_DEFENSE || response==df::ethic_response::JUSTIFIED_IF_EXTREME_REASON));
}
bool woodMaterial(int type,int index) {
    if(type==df::builtin_mats::GLASS_CLEAR || type==df::builtin_mats::GLASS_CRYSTAL) return true;
    MaterialInfo mat(type,index);return mat.isValid() && mat.mode==MaterialInfo::Plant && mat.material &&
        (mat.material->flags.is_set(df::material_flags::WOOD) || mat.material->flags.is_set(df::material_flags::STRUCTURAL_PLANT_MAT));
}
bool woodProduct(df::item* i) {
    if(i->flags2.bits.grown) return false;
    bool wood=false;
    switch(i->getType()) {
    case df::item_type::SMALLGEM:case df::item_type::BLOCKS:case df::item_type::ROUGH:case df::item_type::BOULDER:
    case df::item_type::CORPSE:case df::item_type::CORPSEPIECE:case df::item_type::REMAINS:case df::item_type::MEAT:
    case df::item_type::FISH:case df::item_type::FISH_RAW:case df::item_type::VERMIN:case df::item_type::PET:
    case df::item_type::SEEDS:case df::item_type::PLANT:case df::item_type::SKIN_TANNED:case df::item_type::PLANT_GROWTH:
    case df::item_type::DRINK:case df::item_type::CHEESE:case df::item_type::FOOD:case df::item_type::COIN:
    case df::item_type::GLOB:case df::item_type::ROCK:case df::item_type::EGG:break;
    case df::item_type::BAR: {
        auto type=i->getMaterial();MaterialInfo mat(i);
        wood=type==df::builtin_mats::POTASH || type==df::builtin_mats::ASH || type==df::builtin_mats::PEARLASH ||
            (type==df::builtin_mats::COAL && i->getMaterialIndex()==1) || mat.mode==MaterialInfo::Creature;break;
    }
    case df::item_type::LIQUID_MISC:wood=i->getMaterial()==df::builtin_mats::LYE;break;
    case df::item_type::WEAPON: {MaterialInfo mat(i);wood=woodMaterial(i->getMaterial(),i->getMaterialIndex()) || (mat.isValid() && mat.mode==MaterialInfo::Inorganic && mat.material && !mat.material->flags.is_set(df::material_flags::IS_METAL));break;}
    default:wood=woodMaterial(i->getMaterial(),i->getMaterialIndex());break;
    }
    if(wood) return true;
    if(auto crafted=virtual_cast<df::item_constructed>(i)) for(auto imp:crafted->improvements) if(imp && woodMaterial(imp->mat_type,imp->mat_index)) return true;
    return false;
}
bool ethics(df::item* item,df::caravan_state* c) {
    bool animals=ethicReject(c,df::ethic_type::KILL_ANIMAL),trees=ethicReject(c,df::ethic_type::KILL_PLANT);
    for(auto i:itemTree(item)) {
        if(animals && (i->isAnimalProduct() || Items::getGeneralRef(i,df::general_ref_type::CONTAINS_UNIT))) return true;
        if(trees && woodProduct(i)) return true;
    }
    return false;
}
bool belongsToCaravan(df::item* i,df::caravan_state* c) {
    for(auto ref:i->general_refs) if(auto owner=virtual_cast<df::general_ref_entity_itemownerst>(ref);owner && owner->entity_id==c->entity) return true;
    auto holder=Items::getHolderUnit(i);
    return holder && ((holder->civ_id==c->entity && holder->flags1.bits.merchant) || has(c->animals,holder->id));
}
bool depotStored(df::building_tradedepotst* b,df::item* item) {
    for(auto ci:b->contained_items) if(ci && ci->item==item && static_cast<int>(ci->use_mode)==0) return true;
    return false;
}
bool canTradeFortressSubtree(df::item* root,df::building_tradedepotst* active_depot,bool allow_export_banned) {
    if(!root) return false;
    for(auto it:itemTree(root)) {
        if(it->flags.bits.removed || it->flags.bits.garbage_collect || it->flags.bits.construction || it->flags.bits.trader ||
           it->flags.bits.owned || it->flags.bits.artifact || it->flags.bits.spider_web || it->flags.bits.in_job ||
           Items::getSpecificRef(it,df::specific_ref_type::JOB) || Items::getOwner(it)) return false;
        for(auto ref:it->general_refs) switch(ref->getType()) {
        case df::general_ref_type::IS_ARTIFACT:case df::general_ref_type::UNIT_HOLDER:return false;
        case df::general_ref_type::BUILDING_HOLDER:
            if(!active_depot || ref->getBuilding()!=active_depot || !depotStored(active_depot,root)) return false;
            break;
        case df::general_ref_type::CONTAINS_UNIT: {
            auto u=ref->getUnit();
            if(!u || !Units::isAlive(u) || !Units::isAnimal(u) || u->relationship_ids[df::unit_relationship_type::PetOwner]>=0) return false;
            break;
        }
        default:break;
        }
        if(!allow_export_banned && !Items::checkMandates(it)) return false;
    }
    return true;
}
std::vector<df::item*> depotGoods(df::building_tradedepotst* b,df::caravan_state* c,bool merchant) {
    std::vector<df::item*> r;std::unordered_set<int> seen;if(!b) return r;
    for(auto ci:b->contained_items) if(ci && ci->item && static_cast<int>(ci->use_mode)==0) {
        auto i=ci->item;if(Items::getContainer(i) || !seen.insert(i->id).second) continue;
        if(merchant?(i->flags.bits.trader && belongsToCaravan(i,c)):(i->flags.bits.in_building && canTradeFortressSubtree(i,b,true))) r.push_back(i);
    }
    return r;
}
bool unloading(df::caravan_state* c) {
    for(auto u:world->units.active) if(local(u) && ((u->civ_id==c->entity && u->flags1.bits.merchant) || has(c->animals,u->id)))
        for(auto inv:u->inventory) if(inv && inv->item) for(auto i:itemTree(inv->item)) if(i->flags.bits.trader) return true;
    return false;
}
int64_t caravanLoad(df::caravan_state* c) {
    int64_t total=0;
    for(auto i:world->items.other.IN_PLAY) if(i && i->flags.bits.trader && !i->flags.bits.removed && !i->flags.bits.garbage_collect && !Items::getContainer(i) && belongsToCaravan(i,c)) total+=weight(i);
    return total;
}
df::job* itemJob(df::item* i) {auto r=Items::getSpecificRef(i,df::specific_ref_type::JOB);return r?r->data.job:nullptr;}
bool marked(df::item* i,df::building_tradedepotst* b) {auto j=itemJob(i);return j && j->job_type==df::job_type::BringItemToDepot && Job::getHolder(j)==b;}
BarterGoodEntry barterGood(df::item* item,df::caravan_state* caravan,int rating) {
    BarterGoodEntry r;r.item_id=item->id;r.category_key=category(item);r.raw_name=Items::getDescription(item,0,true);r.display_name=DF2UTF(r.raw_name);r.stack_size=item->getStackSize();r.quality=item->getQuality();
    auto appraisal=phase9Appraise(rating<0?0:value(item,caravan),rating);r.exact_value=appraisal.value;r.value_display=appraisal.display;r.value_exact=appraisal.exact;r.weight_mg=weight(item);r.weight_kg=phase9MassKg(r.weight_mg);r.is_container=r.category_key=="CONTAINER" || Items::getGeneralRef(item,df::general_ref_type::CONTAINS_ITEM)!=nullptr;
    r.export_banned=banned(item);r.ethical_violation=ethics(item,caravan);return r;
}
std::shared_ptr<Phase9TradeSnapshot> collectTrade(int selected) {
    auto s=std::make_shared<Phase9TradeSnapshot>();auto active=depot(selected);
    if(!active) for(auto b:world->buildings.other.TRADE_DEPOT) if(complete(b)) {active=virtual_cast<df::building_tradedepotst>(b);break;}
    if(active) s->active_depot_id=active->id;
    for(auto raw:world->buildings.other.TRADE_DEPOT) if(auto b=virtual_cast<df::building_tradedepotst>(raw);b && !b->flags.bits.almost_deleted) {
        TradeDepotEntry r;r.building_id=b->id;r.display_name=bname(b);r.x=b->centerx;r.y=b->centery;r.z=b->z;r.constructed=complete(b);r.trader_requested=b->trade_flags.bits.trader_requested;r.anyone_can_trade=b->trade_flags.bits.anyone_can_trade;
        auto trader=traderAtDepot(b);r.broker_present=trader!=nullptr;r.broker_name=name(trader?trader:officer(PR::TRADE));r.broker_appraisal_skill=std::max(0,skill(trader,df::job_skill::APPRAISAL));r.appraisal_exact=hasAppraisal(trader);
        for(auto ci:b->contained_items) if(ci && ci->item && static_cast<int>(ci->use_mode)==0 && !ci->item->flags.bits.trader && ci->item->flags.bits.in_building && !Items::getContainer(ci->item)) ++r.in_depot_item_count;
        s->depots.push_back(std::move(r));
    }
    auto trader=active?traderAtDepot(active):nullptr;
    int rating=hasAppraisal(trader)?skill(trader,df::job_skill::APPRAISAL):-1;
    if(active) {
        std::vector<df::item*> priority,other;
        std::unordered_set<int> stored;for(auto ci:active->contained_items) if(ci && ci->item && static_cast<int>(ci->use_mode)==0) stored.insert(ci->item->id);
        for(auto i:world->items.other.IN_PLAY) if(i && !i->flags.bits.trader && !i->flags.bits.removed && !i->flags.bits.garbage_collect && !i->flags.bits.construction && !Items::getContainer(i) && (!Items::getHolderUnit(i) || marked(i,active))) {
            bool at=Items::getHolderBuilding(i)==active && stored.contains(i->id), pending=marked(i,active);
            if(at) {if(canTradeFortressSubtree(i,active,true)) priority.push_back(i);}
            else if(pending) priority.push_back(i);
            else if(!i->flags.bits.in_building && Items::canTradeWithContents(i) && canTradeFortressSubtree(i,active,true)) other.push_back(i);
        }
        // Rank only by disclosed estimates; unappraised candidates use stable item IDs.
        std::vector<std::pair<int,df::item*>> ranked;ranked.reserve(other.size());for(auto i:other) ranked.emplace_back(static_cast<int>(phase9Appraise(rating<0?0:value(i),rating).value),i);
        auto cmp=[](const auto& a,const auto& b){return a.first!=b.first?a.first>b.first:a.second->id<b.second->id;};
        std::sort(ranked.begin(),ranked.end(),cmp);for(auto& entry:ranked) priority.push_back(entry.second);
        for(auto i:priority) {DepotMarkableItemEntry r;r.item_id=i->id;r.category_key=category(i);r.raw_name=Items::getDescription(i,0,true);r.display_name=DF2UTF(r.raw_name);r.stack_size=i->getStackSize();auto appraisal=phase9Appraise(rating<0?0:value(i),rating);r.exact_value=appraisal.value;r.value_display=appraisal.display;r.weight_kg=phase9MassKg(weight(i));r.quality=i->getQuality();r.in_depot=Items::getHolderBuilding(i)==active && stored.contains(i->id);r.marked_for_depot=marked(i,active) || (r.in_depot && i->flags.bits.in_building);r.is_container=r.category_key=="CONTAINER" || Items::getGeneralRef(i,df::general_ref_type::CONTAINS_ITEM)!=nullptr;r.export_banned=banned(i);
            if(marked(i,active)) for(auto& d:s->depots) if(d.building_id==active->id) ++d.pending_haul_item_count;
            s->depot_candidates.push_back(std::move(r));}
    }
    for(size_t idx=0;idx<plotinfo->caravans.size();++idx) if(auto c=plotinfo->caravans[idx]) {
        CaravanSummaryEntry r;r.caravan_token=caravan_tracker.tokenFor(reinterpret_cast<uintptr_t>(c));r.caravan_index=static_cast<int>(idx);r.entity_id=c->entity;r.civ_name=entityName(c->entity);r.trade_state=c->trade_state;r.days_remaining=std::max(0,int(c->time_remaining)/120);r.total_capacity_mg=phase9MassMg(c->total_capacity.whole,c->total_capacity.fraction);r.current_load_mg=caravanLoad(c);r.total_capacity_kg=phase9MassKg(r.total_capacity_mg);r.current_load_kg=phase9MassKg(r.current_load_mg);r.import_value=c->import_value;r.export_value=c->export_value_total;r.offer_value=c->offer_value;r.mood=c->mood;
        r.is_mountainhome=c->entity==plotinfo->civ_id;r.is_tribute=c->flags.bits.tribute;r.seized=c->flags.bits.seized;r.offended=c->flags.bits.offended;r.animal_ethics=ethicReject(c,df::ethic_type::KILL_ANIMAL);r.wood_ethics=ethicReject(c,df::ethic_type::KILL_PLANT);r.still_unloading=unloading(c);
        r.ready_to_barter=active && c->trade_state==df::caravan_state::AtDepot && !r.is_tribute && !r.offended && !r.still_unloading && traderAtDepot(active);
        r.status_hint=r.still_unloading?"商队仍在卸货":r.ready_to_barter?"可以交易":"等待商队停靠或贸易官到场";
        if(c->trade_state==df::caravan_state::AtDepot) {++s->at_depot_caravan_count;for(auto i:depotGoods(active,c,true)) r.merchant_goods.push_back(barterGood(i,c,rating));for(auto i:depotGoods(active,c,false)) r.fortress_depot_goods.push_back(barterGood(i,c,rating));}
        s->caravans.push_back(std::move(r));
    }
    return s;
}
bool markTrade(const Phase9CommandPayload& p,color_ostream& out) {
    auto b=depot(p.depot_building_id);if(!b) return fail(out,"贸易站不存在或尚未完工");
    std::vector<df::item*> goods;std::set<int> ids(p.fortress_item_ids.begin(),p.fortress_item_ids.end());
    for(int id:ids) {auto i=df::item::find(id);if(!i || i->flags.bits.trader || Items::getContainer(i) || (Items::getHolderUnit(i) && !marked(i,b)) || i->flags.bits.construction) return fail(out,"只能标记本要塞的顶层可搬运货物");
        if(Items::getHolderBuilding(i)==b && !depotStored(b,i)) return fail(out,"贸易站建筑材料不能标记为货物");
        if(p.mark_for_trade && Items::getHolderBuilding(i)==b && !canTradeFortressSubtree(i,b,true)) return fail(out,"物品或容器内容当前不可交易");
        if(p.mark_for_trade && Items::getHolderBuilding(i)!=b && !marked(i,b) && (!Items::canTradeWithContents(i) || !canTradeFortressSubtree(i,b,true))) return fail(out,"物品当前不可搬往贸易站");
        goods.push_back(i);}
    bool changed=false;
    for(auto i:goods) {
        if(p.mark_for_trade) {
            if(Items::getHolderBuilding(i)==b) {changed|=!i->flags.bits.in_building || i->flags.bits.forbid;i->flags.bits.in_building=true;i->flags.bits.forbid=false;}
            else if(!marked(i,b)) {bool forbidden=i->flags.bits.forbid;i->flags.bits.forbid=false;
                if(!Items::markForTrade(i,b)) {i->flags.bits.forbid=forbidden;fail(out,"引擎无法创建搬运任务；请刷新检查已处理物品");return changed;}changed=true;}
        } else {
            if(marked(i,b)) {auto j=itemJob(i);if(!Job::removeJob(j)) {fail(out,"无法取消贸易站搬运任务");return changed;}changed=true;}
            if(Items::getHolderBuilding(i)==b && i->flags.bits.in_building) {i->flags.bits.in_building=false;changed=true;}
        }
    }
    return changed;
}
void transferGood(df::item* root,df::caravan_state* c,bool toMerchant,bool stolen) {
    for(auto i:itemTree(root)) {
        if(!toMerchant) Items::setOwner(i,nullptr);
        std::erase_if(i->general_refs,[](auto ref) {if(virtual_cast<df::general_ref_entity_itemownerst>(ref)) {delete ref;return true;}return false;});
        i->flags.bits.trader=toMerchant;i->flags.bits.in_building=toMerchant;i->flags.bits.forbid=false;
        if(toMerchant) {auto r=df::allocate<df::general_ref_entity_itemownerst>();r->entity_id=c->entity;i->general_refs.push_back(r);
            for(auto ref:i->general_refs) if(ref->getType()==df::general_ref_type::CONTAINS_UNIT) if(auto u=ref->getUnit()) {u->civ_id=c->entity;u->flags1.bits.merchant=true;u->flags2.bits.resident=false;u->relationship_ids[df::unit_relationship_type::PetOwner]=-1;insertId(c->animals,u->id);}}
        else {i->flags.bits.foreign=true;std::erase(c->goods,i->id);if(stolen) {auto r=df::allocate<df::general_ref_entity_stolenst>();r->entity_id=c->entity;i->general_refs.push_back(r);}
            for(auto r:i->general_refs) if(r->getType()==df::general_ref_type::CONTAINS_UNIT) if(auto u=r->getUnit()) {u->civ_id=plotinfo->civ_id;u->flags1.bits.merchant=false;u->flags1.bits.tame=true;std::erase(c->animals,u->id);}}
    }
}
bool trade(const Phase9CommandPayload& p,color_ostream& out) {
    syncCaravanTokens();
    if(!phase9IndexValid(p.caravan_index,plotinfo->caravans.size())) return fail(out,"商队已离开");
    auto c=plotinfo->caravans[p.caravan_index];auto b=depot(p.depot_building_id);
    if(!c || p.caravan_entity_id<0 || c->entity!=p.caravan_entity_id) return fail(out,"目标商队已变化或离开，请刷新后重试");
    const uint64_t live_token=caravan_tracker.tokenFor(reinterpret_cast<uintptr_t>(c));
    if(p.caravan_token==0 || live_token==0 || live_token!=p.caravan_token) return fail(out,"目标商队批次已失效或已离场，请刷新后重试");
    if(!b || c->trade_state!=df::caravan_state::AtDepot || c->flags.bits.tribute || c->flags.bits.offended || unloading(c)) return fail(out,"商队尚未准备好交易或已经被激怒");
    if(!traderAtDepot(b)) return fail(out,"需要贸易官或获准交易的市民在贸易站执行交易任务");
    if(p.trade_action>CaravanTradeAction::SeizeGoods) return fail(out,"交易类型无效");
    auto merchant=depotGoods(b,c,true),fortress=depotGoods(b,c,false);std::vector<df::item*> take,give;
    for(int id:std::set<int>(p.merchant_item_ids.begin(),p.merchant_item_ids.end())) {auto i=df::item::find(id);if(!i || !has(merchant,i)) return fail(out,"选中的商队货物已不在此贸易站");take.push_back(i);}
    for(int id:std::set<int>(p.fortress_item_ids.begin(),p.fortress_item_ids.end())) {auto i=df::item::find(id);if(!i || !has(fortress,i)) return fail(out,"选中的本塞货物已不在贸易站待售区");give.push_back(i);}
    if(p.trade_action==CaravanTradeAction::OfferGift && (!take.empty() || give.empty())) return fail(out,"赠礼只能选择本塞货物，且至少选择一件");
    if(p.trade_action==CaravanTradeAction::SeizeGoods && (c->entity==plotinfo->civ_id || take.empty() || !give.empty())) return fail(out,"只能扣押非母国商队的货物");
    if(p.trade_action==CaravanTradeAction::Trade && (take.empty() || give.empty())) return fail(out,"交易双方都需要选择货物");
    int64_t takeWeight=0,giveWeight=0,takeValue=0,giveValue=0,personalValue=0;
    for(auto i:take) {takeWeight+=weight(i);takeValue+=value(i,c);}
    for(auto i:give) {if(!canTradeFortressSubtree(i,b,false)) return fail(out,"选中货物或容器内容不可交易，或违反出口禁令");if(ethics(i,c)) return fail(out,"选中货物违反商队伦理");giveWeight+=weight(i);giveValue+=value(i,c);for(auto part:itemTree(i)) if(!part->flags.bits.foreign) personalValue+=Items::getValue(part,c);}
    if(p.trade_action!=CaravanTradeAction::SeizeGoods && !phase9CapacityAllows(caravanLoad(c),takeWeight,giveWeight,phase9MassMg(c->total_capacity.whole,c->total_capacity.fraction))) return fail(out,"交易后货物超过商队载重上限");
    if(p.trade_action==CaravanTradeAction::Trade && giveValue<=takeValue) return fail(out,"商队要求合理的正利润，请提高本塞出价");
    auto fits=[](int old,int64_t add){return add>=0 && int64_t(old)+add<=INT32_MAX;};
    if(!fits(c->import_value,takeValue) || !fits(c->export_value_total,giveValue) || !fits(c->export_value_personal,personalValue) || !fits(c->offer_value,giveValue)) return fail(out,"交易累计价值超出引擎可记录范围");
    // No item or ownership writes before validation of the complete exchange.
    if(game && game->main_interface.trade.open) game->main_interface.trade.open=false;
    for(auto i:take) transferGood(i,c,false,p.trade_action==CaravanTradeAction::SeizeGoods);
    for(auto i:give) transferGood(i,c,true,false);
    if(p.trade_action==CaravanTradeAction::SeizeGoods) {c->flags.bits.seized=true;c->flags.bits.offended=true;c->mood=0;}
    else if(p.trade_action==CaravanTradeAction::OfferGift) {c->offer_value+=static_cast<int>(giveValue);c->mood=static_cast<int>(std::clamp<int64_t>(int64_t(c->mood)+10,0,100));}
    else {c->import_value+=static_cast<int>(takeValue);c->export_value_total+=static_cast<int>(giveValue);c->export_value_personal+=static_cast<int>(personalValue);c->mood=static_cast<int>(std::clamp<int64_t>(int64_t(c->mood)+5,0,100));}
    return true;
}
std::string importName(df::historical_entity* e,df::entity_sell_category cat,int i) {
    auto key=std::string(ENUM_KEY_STR(entity_sell_category,cat));if(!e) return key+" #"+std::to_string(i+1);
    auto& r=e->resources;
    auto mat=[&](const df::material_vec_ref& v) {if(!phase9IndexValid(i,v.mat_type.size()) || !phase9IndexValid(i,v.mat_index.size())) return key+" #"+std::to_string(i+1);MaterialInfo m(v.mat_type[i],v.mat_index[i]);return m.isValid()?DF2UTF(m.toString())+" / "+key:key+" #"+std::to_string(i+1);};
    auto inorganic=[&](const std::vector<int32_t>& v) {if(!phase9IndexValid(i,v.size())) return key+" #"+std::to_string(i+1);MaterialInfo m(0,v[i]);return m.isValid()?DF2UTF(m.toString())+" / "+key:key+" #"+std::to_string(i+1);};
    auto subtype=[&](df::item_type type,const std::vector<int16_t>& v) {if(!phase9IndexValid(i,v.size())) return key+" #"+std::to_string(i+1);auto def=Items::getSubtypeDef(type,v[i]);return def?DF2UTF(def->id):key+" #"+std::to_string(i+1);};
    using SC=df::entity_sell_category;
    switch(cat) {
    case SC::Leather:case SC::BagsLeather:return mat(r.organic.leather);case SC::Parchment:return mat(r.organic.parchment);
    case SC::ClothPlant:case SC::ThreadPlant:case SC::BagsPlant:case SC::RopesPlant:return mat(r.organic.fiber);
    case SC::ClothSilk:case SC::ThreadSilk:case SC::BagsSilk:case SC::RopesSilk:return mat(r.organic.silk);
    case SC::ClothYarn:case SC::ThreadYarn:case SC::BagsYarn:case SC::RopesYarn:return mat(r.organic.wool);
    case SC::Wood:return mat(r.organic.wood);case SC::MetalBars:return inorganic(r.metals);case SC::SmallCutGems:case SC::LargeCutGems:return inorganic(r.gems);
    case SC::Stone:case SC::StoneBlocks:return inorganic(r.stones);case SC::Seeds:return mat(r.seeds);case SC::Plants:return mat(r.plants);
    case SC::Crafts:case SC::CupsMugsGoblets:return mat(r.misc_mat.crafts);case SC::Cages:return mat(r.misc_mat.cages);
    case SC::Barrels:case SC::Buckets:case SC::Splints:case SC::Crutches:return mat(r.misc_mat.barrels);
    case SC::Drinks:return mat(r.misc_mat.booze);case SC::Cheese:return mat(r.misc_mat.cheese);case SC::Powders:return mat(r.misc_mat.powders);case SC::Extracts:return mat(r.misc_mat.extracts);case SC::Meat:return mat(r.misc_mat.meat);
    case SC::Glass:return mat(r.misc_mat.glass);case SC::Sand:return mat(r.misc_mat.sand);case SC::Clay:return mat(r.misc_mat.clay);
    case SC::FlasksWaterskins:return mat(r.misc_mat.flasks);case SC::Quivers:return mat(r.misc_mat.quivers);case SC::Backpacks:return mat(r.misc_mat.backpacks);
    case SC::Anvils:return mat(r.metal.anvil);
    case SC::Weapons:return subtype(df::item_type::WEAPON,r.weapon_type);case SC::TrainingWeapons:return subtype(df::item_type::WEAPON,r.training_weapon_type);case SC::DiggingImplements:return subtype(df::item_type::WEAPON,r.digger_type);
    case SC::Ammo:return subtype(df::item_type::AMMO,r.ammo_type);case SC::TrapComponents:return subtype(df::item_type::TRAPCOMP,r.trapcomp_type);
    case SC::Bodywear:return subtype(df::item_type::ARMOR,r.armor_type);case SC::Headwear:return subtype(df::item_type::HELM,r.helm_type);case SC::Handwear:return subtype(df::item_type::GLOVES,r.gloves_type);case SC::Footwear:return subtype(df::item_type::SHOES,r.shoes_type);case SC::Legwear:return subtype(df::item_type::PANTS,r.pants_type);case SC::Shields:return subtype(df::item_type::SHIELD,r.shield_type);
    case SC::Toys:return subtype(df::item_type::TOY,r.toy_type);case SC::Instruments:return subtype(df::item_type::INSTRUMENT,r.instrument_type);case SC::Tools:return subtype(df::item_type::TOOL,r.tool_type);
    case SC::FruitsNuts:case SC::GardenVegetables: {
        auto& plants=cat==SC::FruitsNuts?r.tree_fruit_plants:r.shrub_fruit_plants;auto& growths=cat==SC::FruitsNuts?r.tree_fruit_growths:r.shrub_fruit_growths;
        if(phase9IndexValid(i,plants.size()) && phase9IndexValid(i,growths.size())) if(auto plant=df::plant_raw::find(plants[i]);plant && phase9IndexValid(growths[i],plant->growths.size()) && plant->growths[growths[i]]) return DF2UTF(plant->growths[growths[i]]->name);
        break;
    }
    case SC::MeatFishRecipes:case SC::OtherRecipes: {
        auto& recipes=cat==SC::MeatFishRecipes?r.meat_fish_recipes:r.other_recipes;
        if(phase9IndexValid(i,recipes.size()) && recipes[i]) {std::string result;auto recipe=recipes[i];for(size_t n=0;n<recipe->mat_types.size() && n<recipe->mat_indices.size();++n) {MaterialInfo m(recipe->mat_types[n],recipe->mat_indices[n]);if(!result.empty()) result+=", ";result+=m.isValid()?DF2UTF(m.toString()):"?";}if(!result.empty()) return result+" / "+key;}break;
    }
    case SC::Miscellaneous:if(i<static_cast<int>(r.misc_mat.others.mat_type.size())) return mat(r.misc_mat.others);break;
    case SC::Pets:if(phase9IndexValid(i,r.animals.pet_races.size())) return Units::getRaceNameById(r.animals.pet_races[i]);break;
    case SC::Fish:if(phase9IndexValid(i,r.fish_races.size())) return Units::getRaceNameById(r.fish_races[i])+" / "+key;break;
    case SC::Eggs:if(phase9IndexValid(i,r.egg_races.size())) return Units::getRaceNameById(r.egg_races[i])+" / "+key;break;
    default:break;
    }
    return key+" #"+std::to_string(i+1);
}
df::meeting_diplomat_info* meeting(int index) {return phase9IndexValid(index,plotinfo->dip_meeting_info.size())?plotinfo->dip_meeting_info[index]:nullptr;}
df::entity_buy_prices* buyPrices(df::meeting_diplomat_info* m) {
    for(auto it=m->events.rbegin();it!=m->events.rend();++it) if(*it && (*it)->buy_prices) return (*it)->buy_prices;
    for(auto c:plotinfo->caravans) if(c && c->entity==m->civ_id && c->buy_prices) return c->buy_prices;
    return nullptr;
}
df::entity_sell_prices* sellPrices(df::meeting_diplomat_info* m) {
    for(auto it=m->events.rbegin();it!=m->events.rend();++it) if(*it && (*it)->sell_prices) return (*it)->sell_prices;
    for(auto c:plotinfo->caravans) if(c && c->entity==m->civ_id && c->sell_prices) return c->sell_prices;
    return nullptr;
}
bool meetingActive(df::meeting_diplomat_info* m) {
    return m && !m->flags.bits.success && !m->flags.bits.failure &&
        ((game && game->main_interface.diplomacy.open && (game->main_interface.diplomacy.dipev==m || game->main_interface.diplomacy.environment.dipev==m)) ||
         local(hfUnit(m->diplomat_id)));
}
std::vector<int32_t> applicantHfs(df::agreement* a) {
    std::vector<int32_t> result;if(!a) return result;
    // Applicant fields identify agreement parties, which can contain an entire family.
    for(auto d:a->details) if(d) {
        int party=-1;
        if(d->type==df::agreement_details_type::Residency && d->data.Residency) party=d->data.Residency->applicant;
        if(d->type==df::agreement_details_type::Citizenship && d->data.Citizenship) party=d->data.Citizenship->applicant;
        for(auto p:a->parties) if(p && p->id==party) for(int hf:p->histfig_ids) insertId(result,hf);
    }
    return result;
}
bool locationFulfilled(df::agreement_details_data_location* l) {
    auto site=l?df::world_site::find(l->site):nullptr;if(!site) return false;
    for(auto ab:site->buildings) if(ab && ab->getType()==l->type) {
        auto contents=ab->getContents();if(!contents || contents->location_value<(l->tier>=2?10000:2000)) continue;
        if(auto temple=virtual_cast<df::abstract_building_templest>(ab);temple && temple->deity_type==l->deity_type && temple->deity_data.practice_id==l->deity_data.practice_id) return true;
        if(auto guild=virtual_cast<df::abstract_building_guildhallst>(ab);guild && guild->contents.profession==l->profession) return true;
    }
    return false;
}
PetitionEntry petition(df::agreement* a,bool pending) {
    PetitionEntry r;r.agreement_id=a->id;r.is_pending=pending;r.kind_key="Other";r.is_fulfilled=a->flags.bits.convicted_accepted;
    auto applicants=applicantHfs(a);int hf=applicants.empty()?-1:applicants.front();auto unit=hfUnit(hf);r.applicant_unit_id=local(unit)?unit->id:-1;r.applicant_name=hfName(hf);if(unit) r.applicant_race=Units::getRaceName(unit);
    for(auto d:a->details) if(d) {r.year=d->year;
        if(d->type==df::agreement_details_type::Location && d->data.Location) {auto l=d->data.Location;r.kind_key=l->type==df::abstract_building_type::TEMPLE?"Temple":l->type==df::abstract_building_type::GUILDHALL?"Guildhall":"Other";r.tier=l->tier;r.is_fulfilled=locationFulfilled(l);r.target_detail=l->type==df::abstract_building_type::GUILDHALL?std::string(ENUM_KEY_STR(profession,l->profession)):l->deity_type==df::religious_practice_type::WORSHIP_HFID?hfName(l->deity_data.practice_id):entityName(l->deity_data.practice_id);}
        if(d->type==df::agreement_details_type::Residency) {r.kind_key="Residency";r.target_detail="申请长期居留";}
        if(d->type==df::agreement_details_type::Citizenship) {r.kind_key="Citizenship";r.target_detail="申请加入本要塞";}
    }
    bool allApplicants=!applicants.empty();for(int id:applicants) {auto u=hfUnit(id);allApplicants&=local(u) && df::historical_figure::find(id) && !Units::isAnimal(u);}
    bool localSite=true;
    for(auto d:a->details) if(d) {
        if(d->type==df::agreement_details_type::Location) localSite&=d->data.Location && d->data.Location->site==plotinfo->site_id;
        else if(d->type==df::agreement_details_type::Residency) localSite&=d->data.Residency && d->data.Residency->site==plotinfo->site_id;
        else if(d->type==df::agreement_details_type::Citizenship) localSite&=d->data.Citizenship && d->data.Citizenship->site==plotinfo->site_id;
    }
    r.can_reject=pending;r.can_approve=localSite && pending && (r.kind_key=="Temple" || r.kind_key=="Guildhall" || ((r.kind_key=="Residency" || r.kind_key=="Citizenship") && allApplicants));
    r.status_summary=pending?"等待批复":r.is_fulfilled?"协定已达成":"场所价值尚未达标";return r;
}
bool allied(int eid) {
    auto civ=df::historical_entity::find(plotinfo->civ_id);if(civ) for(auto d:civ->relations.diplomacy.state) if(d && d->group_id==eid) return d->flags.bits.allies;return false;
}
bool atWar(int eid) {
    auto civ=df::historical_entity::find(plotinfo->civ_id);if(!civ) return false;
    for(auto d:civ->relations.diplomacy.state) if(d && d->group_id==eid) return d->relation==df::diplomacy_state_type::TotalWar || d->relation==df::diplomacy_state_type::Skirmishing;
    return false;
}
std::shared_ptr<Phase9DiplomacySnapshot> collectDiplomacy() {
    auto s=std::make_shared<Phase9DiplomacySnapshot>();
    int selected=-1;
    if(game && game->main_interface.diplomacy.open) for(auto m:{game->main_interface.diplomacy.dipev,game->main_interface.diplomacy.environment.dipev}) {
        auto it=std::find(plotinfo->dip_meeting_info.begin(),plotinfo->dip_meeting_info.end(),m);
        if(it!=plotinfo->dip_meeting_info.end() && meetingActive(m)) {selected=static_cast<int>(it-plotinfo->dip_meeting_info.begin());break;}
    }
    if(selected<0) for(size_t i=0;i<plotinfo->dip_meeting_info.size();++i) if(meetingActive(meeting(static_cast<int>(i)))) {selected=static_cast<int>(i);break;}
    if(auto m=meeting(selected);meetingActive(m)) {
        s->active_meeting=true;s->meeting_index=selected;s->diplomat_civ_id=m->civ_id;s->diplomat_civ_name=entityName(m->civ_id);s->diplomat_name=name(hfUnit(m->diplomat_id));if(s->diplomat_name.empty()) s->diplomat_name=hfName(m->diplomat_id);s->can_edit_import_requests=m->sell_requests!=nullptr;s->can_conclude_meeting=true;
        if(m->sell_requests) for(size_t cat=0;cat<m->sell_requests->priority.size();++cat) for(size_t n=0;n<m->sell_requests->priority[cat].size();++n) {
            ImportRequestItemEntry r;r.category_id=static_cast<int>(cat);r.entry_index=static_cast<int>(n);r.category_key=ENUM_KEY_STR(entity_sell_category,static_cast<df::entity_sell_category>(cat));r.raw_name=importName(df::historical_entity::find(m->civ_id),static_cast<df::entity_sell_category>(cat),static_cast<int>(n));r.display_name=r.raw_name;r.priority=m->sell_requests->priority[cat][n];if(auto prices=sellPrices(m);prices && cat<prices->price.size() && n<prices->price[cat].size()) r.price_pct=static_cast<int>(int64_t(prices->price[cat][n])*100/128);s->import_requests.push_back(std::move(r));}
        if(m->buy_requests) for(size_t n=0;n<m->buy_requests->item_type.size();++n) {ExportQuotaItemEntry r;r.entry_index=static_cast<int>(n);r.raw_name=ENUM_KEY_STR(item_type,m->buy_requests->item_type[n]);r.display_name=r.raw_name;if(n<m->buy_requests->mat_types.size() && n<m->buy_requests->mat_indices.size()) {MaterialInfo mat(m->buy_requests->mat_types[n],m->buy_requests->mat_indices[n]);if(mat.isValid()) r.display_name+=" / "+DF2UTF(mat.toString());}if(n<m->buy_requests->priority.size()) r.priority=m->buy_requests->priority[n];
            if(auto prices=buyPrices(m);prices && n<prices->price.size()) r.price_pct=static_cast<int>(int64_t(prices->price[n])*100/128);
            s->export_quotas.push_back(std::move(r));}
    }
    for(auto e:world->entities.all) if(e && e->type==df::historical_entity_type::Civilization && (e->id==plotinfo->civ_id || e->flags.bits.neighbor || e->flags.bits.discovered)) {CivRelationEntry r;r.entity_id=e->id;r.civ_name=entityName(e->id);r.race_name=Units::getRaceNameById(e->race);r.is_mountainhome=e->id==plotinfo->civ_id;r.at_war=atWar(e->id);r.relation_key=r.is_mountainhome?"Motherland":r.at_war?"War":allied(e->id)?"Allies":"Peace";s->relations.push_back(std::move(r));}
    std::set<int> seen;
    for(int id:plotinfo->petitions) if(auto a=df::agreement::find(id);a && seen.insert(id).second) {s->petitions.push_back(petition(a,true));++s->pending_petition_count;}
    for(int id:plotinfo->continuing_agreement_id) if(auto a=df::agreement::find(id);a && seen.insert(id).second) {auto r=petition(a,false);if(!r.is_fulfilled) ++s->unfulfilled_agreement_count;s->petitions.push_back(std::move(r));}
    return s;
}
void addMember(df::historical_figure* hf,int eid) {
    auto e=df::historical_entity::find(eid);if(!e) return;
    bool exists=false;for(auto l:hf->entity_links) if(l->entity_id==eid && l->getType()==df::histfig_entity_link_type::MEMBER) exists=true;
    if(!exists) {
        auto link=df::allocate<df::histfig_entity_link_memberst>();link->entity_id=eid;link->link_strength=100;hf->entity_links.push_back(link);
        auto ev=df::allocate<df::history_event_add_hf_entity_linkst>();ev->civ=eid;ev->histfig=hf->id;ev->link_type=df::histfig_entity_link_type::MEMBER;ev->position_id=-1;history(ev);
    }
    insertId(e->histfig_ids,hf->id);insertObject(e->hist_figures,hf);
    if(auto nem=df::nemesis_record::find(hf->nemesis_id);nem && nem->figure==hf) {insertId(e->nemesis_ids,hf->nemesis_id);insertObject(e->nemesis,nem);}
}
void makeResident(df::unit* u,bool citizen) {
    auto hf=df::historical_figure::find(u->hist_figure_id);
    // Replace foreign civic membership links, retaining non-civic guild/religion links.
    for(size_t i=0;i<hf->entity_links.size();++i) {
        auto link=hf->entity_links[i];if(link->getType()!=df::histfig_entity_link_type::MEMBER) continue;
        auto e=df::historical_entity::find(link->entity_id);if(!e || (e->type!=df::historical_entity_type::Civilization && e->type!=df::historical_entity_type::SiteGovernment)) continue;
        if(e->id==plotinfo->civ_id || (citizen && e->id==plotinfo->group_id)) continue;
        auto former=df::allocate<df::histfig_entity_link_former_memberst>();former->entity_id=e->id;former->link_strength=std::max(1,int(link->link_strength)-2);hf->entity_links[i]=former;delete link;
        std::erase(e->histfig_ids,hf->id);std::erase(e->hist_figures,hf);std::erase(e->nemesis_ids,hf->nemesis_id);std::erase_if(e->nemesis,[&](auto nem){return nem && nem->figure==hf;});
        auto ev=df::allocate<df::history_event_remove_hf_entity_linkst>();ev->civ=e->id;ev->histfig=hf->id;ev->link_type=df::histfig_entity_link_type::MEMBER;ev->position_id=-1;history(ev);
    }
    addMember(hf,plotinfo->civ_id);if(citizen) addMember(hf,plotinfo->group_id);
    u->flags1.bits.marauder=false;u->flags1.bits.forest=false;u->flags1.bits.active_invader=false;u->flags1.bits.hidden_in_ambush=false;u->flags1.bits.invader_origin=false;u->flags1.bits.coward=false;u->flags1.bits.hidden_ambusher=false;u->flags1.bits.invades=false;u->flags2.bits.underworld=false;u->flags4.bits.invader_waits_for_parley=false;u->flags4.bits.agitated_wilderness_creature=false;
    u->invasion_id=-1;u->enemy.army_controller_id=-1;u->enemy.army_controller=nullptr;
    u->civ_id=plotinfo->civ_id;hf->civ_id=plotinfo->civ_id;u->flags2.bits.visitor=false;u->flags2.bits.visitor_uninvited=false;u->flags3.bits.guest=false;u->flags1.bits.merchant=false;u->flags1.bits.diplomat=false;u->flags2.bits.resident=false;
    if(hf->info && hf->info->whereabouts) {auto where=hf->info->whereabouts;where->state=df::whereabouts_type::settler;
        if(where->site_id!=plotinfo->site_id) {where->site_id=plotinfo->site_id;auto ev=df::allocate<df::history_event_change_hf_statest>();ev->hfid=hf->id;ev->state=df::whereabouts_type::settler;ev->reason=df::history_event_reason::whim;ev->site=plotinfo->site_id;ev->region=-1;ev->layer=-1;if(auto site=df::world_site::find(plotinfo->site_id)) ev->region_pos=site->pos;history(ev);}}
    if(citizen) {for(auto inv:u->inventory) if(inv && inv->item && inv->mode==df::inv_item_role_type::Worn && !Items::getOwner(inv->item) && Items::setOwner(inv->item,u)) {inv->item->flags.bits.forbid=false;insertId(u->uniform.uniforms[df::unit_uniform_mode_type::CLOTHING],inv->item->id);}u->uniform.uniform_drop.clear();}
    Units::setAutomaticProfessions(u);
}
bool resolvePetition(const Phase9CommandPayload& p,color_ostream& out) {
    auto a=df::agreement::find(p.agreement_id);if(!a || !has(plotinfo->petitions,p.agreement_id)) return fail(out,"请愿已经处理或不存在");
    if(!p.approve_petition) {std::erase(plotinfo->petitions,p.agreement_id);a->flags.bits.petition_not_accepted=true;a->flags.bits.convicted_accepted=false;return true;}
    auto entry=petition(a,true);if(!entry.can_approve) return fail(out,"无法批准此请愿：申请人已不在本地或请愿类型不受支持");
    bool location=entry.kind_key=="Temple" || entry.kind_key=="Guildhall";
    auto applicants=applicantHfs(a);
    if(!location && (applicants.empty() || !df::historical_entity::find(plotinfo->civ_id) || !df::historical_entity::find(plotinfo->group_id) || !df::global::hist_event_next_id || !df::global::cur_year || !df::global::cur_year_tick)) return fail(out,"居民身份记录不完整，未修改请愿");
    // Validate every applicant before changing any member of the petitioning family.
    if(!location) for(int id:applicants) if(!local(hfUnit(id)) || !df::historical_figure::find(id)) return fail(out,"部分申请人已经离开地图，未修改请愿");
    if(!location) for(int id:applicants) makeResident(hfUnit(id),entry.kind_key=="Citizenship");
    std::erase(plotinfo->petitions,p.agreement_id);a->flags.bits.petition_not_accepted=false;
    if(location) insertId(plotinfo->continuing_agreement_id,a->id);else a->flags.bits.convicted_accepted=true;
    return true;
}
bool armyExists(int id) {for(auto a:world->armies.all) if(a && (a->controller_id==id || (a->controller && a->controller->id==id))) return true;return false;}
std::vector<df::unit*> soldiers(df::squad* squad) {std::vector<df::unit*> r;for(auto p:squad->positions) if(p && p->occupant>=0) {auto u=hfUnit(p->occupant);if(local(u)) r.push_back(u);}return r;}
bool squadInArmy(df::squad* s) {
    if(s->assigned_army_controller_id>=0 && armyExists(s->assigned_army_controller_id)) return true;
    std::set<int> nemeses;for(auto p:s->positions) if(p) if(auto hf=df::historical_figure::find(p->occupant);hf && hf->nemesis_id>=0) nemeses.insert(hf->nemesis_id);
    for(auto a:world->armies.all) if(a) for(auto member:a->members) if(member && nemeses.contains(member->nemesis_id)) return true;
    return false;
}
std::string missionKind(df::army_controller* ac) {
    if(!ac) return "None";
    if(ac->goal==df::army_controller_goal_type::RECOVER_ARTIFACT) return "RecoverArtifact";
    if(ac->goal==df::army_controller_goal_type::SITE_INVASION && ac->data.goal_site_invasion) switch(ac->data.goal_site_invasion->invasion_intent) {
    case df::invasion_intent_type::PILLAGE:return "Pillage";case df::invasion_intent_type::RAID:return "Raid";case df::invasion_intent_type::DEMAND_TRIBUTE:return "DemandTribute";default:break;}
    return "Other";
}
int distance(df::world_site* target) {auto home=df::world_site::find(plotinfo->site_id);return home && target?std::max(std::abs(target->pos.x-home->pos.x),std::abs(target->pos.y-home->pos.y)):0;}
std::shared_ptr<Phase9MissionsSnapshot> collectMissions() {
    auto s=std::make_shared<Phase9MissionsSnapshot>();s->fort_site_id=plotinfo->site_id;s->fort_site_name=siteName(plotinfo->site_id);if(auto site=df::world_site::find(plotinfo->site_id)) {s->fort_region_x=site->pos.x;s->fort_region_y=site->pos.y;}
    for(auto squad:world->squads.all) if(squad && squad->entity_id==plotinfo->group_id) {
        MissionSquadStatusEntry r;r.squad_id=squad->id;r.display_name=squad->alias.empty()?DF2UTF(Translation::translateName(&squad->name,false)):DF2UTF(squad->alias);r.soldier_count=static_cast<int>(soldiers(squad).size());r.assigned_army_controller_id=squad->assigned_army_controller_id;
        auto ac=df::army_controller::find(squad->assigned_army_controller_id);r.on_mission=ac!=nullptr;r.off_map_traveling=squadInArmy(squad);r.can_dispatch=r.soldier_count>0 && squad->assigned_army_controller_id==-1 && !r.off_map_traveling;r.can_cancel_pre_departure=ac && !r.off_map_traveling && !armyExists(ac->id);r.mission_kind_key=missionKind(ac);
        if(ac) {++s->active_mission_count;r.target_site_id=ac->site_id;r.target_site_name=siteName(ac->site_id);if(ac->goal==df::army_controller_goal_type::RECOVER_ARTIFACT && ac->data.goal_recover_artifact) {r.target_artifact_id=ac->data.goal_recover_artifact->artifact_id;if(auto a=df::artifact_record::find(r.target_artifact_id)) r.target_artifact_name=DF2UTF(Translation::translateName(&a->name,false));}}
        s->squads.push_back(std::move(r));
    }
    auto civ=df::historical_entity::find(plotinfo->civ_id);auto govt=df::historical_entity::find(plotinfo->group_id);std::set<int> known;
    if(civ) known.insert(civ->relations.known_sites.begin(),civ->relations.known_sites.end());
    if(govt) known.insert(govt->relations.known_sites.begin(),govt->relations.known_sites.end());
    std::map<int,int> artifactCounts;
    for(auto a:world->artifacts.all) if(a && a->site>=0 && a->site!=plotinfo->site_id && known.contains(a->site)) {RecoverableArtifactTarget r;r.artifact_id=a->id;r.display_name=DF2UTF(Translation::translateName(&a->name,false));r.item_summary=itemName(a->item);r.site_id=a->site;r.site_name=siteName(a->site);r.distance_tiles=distance(df::world_site::find(a->site));s->remote_artifacts.push_back(std::move(r));++artifactCounts[a->site];}
    for(int id:known) if(auto site=df::world_site::find(id);site && id!=plotinfo->site_id) {WorldSiteTargetEntry r;r.site_id=id;r.raw_name=Translation::translateName(&site->name,false);r.display_name=DF2UTF(r.raw_name);r.site_type_key=ENUM_KEY_STR(world_site_type,site->type);r.owner_civ_name=entityName(site->civ_id);r.is_own_civ=site->civ_id==plotinfo->civ_id;r.at_war=atWar(site->civ_id);r.region_x=site->pos.x;r.region_y=site->pos.y;r.distance_tiles=distance(site);r.known_artifact_count=artifactCounts[id];s->target_sites.push_back(std::move(r));}
    return s;
}
bool validExit(df::coord p) {
    if(!Maps::isValidTilePos(p) || (p.x!=0 && p.y!=0 && p.x!=world->map.x_count-1 && p.y!=world->map.y_count-1)) return false;
    auto b=Maps::getTileBlock(p);return b && b->walkable[p.x&15][p.y&15]!=0 && !b->designation[p.x&15][p.y&15].bits.hidden && b->designation[p.x&15][p.y&15].bits.outside && b->designation[p.x&15][p.y&15].bits.flow_size<4;
}
df::coord exitPoint(const std::vector<df::unit*>& squad_soldiers) {
    df::coord fallback;
    auto reachable=[&](df::coord p) {
        if(!validExit(p)) return false;
        size_t count=0;for(auto u:squad_soldiers) if(Maps::canWalkBetween(Units::getPosition(u),p)) ++count;
        if(count==squad_soldiers.size()) return true;
        if(count>0 && !Maps::isValidTilePos(fallback)) fallback=p;
        return false;
    };
    auto& e=plotinfo->map_edge;
    size_t n=std::min({e.surface_x.size(),e.surface_y.size(),e.surface_z.size()});
    for(size_t i=0;i<n;++i) {df::coord p(e.surface_x[i],e.surface_y[i],e.surface_z[i]);if(reachable(p)) return p;}
    for(int z=world->map.z_count-1;z>=0;--z) {
        for(int x=0;x<world->map.x_count;++x) for(int y:{0,world->map.y_count-1}) {df::coord p(x,y,z);if(reachable(p)) return p;}
        for(int y=1;y<world->map.y_count-1;++y) for(int x:{0,world->map.x_count-1}) {df::coord p(x,y,z);if(reachable(p)) return p;}
    }
    return fallback;
}
int missionMaster(int fallback) {
    for(int eid:{plotinfo->group_id,plotinfo->civ_id}) {auto ent=df::historical_entity::find(eid);if(!ent) continue;
        for(auto a:ent->positions.assignments) if(a && localAssignment(ent,a) && local(hfUnit(a->histfig))) if(auto p=position(ent,a->position_id);p && p->responsibilities[PR::MILITARY_GOALS]) return a->histfig;
        df::entity_position* best=nullptr;int hf=-1;for(auto a:ent->positions.assignments) if(a && localAssignment(ent,a) && local(hfUnit(a->histfig))) if(auto p=position(ent,a->position_id);p && p->flags.is_set(PF::IS_LEADER) && (!best || p->precedence<best->precedence)) {best=p;hf=a->histfig;}if(hf>=0) return hf;
    }
    return fallback;
}
bool dispatch(const Phase9CommandPayload& p,color_ostream& out) {
    auto squad=df::squad::find(p.squad_id);auto target=df::world_site::find(p.target_site_id);auto govt=df::historical_entity::find(plotinfo->group_id);
    if(!squad || squad->entity_id!=plotinfo->group_id || !govt) return fail(out,"只能派遣本要塞军团");
    auto people=soldiers(squad);if(people.empty() || squad->assigned_army_controller_id!=-1 || squadInArmy(squad)) return fail(out,"军团需要在场士兵，且不能已在远征途中");
    if(!target || target->id==plotinfo->site_id || p.mission_kind>SquadMissionKind::RecoverArtifact) return fail(out,"远征目标或任务类型无效");
    if(p.mission_kind==SquadMissionKind::RecoverArtifact) {auto a=df::artifact_record::find(p.target_artifact_id);if(!a || a->site!=target->id || (a->item && Maps::isValidTilePos(Items::getPosition(a->item)))) return fail(out,"神器已不在目标外部据点");}
    if(!df::global::army_controller_next_id || !df::global::cur_year || !df::global::cur_year_tick) return fail(out,"远征控制器计数器不可用");
    auto exit=exitPoint(people);if(!Maps::isValidTilePos(exit)) return fail(out,"军团无法行军至任何地表地图出口");
    int commander=-1;for(auto slot:squad->positions) if(slot && slot->occupant>=0 && df::historical_figure::find(slot->occupant)) {commander=slot->occupant;break;}
    int master=missionMaster(commander);if(commander<0 || master<0) return fail(out,"远征指挥官缺少历史人物记录");
    auto ac=new df::army_controller();ac->id=(*df::global::army_controller_next_id)++;ac->master_id=ac->id;ac->entity_id=govt->id;ac->site_id=target->id;
    // Absolute submap coordinates: 3 map blocks per embark tile, 16 embark tiles per world tile.
    ac->pos_x=(target->global_min_x+target->global_max_x)*3/2;ac->pos_y=(target->global_min_y+target->global_max_y)*3/2;
    ac->year=*df::global::cur_year;ac->year_tick=*df::global::cur_year_tick;ac->master_hf=master;ac->commander_hf=commander;ac->assigned_squads.push_back(squad->id);
    df::squad_order* order=nullptr;
    if(p.mission_kind==SquadMissionKind::RecoverArtifact) {
        ac->goal=df::army_controller_goal_type::RECOVER_ARTIFACT;auto goal=new df::army_controller_goal_recover_artifactst();goal->artifact_id=p.target_artifact_id;goal->return_site_id=plotinfo->site_id;goal->return_to_hfid=master;ac->data.goal_recover_artifact=goal;
        auto o=df::allocate<df::squad_order_retrieve_artifactst>();o->artifact_id=p.target_artifact_id;o->exit_point=exit;order=o;
    } else {
        ac->goal=df::army_controller_goal_type::SITE_INVASION;auto goal=new df::army_controller_goal_site_invasionst();goal->invasion_stage=df::invasion_stage_type::ORGANIZE;goal->invasion_intent=p.mission_kind==SquadMissionKind::Pillage?df::invasion_intent_type::PILLAGE:p.mission_kind==SquadMissionKind::Raid?df::invasion_intent_type::RAID:df::invasion_intent_type::DEMAND_TRIBUTE;
        goal->flag.bits.DEMAND_TRIBUTE_ONE_TIME=p.mission_kind==SquadMissionKind::DemandTribute;goal->flag.bits.TAKE_ITEMS=p.mission_kind!=SquadMissionKind::DemandTribute;goal->flag.bits.STEAL_LIVESTOCK=p.mission_kind==SquadMissionKind::Pillage;
        if(auto home=df::world_site::find(plotinfo->site_id)) {goal->source_abs_smm_x=(home->global_min_x+home->global_max_x)*3/2;goal->source_abs_smm_y=(home->global_min_y+home->global_max_y)*3/2;}
        ac->data.goal_site_invasion=goal;auto o=df::allocate<df::squad_order_raid_sitest>();o->site_id=target->id;o->exit_point=exit;order=o;
    }
    order->issuer_hf=master;order->recipient_hf=commander;order->year=ac->year;order->year_tick=ac->year_tick;order->origin_army_controller=ac->id;
    insertObject(world->army_controllers.all,ac);govt->army_controllers.push_back(ac);squad->assigned_army_controller_id=ac->id;squad->orders.push_back(order);return true;
}
bool cancelMission(const Phase9CommandPayload& p,color_ostream& out) {
    auto squad=df::squad::find(p.squad_id);auto govt=df::historical_entity::find(plotinfo->group_id);
    if(!squad || squad->entity_id!=plotinfo->group_id || !govt) return fail(out,"军团不属于本要塞");
    auto ac=df::army_controller::find(squad->assigned_army_controller_id);
    if(!ac || ac->entity_id!=govt->id || !has(ac->assigned_squads,squad->id)) return fail(out,"军团没有可取消的远征");
    if(armyExists(ac->id) || squadInArmy(squad)) return fail(out,"军团已经离图，只能等待远征返回");
    if(ac->goal!=df::army_controller_goal_type::SITE_INVASION && ac->goal!=df::army_controller_goal_type::RECOVER_ARTIFACT) return fail(out,"该控制器不是可取消的本塞远征任务");
    std::erase_if(squad->orders,[&](auto o){if(o && o->origin_army_controller==ac->id && (virtual_cast<df::squad_order_raid_sitest>(o) || virtual_cast<df::squad_order_retrieve_artifactst>(o))) {delete o;return true;}return false;});
    squad->assigned_army_controller_id=-1;std::erase(ac->assigned_squads,squad->id);
    bool referenced=false;for(auto u:world->units.all) if(u && (u->enemy.army_controller_id==ac->id || u->enemy.army_controller==ac)) {referenced=true;break;}
    if(ac->assigned_squads.empty() && !referenced) {
        std::erase(govt->army_controllers,ac);std::erase(world->army_controllers.all,ac);
        if(ac->goal==df::army_controller_goal_type::SITE_INVASION) {auto g=ac->data.goal_site_invasion;if(g) for(auto c:g->camp_profile) delete c;delete g;}
        else delete ac->data.goal_recover_artifact;
        delete ac;
    }
    return true;
}
bool queued(const std::vector<df::incident_hfid*>& list,int hf) {for(auto r:list) if(r && r->hfid==hf) return true;return false;}
bool suspect(df::unit* u) {return local(u) && !Units::isBaby(u) && !Units::isAnimal(u) && df::historical_figure::find(u->hist_figure_id);}
std::string punishmentSummary(const df::punishmentst& p) {return std::to_string(p.hammerstrikes)+(p.flags.bits.beating?" 次杖责":" 次锤击")+" / "+std::to_string(phase9PrisonDays(p.prison_time))+" 天监禁";}
std::shared_ptr<Phase9JusticeSnapshot> collectJustice() {
    auto s=std::make_shared<Phase9JusticeSnapshot>();auto sheriff=officer(PR::LAW_ENFORCEMENT);s->justice_active=plotinfo->justice_active;s->sheriff_unit_id=sheriff?sheriff->id:-1;s->sheriff_name=name(sheriff);s->sheriff_role_title=sheriff?DF2UTF(Units::getProfessionName(sheriff)):std::string();
    std::unordered_set<int> prison;
    for(auto b:world->buildings.other.ACTIVITY_ZONE) if(auto z=virtual_cast<df::building_civzonest>(b);z && z->type==df::civzone_type::Dungeon && z->spec_sub_flag.bits.active && !z->flags.bits.almost_deleted) {++s->dungeon_zone_count;
        for(auto f:z->contained_buildings) if(complete(f) && prison.insert(f->id).second) {
            if(auto cage=virtual_cast<df::building_cagest>(f)) {++s->total_prison_cages;bool occupied=!cage->assigned_units.empty();for(auto ci:cage->contained_items) if(ci && ci->item && Items::getGeneralRef(ci->item,df::general_ref_type::CONTAINS_UNIT)) occupied=true;if(!occupied) ++s->free_prison_cages;}
            if(auto chain=virtual_cast<df::building_chainst>(f)) {++s->total_prison_chains;if(!chain->assigned && !chain->chained) ++s->free_prison_chains;}
        }}
    std::vector<df::unit*> options;for(auto u:world->units.active) if(suspect(u)) options.push_back(u);
    for(auto c:world->crimes.all) if(c && c->site==plotinfo->site_id && c->flags.bits.discovered) {
        CrimeCaseEntry r;r.crime_id=c->id;r.crime_type_key=ENUM_KEY_STR(crime_type,c->mode);r.crime_caption=r.crime_type_key;r.discovered=c->flags.bits.discovered;r.needs_trial=c->flags.bits.needs_trial;r.sentenced=c->flags.bits.sentenced;r.event_year=c->event_year;r.discovered_year=c->discovered_year;r.victim_unit_id=c->victim;r.victim_name=name(df::unit::find(c->victim));if(r.victim_name.empty()) r.victim_name=hfName(c->victim_hf.hfid);r.accused_unit_id=c->accused;r.accused_name=name(df::unit::find(c->accused));if(r.accused_name.empty()) r.accused_name=hfName(c->accused_hf.hfid);r.convicted_unit_id=c->criminal;r.convicted_name=name(df::unit::find(c->criminal));r.stolen_item_name=itemName(df::item::find(c->item_id));r.punishment_summary=punishmentSummary(c->punishment);
        if(!r.sentenced) ++s->open_case_count;
        for(auto w:c->witnesses) if(w) {CrimeWitnessEntry entry;entry.witness_unit_id=w->witness_id;entry.witness_hf_id=w->witness_ihf.hfid;entry.witness_name=hfName(entry.witness_hf_id);entry.accused_unit_id=w->accused_id;entry.accused_name=hfName(w->accused_ihf.hfid);entry.reported_year=w->reported_year;entry.interrogation_queued=queued(c->reports,entry.witness_hf_id);entry.already_interviewed=queued(c->counterintelligence,entry.witness_hf_id);r.witnesses.push_back(std::move(entry));}
        // Include queued/interviewed people even when they have no original witness report.
        for(auto& list:{&c->reports,&c->counterintelligence}) for(auto ihf:*list) if(ihf && std::none_of(r.witnesses.begin(),r.witnesses.end(),[&](const auto& w){return w.witness_hf_id==ihf->hfid;})) {CrimeWitnessEntry w;w.witness_hf_id=ihf->hfid;auto u=hfUnit(ihf->hfid);w.witness_unit_id=u?u->id:-1;w.witness_name=hfName(ihf->hfid);w.interrogation_queued=queued(c->reports,ihf->hfid);w.already_interviewed=queued(c->counterintelligence,ihf->hfid);r.witnesses.push_back(std::move(w));}
        for(auto u:options) {CrimeSuspectOption o;o.unit_id=u->id;o.hf_id=u->hist_figure_id;o.display_name=name(u);o.raw_profession=Units::getProfessionName(u,true);o.is_accused=u->id==c->accused || o.hf_id==c->accused_hf.hfid;o.interrogation_queued=queued(c->reports,o.hf_id);o.already_interviewed=queued(c->counterintelligence,o.hf_id);r.suspect_options.push_back(std::move(o));}
        s->crimes.push_back(std::move(r));
    }
    for(auto p:plotinfo->punishments) if(p) {ActiveSentenceEntry r;r.criminal_unit_id=p->criminal;r.criminal_name=name(df::unit::find(p->criminal));r.officer_name=name(df::unit::find(p->officer));r.beating_strikes=p->beating;r.hammer_strikes=p->hammer_strikes;r.prison_days_remaining=phase9PrisonDays(p->prison_counter);r.chain_building_id=p->chain;if(auto b=df::building::find(p->chain)) {r.x=b->centerx;r.y=b->centery;r.z=b->z;}s->active_sentences.push_back(std::move(r));}
    return s;
}
bool justice(const UiCommand& command,color_ostream& out) {
    auto& p=command.phase9;auto c=df::crime::find(p.crime_id);
    if(!c || c->site!=plotinfo->site_id || !c->flags.bits.discovered || c->flags.bits.sentenced) return fail(out,"案件不属于本要塞，尚未发现或已经结案");
    if(command.type==CommandType::ScheduleInterrogation) {
        if(!p.queue_interrogation) {bool changed=false;std::erase_if(c->reports,[&](auto ihf){if(ihf && ihf->hfid==p.target_hf_id) {delete ihf;changed=true;return true;}return false;});return changed;}
        auto u=hfUnit(p.target_hf_id);if(!suspect(u)) return fail(out,"审讯对象必须是本地存活的非婴儿、非动物单位");
        if(queued(c->reports,p.target_hf_id)) return false;
        if(queued(c->counterintelligence,p.target_hf_id)) return fail(out,"该对象已经接受过本案审讯");
        auto r=new df::incident_hfid();r->hfid=p.target_hf_id;r->visual_hfid=p.target_hf_id;r->historical_hfid=p.target_hf_id;c->reports.push_back(r);return true;
    }
    auto u=df::unit::find(p.unit_id);if(!c->flags.bits.needs_trial || !suspect(u)) return fail(out,"案件不需要定罪，或嫌疑人已不在本地");
    auto pen=c->punishment;
    if(pen.hammerstrikes==0 && pen.prison_time==0 && pen.flags.whole==0) {
        if(c->mode==df::crime_type::Murder || c->mode==df::crime_type::Kidnapping || c->mode==df::crime_type::Treason) pen.prison_time=120*120;
        else if(c->mode==df::crime_type::Theft || c->mode==df::crime_type::Robbery || c->mode==df::crime_type::Embezzlement) pen.prison_time=120*30;
        else {pen.flags.bits.beating=true;pen.hammerstrikes=10;}
    }
    auto sheriff=officer(PR::LAW_ENFORCEMENT);auto hammerer=officer(PR::EXECUTIONS);
    df::punishment* active=nullptr;for(auto v:plotinfo->punishments) if(v && v->criminal==u->id) {active=v;break;}
    int beating=pen.flags.bits.beating?std::max(0,pen.hammerstrikes):0,hammer=pen.flags.bits.beating?0:std::max(0,pen.hammerstrikes);
    if(beating>INT16_MAX || hammer>INT16_MAX || pen.prison_time<0) return fail(out,"案件刑罚数值无效，未修改定罪结果");
    if(active && (int(active->beating)+beating>INT16_MAX || int(active->hammer_strikes)+hammer>INT16_MAX || int64_t(active->prison_counter)+pen.prison_time>INT32_MAX)) return fail(out,"累计刑罚超过引擎范围");
    if(!active) {active=new df::punishment();active->criminal=u->id;active->chain=-1;plotinfo->punishments.push_back(active);}
    active->officer=hammer>0?(hammerer?hammerer->id:-1):(sheriff?sheriff->id:-1);active->beating=static_cast<int16_t>(active->beating+beating);active->hammer_strikes=static_cast<int16_t>(active->hammer_strikes+hammer);active->prison_counter+=std::max(0,pen.prison_time);if(c->victim>=0) insertId(active->victims,c->victim);
    c->criminal=u->id;c->criminal_hf.hfid=u->hist_figure_id;c->criminal_hf.visual_hfid=u->hist_figure_id;c->criminal_hf.historical_hfid=u->hist_figure_id;c->punishment=pen;c->flags.bits.sentenced=true;return true;
}
std::shared_ptr<Phase9LogsArtifactsSnapshot> collectLogs() {
    auto s=std::make_shared<Phase9LogsArtifactsSnapshot>();
    for(auto b:world->buildings.all) if(auto d=virtual_cast<df::building_display_furniturest>(b);complete(d)) {DisplayPedestalOption r;r.building_id=d->id;r.display_name=bname(d);r.displayed_count=static_cast<int>(d->displayed_items.size());r.x=d->centerx;r.y=d->centery;r.z=d->z;
        std::vector<df::building_civzonest*> zones;Buildings::findCivzonesAt(&zones,df::coord(d->centerx,d->centery,d->z));for(auto z:zones) if(z && z->site_realization_building_id>=0) {auto site=df::world_site::find(plotinfo->site_id);if(site) for(auto ab:site->buildings) if(ab && ab->id==z->site_realization_building_id && ab->getName()) r.location_name=DF2UTF(Translation::translateName(ab->getName(),false));}s->pedestals.push_back(std::move(r));}
    for(auto a:world->artifacts.all) if(a) {
        ArtifactLedgerEntry r;r.artifact_id=a->id;r.item_id=a->item?a->item->id:-1;r.display_name=DF2UTF(Translation::translateName(&a->name,false));r.creator_name=hfName(a->owner_hf);if(auto crafted=virtual_cast<df::item_crafted>(a->item);crafted && crafted->maker>=0) r.creator_name=hfName(crafted->maker);r.remote_site_name=siteName(a->site);
        if(a->item) {auto p=Items::getPosition(a->item);r.on_local_map=!a->item->flags.bits.removed && Maps::isValidTilePos(p);r.item_description=itemName(a->item);r.value=value(a->item);
            if(r.on_local_map) {r.x=p.x;r.y=p.y;r.z=p.z;auto u=Items::getHolderUnit(a->item);r.holder_unit_id=u?u->id:-1;r.holder_name=name(u);
                for(auto ref:a->item->general_refs) if(auto d=virtual_cast<df::general_ref_building_display_furniturest>(ref)) {r.assigned_pedestal_id=d->building_id;r.assigned_pedestal_name=bname(df::building::find(d->building_id));}}
        }
        bool own=has(a->entity_claims,plotinfo->group_id) || has(a->entity_claims,plotinfo->civ_id);auto creator=df::historical_figure::find(a->owner_hf);own|=creator && creator->civ_id==plotinfo->civ_id;
        if(!r.on_local_map && !own && a->site<0 && a->holder_hf<0) continue;
        r.stolen_or_missing=!r.on_local_map && own;if(r.on_local_map) ++s->local_artifact_count;s->artifacts.push_back(std::move(r));
    }
    auto& reports=world->status.reports;
    // Walk main records backwards, then append their forward continuation run in order.
    for(size_t i=reports.size();i>0 && s->reports.size()<400;) {--i;auto r=reports[i];if(!r || r->flags.bits.continuation) continue;
        LogReportEntry row;row.report_id=r->id;row.type_key=ENUM_KEY_STR(announcement_type,r->type);row.category_key=phase9LogCategory(row.type_key);row.raw_text=DF2UTF(r->text);
        for(size_t j=i+1;j<reports.size() && reports[j] && reports[j]->flags.bits.continuation;++j) {if(!row.raw_text.empty() && row.raw_text.back()!=' ') row.raw_text+=' ';row.raw_text+=DF2UTF(reports[j]->text);}
        row.year=r->year;row.time=r->time;row.repeat_count=r->repeat_count<INT32_MAX?r->repeat_count+1:INT32_MAX;row.is_announcement=r->flags.bits.announcement;row.pos_x=r->pos.x;row.pos_y=r->pos.y;row.pos_z=r->pos.z;row.pos2_x=r->pos2.x;row.pos2_y=r->pos2.y;row.pos2_z=r->pos2.z;
        if(row.category_key=="Combat") ++s->combat_report_count;
        s->reports.push_back(std::move(row));
    }
    return s;
}
bool assignPedestal(const Phase9CommandPayload& p,color_ostream& out) {
    if(p.pedestal_building_id < -1) return fail(out,"展示台编号无效");
    auto item=df::item::find(p.artifact_item_id);bool artifact=false;for(auto a:world->artifacts.all) if(a && a->item==item) {artifact=true;break;}
    if(!item || !artifact || item->flags.bits.removed || !Maps::isValidTilePos(Items::getPosition(item))) return fail(out,"只能陈列本地在场的神器");
    int current_pedestal_id=-1;for(auto ref:item->general_refs) if(auto display=virtual_cast<df::general_ref_building_display_furniturest>(ref)) {current_pedestal_id=display->building_id;break;}
    if(p.pedestal_building_id==current_pedestal_id) return false;
    auto j=itemJob(item);
    if((j && j->job_type!=df::job_type::PutItemOnDisplay) || (item->flags.bits.in_job && !j)) return fail(out,"神器正在执行非展示任务，无法更改展示台");
    if(item->flags.bits.trader || item->flags.bits.owned || item->flags.bits.construction) return fail(out,"商队货物、私人物品或建筑材料不能陈列");
    if(item->flags.bits.in_building) if(auto holder=virtual_cast<df::building_actual>(Items::getHolderBuilding(item))) for(auto ci:holder->contained_items)
        if(ci && ci->item==item && ci->use_mode!=df::building_item_role_type::TEMP) return fail(out,"建筑材料不能陈列");
    auto target=p.pedestal_building_id>=0?virtual_cast<df::building_display_furniturest>(df::building::find(p.pedestal_building_id)):nullptr;
    if(p.pedestal_building_id>=0 && !complete(target)) return fail(out,"展示台不存在或尚未完工");
    if(j && j->job_type==df::job_type::PutItemOnDisplay && !Job::removeJob(j)) return fail(out,"无法取消神器当前的展示任务");
    std::erase_if(item->general_refs,[&](auto ref) {auto display=virtual_cast<df::general_ref_building_display_furniturest>(ref);if(!display) return false;if(auto old=virtual_cast<df::building_display_furniturest>(df::building::find(display->building_id))) std::erase(old->displayed_items,item->id);delete display;item->flags.bits.in_building=false;return true;});
    if(target) {auto ref=df::allocate<df::general_ref_building_display_furniturest>();ref->building_id=target->id;item->general_refs.push_back(ref);if(!has(target->displayed_items,item->id)) target->displayed_items.push_back(item->id);item->flags.bits.forbid=false;item->flags.bits.in_building=false;}
    return true;
}
} // namespace
void collectPhase9(Phase9Cache& cache,FortressSnapshot& snapshot,const FrontendDemandState& demand,uint64_t sequence,bool dirty) {
    syncCaravanTokens();
    if(dirty) ++cache.revision;
    snapshot.nobles=cache.nobles;snapshot.trade=cache.trade;snapshot.diplomacy=cache.diplomacy;snapshot.missions=cache.missions;snapshot.justice=cache.justice;snapshot.logs_artifacts=cache.logs;
    if(!phase9Demanded(demand)) {cache.previous_flags=0;return;}
    auto refresh=[&](uint32_t flag,uint64_t& revision,uint64_t& last,auto& saved,auto collect) {
        if(!(demand.flags&flag)) return;
        if(phase9RefreshDue(bool(saved),revision,cache.revision,(cache.previous_flags&flag)!=0,sequence,last)) {
            auto start=std::chrono::steady_clock::now();auto value=collect();value->generation=++cache.generation;value->collect_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();saved=std::move(value);revision=cache.revision;last=sequence;
        }
    };
    if(demand.selected_trade_depot_id!=cache.selected_trade_depot_id) {cache.selected_trade_depot_id=demand.selected_trade_depot_id;cache.trade_revision=0;}
    refresh(kDemandPhase9Nobles,cache.nobles_revision,cache.nobles_sequence,cache.nobles,collectNobles);
    refresh(kDemandPhase9Trade,cache.trade_revision,cache.trade_sequence,cache.trade,[&]{return collectTrade(cache.selected_trade_depot_id);});
    refresh(kDemandPhase9Diplomacy,cache.diplomacy_revision,cache.diplomacy_sequence,cache.diplomacy,collectDiplomacy);
    refresh(kDemandPhase9Missions,cache.missions_revision,cache.missions_sequence,cache.missions,collectMissions);
    refresh(kDemandPhase9Justice,cache.justice_revision,cache.justice_sequence,cache.justice,collectJustice);
    refresh(kDemandPhase9LogsArtifacts,cache.logs_revision,cache.logs_sequence,cache.logs,collectLogs);
    snapshot.nobles=cache.nobles;snapshot.trade=cache.trade;snapshot.diplomacy=cache.diplomacy;snapshot.missions=cache.missions;snapshot.justice=cache.justice;snapshot.logs_artifacts=cache.logs;cache.previous_flags=demand.flags&kPhase9DemandMask;
}
bool executePhase9Command(const UiCommand& command,DFHack::color_ostream& out) {
    if(!World::IsSiteLoaded() || !world || !plotinfo || !df::global::gamemode || *df::global::gamemode!=df::game_mode::DWARF) return fail(out,"Phase 9 命令需要已加载的要塞地图");
    auto& p=command.phase9;
    switch(command.type) {
    case CommandType::AppointNoblePosition:return appoint(p,out);
    case CommandType::SetBookkeeperPrecision:
        if(!phase9PrecisionValid(p.precision_level)) return fail(out,"账簿精度必须在 0 到 4 之间");
        plotinfo->nobles.bookkeeper_settings=static_cast<df::record_precision_level_type>(p.precision_level);return true;
    case CommandType::SetTradeDepotFlags: {auto b=depot(p.depot_building_id);if(!b) return fail(out,"贸易站不存在或尚未完工");b->trade_flags.bits.trader_requested=p.trader_requested;b->trade_flags.bits.anyone_can_trade=p.anyone_can_trade;
        if(!p.trader_requested) {auto jobs=b->jobs;for(auto j:jobs) if(j && j->job_type==df::job_type::TradeAtDepot) if(!Job::removeJob(j)) return fail(out,"无法取消贸易站交易任务");}
        else if(std::none_of(b->jobs.begin(),b->jobs.end(),[](const auto* j){return j && j->job_type==df::job_type::TradeAtDepot;})) {
            // The native request creates this job immediately, with no fixed destination or worker.
            auto job=new df::job();job->job_type=df::job_type::TradeAtDepot;
            auto holder=df::allocate<df::general_ref_building_holderst>();holder->building_id=b->id;
            job->general_refs.push_back(holder);b->jobs.push_back(job);Job::linkIntoWorld(job);Job::checkBuildingsNow();
        }
        return true;}
    case CommandType::SetItemTradeMark:return markTrade(p,out);
    case CommandType::ExecuteCaravanTrade:return trade(p,out);
    case CommandType::SetDiplomacyImportPriority: {auto m=meeting(p.meeting_index);if(!meetingActive(m) || !m->sell_requests) return fail(out,"没有正在接收进口请求的外交会谈");
        if(!phase9IndexValid(p.sell_category_id,m->sell_requests->priority.size()) || !phase9IndexValid(p.sell_entry_index,m->sell_requests->priority[p.sell_category_id].size())) return fail(out,"进口请求类别或物品下标无效");
        m->sell_requests->priority[p.sell_category_id][p.sell_entry_index]=static_cast<int8_t>(std::clamp<int>(p.import_priority,0,4));return true;}
    case CommandType::ConcludeDiplomacyMeeting: {auto m=meeting(p.meeting_index);if(!meetingActive(m)) return fail(out,"外交会谈已经结束");m->flags.bits.success=true;
        if(game) {auto& diplomacy=game->main_interface.diplomacy;if(diplomacy.dipev==m || diplomacy.environment.dipev==m) {diplomacy.taking_requests=false;diplomacy.selecting_land_holder_position=false;diplomacy.open=false;}}
        // dipscript_popup is also referenced by interface/script environments (mm).
        // Leave popup ownership and retirement to the engine to avoid dangling pointers.
        return true;}
    case CommandType::ResolvePetition:return resolvePetition(p,out);
    case CommandType::DispatchSquadMission:return dispatch(p,out);
    case CommandType::CancelSquadMission:return cancelMission(p,out);
    case CommandType::ScheduleInterrogation:case CommandType::ConvictCrimeSuspect:return justice(command,out);
    case CommandType::AssignArtifactPedestal:return assignPedestal(p,out);
    default:return fail(out,"不支持的 Phase 9 命令");
    }
}
} // namespace modern_ui
