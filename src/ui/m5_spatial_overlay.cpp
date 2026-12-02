#include "m5_spatial_overlay.h"

#include "bridge/viewport_projector.h"
#include "modern_widgets.h"
#include "ui_locale.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modern_ui {

namespace {

constexpr ImGuiWindowFlags kCanvasNoInputFlags =
    ImGuiWindowFlags_NoInputs |
    ImGuiWindowFlags_NoBackground |
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoBringToFrontOnFocus;

constexpr ImGuiWindowFlags kCompactControlFlags =
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoFocusOnAppearing |
    ImGuiWindowFlags_NoNav |
    ImGuiWindowFlags_AlwaysAutoResize;

thread_local bool t_m5_en = false;

struct ScopedM5En {
    bool prev;
    explicit ScopedM5En(bool en) noexcept : prev(t_m5_en) { t_m5_en = en; }
    ~ScopedM5En() noexcept { t_m5_en = prev; }
};

std::string svToStr(std::string_view sv) {
    return std::string(sv.data(), sv.size());
}

ImU32 withAlpha(const ImVec4& col, float alpha) noexcept {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, std::clamp(alpha, 0.0f, 1.0f)));
}

void emitFocusCoord(const WorldCoord& coord, std::vector<UiCommand>& out_commands) {
    if (!coord.valid()) {
        return;
    }
    UiCommand cmd{};
    cmd.type = CommandType::FocusCoord;
    cmd.target_coord = coord;
    out_commands.push_back(std::move(cmd));
}

// 与 tileSpanToLogicalRect (renderer_2d.hpp:1438) 严格互逆的整数像素格反投影
WorldCoord logicalToWorldSafe(const ViewportState& v, float x, float y) noexcept {
    if (v.viewport_zoom_factor <= 0 || v.map_dim_x <= 0 || v.map_dim_y <= 0 ||
        !std::isfinite(x) || !std::isfinite(y)) {
        return {};
    }
    const int64_t zoom = v.viewport_zoom_factor;
    const int64_t tile_px = (zoom * 32) / 128;
    if (tile_px <= 0) {
        return {};
    }
    auto unprojectAxis = [zoom](double rel_px, int32_t dim) noexcept -> int32_t {
        if (rel_px < 0.0) {
            return -1;
        }
        const int64_t max_px = (zoom * 32 * static_cast<int64_t>(dim)) / 128;
        if (rel_px >= static_cast<double>(max_px)) {
            return -1;
        }
        int64_t idx = std::clamp<int64_t>(
            static_cast<int64_t>((rel_px * 128.0) / static_cast<double>(zoom * 32)),
            0,
            static_cast<int64_t>(dim) - 1);
        while (idx > 0 && rel_px < static_cast<double>((zoom * 32 * idx) / 128)) {
            --idx;
        }
        while (idx + 1 < dim && rel_px >= static_cast<double>((zoom * 32 * (idx + 1)) / 128)) {
            ++idx;
        }
        return static_cast<int32_t>(idx);
    };
    const int32_t dx = unprojectAxis(static_cast<double>(x) - static_cast<double>(v.origin_x), v.map_dim_x);
    const int32_t dy = unprojectAxis(static_cast<double>(y) - static_cast<double>(v.origin_y), v.map_dim_y);
    if (dx < 0 || dy < 0) {
        return {};
    }
    return WorldCoord{v.window_x + dx, v.window_y + dy, v.window_z};
}

bool spansContainXY(const std::vector<TileRowSpan>& spans, int32_t x, int32_t y) noexcept {
    for (const auto& s : spans) {
        if (s.y == y && x >= s.x1 && x <= s.x2) {
            return true;
        }
    }
    return false;
}

std::vector<TileRowSpan> normalizeSpans(const std::vector<TileRowSpan>& raw) {
    std::vector<TileRowSpan> sorted;
    sorted.reserve(raw.size());
    for (const auto& s : raw) {
        if (s.x2 >= s.x1) {
            sorted.push_back(s);
        }
    }
    std::sort(sorted.begin(), sorted.end(), [](const TileRowSpan& a, const TileRowSpan& b) {
        if (a.y != b.y) {
            return a.y < b.y;
        }
        if (a.x1 != b.x1) {
            return a.x1 < b.x1;
        }
        return a.x2 < b.x2;
    });

    std::vector<TileRowSpan> merged;
    merged.reserve(sorted.size());
    for (const auto& s : sorted) {
        if (!merged.empty() && merged.back().y == s.y && s.x1 <= merged.back().x2 + 1) {
            merged.back().x2 = std::max(merged.back().x2, s.x2);
        } else {
            merged.push_back(s);
        }
    }
    return merged;
}

void drawDashedLine(ImDrawList* dl,
                    const ImVec2& p0,
                    const ImVec2& p1,
                    ImU32 col,
                    float thickness,
                    float dash_len,
                    float gap_len) {
    const float dx = p1.x - p0.x;
    const float dy = p1.y - p0.y;
    const float len = std::hypot(dx, dy);
    if (len < 0.5f) {
        return;
    }
    const float ux = dx / len;
    const float uy = dy / len;
    const float step = std::max(2.0f, dash_len + gap_len);
    for (float d = 0.0f; d < len; d += step) {
        const float d_end = std::min(len, d + dash_len);
        dl->AddLine(ImVec2(p0.x + ux * d, p0.y + uy * d),
                    ImVec2(p0.x + ux * d_end, p0.y + uy * d_end),
                    col,
                    thickness);
    }
}

// 计算 [x1, x2] 减去相邻行所有覆盖区间后的外轮廓水平边界段
void subtractRowSpans(int32_t x1,
                      int32_t x2,
                      const std::vector<TileRowSpan>& merged,
                      int32_t target_y,
                      std::vector<std::pair<int32_t, int32_t>>& out_segments) {
    out_segments.clear();
    auto it = std::lower_bound(merged.begin(), merged.end(), target_y,
                               [](const TileRowSpan& s, int32_t y) { return s.y < y; });
    int32_t cur = x1;
    while (it != merged.end() && it->y == target_y && cur <= x2) {
        if (it->x2 < cur) {
            ++it;
            continue;
        }
        if (it->x1 > x2) {
            break;
        }
        if (it->x1 > cur) {
            out_segments.emplace_back(cur, std::min(x2, it->x1 - 1));
        }
        cur = std::max(cur, it->x2 + 1);
        ++it;
    }
    if (cur <= x2) {
        out_segments.emplace_back(cur, x2);
    }
}

bool drawIrregularSpans(ImDrawList* dl,
                        const ViewportState& viewport,
                        int32_t z,
                        const std::vector<TileRowSpan>& raw_spans,
                        const ImVec2& canvas_min,
                        const ImVec2& canvas_max,
                        ImU32 fill_col,
                        ImU32 border_col,
                        float border_thickness,
                        bool dashed_double_alert,
                        ImU32 alert_col,
                        float scale,
                        ImVec2& out_first_visible_center) {
    if (z != viewport.window_z || raw_spans.empty()) {
        return false;
    }

    const std::vector<TileRowSpan> merged = normalizeSpans(raw_spans);
    if (merged.empty()) {
        return false;
    }

    bool any_visible = false;
    std::vector<std::pair<int32_t, int32_t>> segs;
    segs.reserve(8);

    const float dash_len = 6.0f * scale;
    const float gap_len = 4.0f * scale;
    const float inset = 2.0f * scale;

    for (const auto& s : merged) {
        float min_x = 0.0f;
        float min_y = 0.0f;
        float max_x = 0.0f;
        float max_y = 0.0f;
        if (!ViewportProjector::tileSpanToLogicalRect(viewport, z, s.y, s.x1, s.x2, min_x, min_y, max_x, max_y)) {
            continue;
        }
        if (max_x < canvas_min.x || min_x > canvas_max.x ||
            max_y < canvas_min.y || min_y > canvas_max.y) {
            continue;
        }
        if (!any_visible) {
            const float vis_x0 = std::max(min_x, canvas_min.x);
            const float vis_x1 = std::min(max_x, canvas_max.x);
            const float vis_y0 = std::max(min_y, canvas_min.y);
            const float vis_y1 = std::min(max_y, canvas_max.y);
            out_first_visible_center = ImVec2(0.5f * (vis_x0 + vis_x1), 0.5f * (vis_y0 + vis_y1));
            any_visible = true;
        }

        dl->AddRectFilled(ImVec2(min_x, min_y), ImVec2(max_x, max_y), fill_col);

        // 左右外轮廓竖边（同一行已合并相邻区间，因此端点必为外轮廓或洞口边界）
        dl->AddLine(ImVec2(min_x, min_y), ImVec2(min_x, max_y), border_col, border_thickness);
        dl->AddLine(ImVec2(max_x, min_y), ImVec2(max_x, max_y), border_col, border_thickness);
        if (dashed_double_alert) {
            drawDashedLine(dl, ImVec2(min_x + inset, min_y), ImVec2(min_x + inset, max_y),
                           alert_col, std::max(1.5f, border_thickness), dash_len, gap_len);
            drawDashedLine(dl, ImVec2(max_x - inset, min_y), ImVec2(max_x - inset, max_y),
                           alert_col, std::max(1.5f, border_thickness), dash_len, gap_len);
        }

        // 上外轮廓横边
        subtractRowSpans(s.x1, s.x2, merged, s.y - 1, segs);
        for (const auto& [ax, bx] : segs) {
            float hx0 = 0.0f;
            float hy0 = 0.0f;
            float hx1 = 0.0f;
            float hy1 = 0.0f;
            if (ViewportProjector::tileSpanToLogicalRect(viewport, z, s.y, ax, bx, hx0, hy0, hx1, hy1)) {
                dl->AddLine(ImVec2(hx0, hy0), ImVec2(hx1, hy0), border_col, border_thickness);
                if (dashed_double_alert) {
                    drawDashedLine(dl, ImVec2(hx0, hy0 + inset), ImVec2(hx1, hy0 + inset),
                                   alert_col, std::max(1.5f, border_thickness), dash_len, gap_len);
                }
            }
        }

        // 下外轮廓横边
        subtractRowSpans(s.x1, s.x2, merged, s.y + 1, segs);
        for (const auto& [ax, bx] : segs) {
            float hx0 = 0.0f;
            float hy0 = 0.0f;
            float hx1 = 0.0f;
            float hy1 = 0.0f;
            if (ViewportProjector::tileSpanToLogicalRect(viewport, z, s.y, ax, bx, hx0, hy0, hx1, hy1)) {
                dl->AddLine(ImVec2(hx0, hy1), ImVec2(hx1, hy1), border_col, border_thickness);
                if (dashed_double_alert) {
                    drawDashedLine(dl, ImVec2(hx0, hy1 - inset), ImVec2(hx1, hy1 - inset),
                                   alert_col, std::max(1.5f, border_thickness), dash_len, gap_len);
                }
            }
        }
    }

    return any_visible;
}

ImVec2 resolveVisibleAnchor(const ViewportState& viewport,
                            const WorldCoord& center,
                            const std::vector<TileRowSpan>& spans,
                            const ImVec2& canvas_min,
                            const ImVec2& canvas_max,
                            const ImVec2& fallback_span_center) noexcept {
    if (center.valid() && center.z == viewport.window_z && spansContainXY(spans, center.x, center.y)) {
        float cx = 0.0f;
        float cy = 0.0f;
        bool in_bounds = false;
        if (ViewportProjector::worldXYToLogicalCenter(viewport, center.x, center.y, cx, cy, &in_bounds) &&
            in_bounds &&
            cx >= canvas_min.x && cx <= canvas_max.x &&
            cy >= canvas_min.y && cy <= canvas_max.y) {
            return ImVec2(cx, cy);
        }
    }
    return fallback_span_center;
}

ImVec2 clampCardOrigin(const ImVec2& desired,
                       const ImVec2& card_size,
                       const ImVec2& canvas_min,
                       const ImVec2& canvas_max,
                       float pad) noexcept {
    const float min_x = canvas_min.x + pad;
    const float min_y = canvas_min.y + pad;
    const float max_x = std::max(min_x, canvas_max.x - card_size.x - pad);
    const float max_y = std::max(min_y, canvas_max.y - card_size.y - pad);
    return ImVec2(std::clamp(desired.x, min_x, max_x), std::clamp(desired.y, min_y, max_y));
}

bool rectsOverlap(const OverlayHitRect& a, const OverlayHitRect& b, float gap) noexcept {
    return (a.min_x < b.max_x + gap) && (a.max_x + gap > b.min_x) &&
           (a.min_y < b.max_y + gap) && (a.max_y + gap > b.min_y);
}

bool isHospitalSupplyMet(const HospitalSupplyItem& s) noexcept {
    return s.current >= s.desired;
}

std::string formatScaledQty(int32_t raw, int32_t unit_scale) {
    char buf[32];
    if (unit_scale <= 1) {
        std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(raw));
        return buf;
    }
    if (raw <= 0) {
        return "0";
    }
    if (raw % unit_scale == 0) {
        std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(raw / unit_scale));
        return buf;
    }
    // 使用向下截断到 0.1 避免如 14999/15000 进位成 "1.0" 误导为达标
    const int64_t tenths = (static_cast<int64_t>(raw) * 10) / static_cast<int64_t>(unit_scale);
    if (tenths <= 0) {
        return "<0.1";
    }
    const int64_t whole = tenths / 10;
    const int64_t frac = tenths % 10;
    if (raw < unit_scale && whole >= 1) {
        return "<1";
    }
    std::snprintf(buf, sizeof(buf), "%lld.%lld",
                  static_cast<long long>(whole),
                  static_cast<long long>(frac));
    return buf;
}

struct HospitalSupplySpec {
    const char* label;
    const char* unit;
    const HospitalSupplyItem* item;
};

std::array<HospitalSupplySpec, 7> collectHospitalSupplies(const HospitalSummary& h, bool en) noexcept {
    return {{
        {uiText(en, "夹板", "Splints"),   uiText(en, "件", ""), &h.splints},
        {uiText(en, "缝合线", "Thread"),  uiText(en, "轴", ""), &h.thread},
        {uiText(en, "布匹", "Cloth"),     uiText(en, "匹", ""), &h.cloth},
        {uiText(en, "拐杖", "Crutches"),  uiText(en, "件", ""), &h.crutches},
        {uiText(en, "石膏粉", "Plaster"), uiText(en, "份", ""), &h.powder},
        {uiText(en, "水桶", "Buckets"),   uiText(en, "只", ""), &h.buckets},
        {uiText(en, "肥皂", "Soap"),      uiText(en, "份", ""), &h.soap},
    }};
}

ImVec4 zoneTintColor(const CivzoneOverlayItem& zone, const ThemePalette& palette) noexcept {
    if (zone.is_hospital || zone.location_type_key == "HOSPITAL") {
        return ImVec4(0.24f, 0.80f, 0.72f, 1.0f);
    }
    const std::string_view key = !zone.location_type_key.empty()
        ? std::string_view(zone.location_type_key)
        : std::string_view(zone.zone_type_key);
    if (key == "Barracks" || key == "ArcheryRange" || key == "Dungeon" || key == "DUNGEON") {
        return ImVec4(0.84f, 0.44f, 0.34f, 1.0f);
    }
    if (key == "MeetingHall" || key == "DiningHall" || key == "INN_TAVERN" ||
        key == "TEMPLE" || key == "Temple" || key == "GUILDHALL" || key == "LIBRARY" || key == "Library") {
        return palette.accent_primary;
    }
    if (key == "Bedroom" || key == "Dormitory" || key == "Office" || key == "Tomb" || key == "TOMB") {
        return palette.info;
    }
    if (key == "Pen" || key == "AnimalTraining" || key == "PlantGathering" ||
        key == "Pond" || key == "WaterSource" || key == "FishingArea") {
        return ImVec4(0.46f, 0.76f, 0.42f, 1.0f);
    }
    return ImVec4(0.68f, 0.64f, 0.56f, 1.0f);
}

ImVec4 supplyLinkColor(SupplyLinkKind kind, const ThemePalette& palette) noexcept {
    (void)palette;
    switch (kind) {
        case SupplyLinkKind::PileToPile:
            return ImVec4(0.92f, 0.74f, 0.36f, 0.96f);
        case SupplyLinkKind::PileToWorkshop:
            return ImVec4(0.95f, 0.64f, 0.22f, 0.96f);
        case SupplyLinkKind::WorkshopToPile:
            return ImVec4(0.32f, 0.84f, 0.48f, 0.96f);
        case SupplyLinkKind::HaulingGive:
            return ImVec4(0.26f, 0.80f, 0.95f, 0.96f);
        case SupplyLinkKind::HaulingTake:
            return ImVec4(0.44f, 0.68f, 0.98f, 0.96f);
        case SupplyLinkKind::TrackStopDump:
            return ImVec4(1.00f, 0.86f, 0.24f, 0.98f);
    }
    return ImVec4(0.92f, 0.74f, 0.36f, 0.96f);
}

const char* supplyLinkKindLabel(SupplyLinkKind kind, bool en) noexcept {
    switch (kind) {
        case SupplyLinkKind::PileToPile:     return uiText(en, "储藏区 → 储藏区", "Stockpile → Stockpile");
        case SupplyLinkKind::PileToWorkshop: return uiText(en, "储藏区 → 车间", "Stockpile → Workshop");
        case SupplyLinkKind::WorkshopToPile: return uiText(en, "车间 → 储藏区", "Workshop → Stockpile");
        case SupplyLinkKind::HaulingGive:    return uiText(en, "货运站投送 (Give)", "Hauling Give");
        case SupplyLinkKind::HaulingTake:    return uiText(en, "货运站取货 (Take)", "Hauling Take");
        case SupplyLinkKind::TrackStopDump:  return uiText(en, "矿车轨道站倾倒", "Track Stop Dump");
    }
    return uiText(en, "物流连线", "Supply Link");
}

ImVec2 evalCubicBezier(const ImVec2& p0, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, float t) noexcept {
    const float u = 1.0f - t;
    const float tt = t * t;
    const float uu = u * u;
    const float uuu = uu * u;
    const float ttt = tt * t;
    return ImVec2(
        uuu * p0.x + 3.0f * uu * t * p1.x + 3.0f * u * tt * p2.x + ttt * p3.x,
        uuu * p0.y + 3.0f * uu * t * p1.y + 3.0f * u * tt * p2.y + ttt * p3.y);
}

ImVec2 evalCubicBezierTangent(const ImVec2& p0, const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, float t) noexcept {
    const float u = 1.0f - t;
    return ImVec2(
        3.0f * u * u * (p1.x - p0.x) + 6.0f * u * t * (p2.x - p1.x) + 3.0f * t * t * (p3.x - p2.x),
        3.0f * u * u * (p1.y - p0.y) + 6.0f * u * t * (p2.y - p1.y) + 3.0f * t * t * (p3.y - p2.y));
}

void drawStockpileBadge(ImDrawList* dl,
                        const StockpileOverlayItem& sp,
                        const ImVec2& anchor,
                        const ImVec2& canvas_min,
                        const ImVec2& canvas_max,
                        const ImVec4& accent,
                        int occ_pct,
                        const ThemePalette& palette,
                        float scale,
                        bool en) {
    char line1[160];
    const char* name = sp.display_name.empty() ? uiText(en, "储藏区", "Stockpile") : sp.display_name.c_str();
    std::snprintf(line1, sizeof(line1), "%s  %d%%%s", name, occ_pct, (occ_pct >= 95 ? uiText(en, " 满", " FULL") : ""));

    std::string line2;
    if (sp.max_barrels > 0 || sp.barrel_count > 0) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), uiText(en, "桶%d/%d", "Brl %d/%d"), sp.barrel_count, sp.max_barrels);
        line2 += buf;
    }
    if (sp.max_bins > 0 || sp.bin_count > 0) {
        if (!line2.empty()) line2 += " · ";
        char buf[32];
        std::snprintf(buf, sizeof(buf), uiText(en, "箱%d/%d", "Bin %d/%d"), sp.bin_count, sp.max_bins);
        line2 += buf;
    }
    if (sp.max_wheelbarrows > 0 || sp.wheelbarrow_count > 0) {
        if (!line2.empty()) line2 += " · ";
        char buf[32];
        std::snprintf(buf, sizeof(buf), uiText(en, "车%d/%d", "Whl %d/%d"), sp.wheelbarrow_count, sp.max_wheelbarrows);
        line2 += buf;
    }

    const char* warn_line = sp.isolated_links_only_warning
        ? uiText(en, "断链: 仅连线无输入源", "Isolated: links-only, no source")
        : nullptr;

    const ImVec2 sz1 = ImGui::CalcTextSize(line1);
    const ImVec2 sz2 = line2.empty() ? ImVec2(0.0f, 0.0f) : ImGui::CalcTextSize(line2.c_str());
    const ImVec2 szw = (warn_line != nullptr) ? ImGui::CalcTextSize(warn_line) : ImVec2(0.0f, 0.0f);

    const float pad_x = 6.0f * scale;
    const float pad_y = 4.0f * scale;
    const float gap_y = 2.0f * scale;
    const float w = std::max({sz1.x, sz2.x, szw.x}) + pad_x * 2.0f;
    float h = pad_y * 2.0f + sz1.y;
    if (!line2.empty()) h += gap_y + sz2.y;
    if (warn_line != nullptr) h += gap_y + szw.y;

    const ImVec2 origin = clampCardOrigin(
        ImVec2(anchor.x - w * 0.5f, anchor.y - h * 0.5f),
        ImVec2(w, h),
        canvas_min,
        canvas_max,
        4.0f * scale);
    const ImVec2 p1(origin.x + w, origin.y + h);

    const ImU32 bg = withAlpha(palette.surface_container_low, 0.95f);
    const ImU32 border = sp.isolated_links_only_warning ? palette.col_crisis : palette.col_outline_strong;
    dl->AddRectFilled(origin, p1, bg, palette.radius_card);
    dl->AddRectFilled(origin,
                      ImVec2(origin.x + 2.5f * scale, p1.y),
                      sp.isolated_links_only_warning ? palette.col_crisis : withAlpha(accent, 0.95f),
                      palette.radius_card,
                      ImDrawFlags_RoundCornersLeft);
    dl->AddRect(origin, p1, border, palette.radius_card, 0, sp.isolated_links_only_warning ? 1.8f : 1.3f);

    float y = origin.y + pad_y;
    dl->AddText(ImVec2(origin.x + pad_x, y), palette.col_text_primary, line1);
    y += sz1.y;
    if (!line2.empty()) {
        y += gap_y;
        dl->AddText(ImVec2(origin.x + pad_x, y), palette.col_text_secondary, line2.c_str());
        y += sz2.y;
    }
    if (warn_line != nullptr) {
        y += gap_y;
        dl->AddText(ImVec2(origin.x + pad_x, y), palette.col_crisis, warn_line);
    }
}

void drawHospitalBubble(ImDrawList* dl,
                        const CivzoneOverlayItem& zone,
                        const ImVec2& anchor,
                        const ImVec2& canvas_min,
                        const ImVec2& canvas_max,
                        const ThemePalette& palette,
                        float scale,
                        bool en) {
    const HospitalSummary& h = zone.hospital;
    const auto supplies = collectHospitalSupplies(h, en);

    int32_t shortage_count = 0;
    for (const auto& spec : supplies) {
        if (!isHospitalSupplyMet(*spec.item)) {
            ++shortage_count;
        }
    }
    const bool furniture_short = (h.beds <= 0 || h.tables <= 0 || h.containers <= 0);

    const char* title_name = !h.display_name.empty()
        ? h.display_name.c_str()
        : (!zone.display_name.empty() ? zone.display_name.c_str() : uiText(en, "医院", "Hospital"));

    char header_buf[160];
    if (shortage_count > 0) {
        std::snprintf(header_buf, sizeof(header_buf),
                      uiText(en, "医院: %s  [缺%d项物资]", "Hospital: %s  [%d short]"),
                      title_name, shortage_count);
    } else if (furniture_short) {
        std::snprintf(header_buf, sizeof(header_buf),
                      uiText(en, "医院: %s  [缺基础家具]", "Hospital: %s  [Low Furniture]"),
                      title_name);
    } else {
        std::snprintf(header_buf, sizeof(header_buf),
                      uiText(en, "医院: %s  [完备]", "Hospital: %s  [Ready]"),
                      title_name);
    }

    char furn_buf[128];
    std::snprintf(furn_buf, sizeof(furn_buf),
                  uiText(en, "床 %d · 手术台 %d · 牵引床 %d · 医疗箱 %d", "Beds %d · Tables %d · Traction %d · Chests %d"),
                  h.beds, h.tables, h.traction_benches, h.containers);

    struct SupplyChipText {
        std::string text;
        ImU32 color;
        ImVec2 size;
    };
    std::array<SupplyChipText, 7> chips{};
    for (size_t i = 0; i < supplies.size(); ++i) {
        const auto& s = *supplies[i].item;
        const std::string cur_str = formatScaledQty(s.current, s.unit_scale);
        const std::string des_str = formatScaledQty(s.desired, s.unit_scale);
        chips[i].text = std::string(supplies[i].label) + " " + cur_str + "/" + des_str + supplies[i].unit;
        if (s.desired <= 0 && s.current <= 0) {
            chips[i].color = palette.col_text_secondary;
        } else if (isHospitalSupplyMet(s)) {
            chips[i].color = palette.col_healthy;
        } else if (s.current <= 0) {
            chips[i].color = palette.col_crisis;
        } else {
            chips[i].color = palette.col_warning;
        }
        chips[i].size = ImGui::CalcTextSize(chips[i].text.c_str());
    }

    const float pad_x = 8.0f * scale;
    const float pad_y = 6.0f * scale;
    const float gap_y = 3.0f * scale;
    const float col_gap = 10.0f * scale;

    // 7 项物资按 2 列紧凑网格排布（4 行）
    float left_col_w = 0.0f;
    float right_col_w = 0.0f;
    for (size_t i = 0; i < chips.size(); ++i) {
        if ((i % 2) == 0) {
            left_col_w = std::max(left_col_w, chips[i].size.x);
        } else {
            right_col_w = std::max(right_col_w, chips[i].size.x);
        }
    }

    const ImVec2 header_sz = ImGui::CalcTextSize(header_buf);
    const ImVec2 furn_sz = ImGui::CalcTextSize(furn_buf);
    const float grid_w = left_col_w + col_gap + right_col_w;
    const float w = std::max({header_sz.x, furn_sz.x, grid_w}) + pad_x * 2.0f;
    const float row_h = ImGui::GetTextLineHeight();
    const float h_total = pad_y * 2.0f + header_sz.y + gap_y + furn_sz.y + gap_y * 2.0f +
                          4.0f * row_h + 3.0f * gap_y;

    const ImVec2 origin = clampCardOrigin(
        ImVec2(anchor.x - w * 0.5f, anchor.y - h_total - 8.0f * scale),
        ImVec2(w, h_total),
        canvas_min,
        canvas_max,
        6.0f * scale);
    const ImVec2 p1(origin.x + w, origin.y + h_total);

    const ImU32 border_col = (shortage_count > 0)
        ? palette.col_crisis
        : (furniture_short ? palette.col_warning : palette.col_healthy);
    dl->AddRectFilled(origin, p1, withAlpha(palette.surface_container_low, 0.97f), palette.radius_card);
    dl->AddRect(origin, p1, border_col, palette.radius_card, 0, 1.5f);

    float y = origin.y + pad_y;
    dl->AddText(ImVec2(origin.x + pad_x, y),
                (shortage_count > 0) ? palette.col_crisis : palette.col_accent_primary,
                header_buf);
    y += header_sz.y + gap_y;

    dl->AddText(ImVec2(origin.x + pad_x, y),
                furniture_short ? palette.col_warning : palette.col_text_secondary,
                furn_buf);
    y += furn_sz.y + gap_y;

    dl->AddLine(ImVec2(origin.x + pad_x, y), ImVec2(p1.x - pad_x, y), palette.col_outline_subtle, 1.0f);
    y += gap_y;

    for (size_t i = 0; i < chips.size(); i += 2) {
        dl->AddText(ImVec2(origin.x + pad_x, y), chips[i].color, chips[i].text.c_str());
        if (i + 1 < chips.size()) {
            dl->AddText(ImVec2(origin.x + pad_x + left_col_w + col_gap, y),
                        chips[i + 1].color,
                        chips[i + 1].text.c_str());
        }
        y += row_h + gap_y;
    }
}

void drawZoneSimpleLabel(ImDrawList* dl,
                         const CivzoneOverlayItem& zone,
                         const ImVec2& anchor,
                         const ImVec2& canvas_min,
                         const ImVec2& canvas_max,
                         const ImVec4& tint,
                         const I18nManager& i18n,
                         GlossaryMode mode,
                         const ThemePalette& palette,
                         float scale) {
    const std::string_view type_key = !zone.location_type_key.empty()
        ? std::string_view(zone.location_type_key)
        : std::string_view(zone.zone_type_key);
    const std::string type_zh = svToStr(i18n.translateTerm(type_key, mode));

    std::string label = !zone.display_name.empty() ? zone.display_name : type_zh;
    if (label.empty()) {
        label = uiText(i18n, "活动区", "Zone");
    }
    if (!zone.owner_name.empty()) {
        label += " · ";
        label += zone.owner_name;
    }

    const ImVec2 sz = ImGui::CalcTextSize(label.c_str());
    const float pad_x = 5.0f * scale;
    const float pad_y = 2.5f * scale;
    const float w = sz.x + pad_x * 2.0f;
    const float h = sz.y + pad_y * 2.0f;

    const ImVec2 origin = clampCardOrigin(
        ImVec2(anchor.x - w * 0.5f, anchor.y - h * 0.5f),
        ImVec2(w, h),
        canvas_min,
        canvas_max,
        4.0f * scale);
    const ImVec2 p1(origin.x + w, origin.y + h);

    dl->AddRectFilled(origin, p1, withAlpha(palette.surface_container_low, zone.active ? 0.94f : 0.82f), palette.radius_card);
    dl->AddRect(origin, p1, zone.active ? palette.col_outline_strong : withAlpha(tint, 0.65f), palette.radius_card, 0, 1.1f);
    dl->AddText(ImVec2(origin.x + pad_x, origin.y + pad_y),
                zone.active ? palette.col_text_primary : palette.col_text_secondary,
                label.c_str());
}

void drawSupplyLinks(ImDrawList* dl,
                     const OverlaySnapshot& ov,
                     const ViewportState& viewport,
                     const ThemePalette& palette,
                     float scale) {
    const float phase = std::fmod(static_cast<float>(ImGui::GetTime()) * 0.45f, 1.0f);

    for (size_t i = 0; i < ov.links.size(); ++i) {
        const auto& edge = ov.links[i];
        const bool from_on_z = edge.from_pos.valid() && (edge.from_pos.z == viewport.window_z);
        const bool to_on_z = edge.to_pos.valid() && (edge.to_pos.z == viewport.window_z);
        if (!from_on_z && !to_on_z) {
            continue;
        }

        float fx = 0.0f;
        float fy = 0.0f;
        float tx = 0.0f;
        float ty = 0.0f;
        if (!edge.from_pos.valid() || !edge.to_pos.valid() ||
            !ViewportProjector::worldXYToLogicalCenter(viewport, edge.from_pos.x, edge.from_pos.y, fx, fy) ||
            !ViewportProjector::worldXYToLogicalCenter(viewport, edge.to_pos.x, edge.to_pos.y, tx, ty)) {
            continue;
        }

        const ImVec4 col_v = supplyLinkColor(edge.kind, palette);
        const ImU32 col = ImGui::ColorConvertFloat4ToU32(col_v);
        const ImU32 shadow = IM_COL32(10, 8, 6, 130);

        const float dx = tx - fx;
        const float dy = ty - fy;
        const float dist = std::hypot(dx, dy);

        if (dist <= 1.5f) {
            // 同 XY 跨 Z 竖井传输：绘制双层定位环
            dl->AddCircle(ImVec2(fx, fy), 7.5f * scale, shadow, 16, 3.0f * scale);
            dl->AddCircle(ImVec2(fx, fy), 7.5f * scale, col, 16, 1.8f * scale);
            continue;
        }

        // 同向平行重边微偏移
        int parallel_idx = 0;
        for (size_t j = 0; j < i; ++j) {
            const auto& prev = ov.links[j];
            if (prev.from_pos.x == edge.from_pos.x && prev.from_pos.y == edge.from_pos.y &&
                prev.to_pos.x == edge.to_pos.x && prev.to_pos.y == edge.to_pos.y) {
                ++parallel_idx;
            }
        }

        const float nx = -dy / dist;
        const float ny = dx / dist;
        const float arc = std::clamp(dist * 0.18f, 12.0f * scale, 54.0f * scale) +
                          static_cast<float>(parallel_idx) * 10.0f * scale;

        const ImVec2 p0(fx, fy);
        const ImVec2 p3(tx, ty);
        const ImVec2 p1(fx + dx * 0.25f + nx * arc, fy + dy * 0.25f + ny * arc);
        const ImVec2 p2(fx + dx * 0.75f + nx * arc, fy + dy * 0.75f + ny * arc);

        dl->AddBezierCubic(p0, p1, p2, p3, shadow, 3.4f * scale);
        dl->AddBezierCubic(p0, p1, p2, p3, col, 1.9f * scale);

        // 起点圆点
        dl->AddCircleFilled(p0, 3.0f * scale, col);

        // 方向箭头（位于曲线 86% 处，避免被目标标签或跨 Z 徽章遮挡）
        const float arrow_t = 0.86f;
        const ImVec2 tip = evalCubicBezier(p0, p1, p2, p3, arrow_t);
        const ImVec2 tan = evalCubicBezierTangent(p0, p1, p2, p3, arrow_t);
        const float tan_len = std::hypot(tan.x, tan.y);
        if (tan_len > 0.01f) {
            const float ux = tan.x / tan_len;
            const float uy = tan.y / tan_len;
            const float px = -uy;
            const float py = ux;
            const float head_len = 8.0f * scale;
            const float head_w = 4.5f * scale;
            const ImVec2 left(tip.x - ux * head_len + px * head_w, tip.y - uy * head_len + py * head_w);
            const ImVec2 right(tip.x - ux * head_len - px * head_w, tip.y - uy * head_len - py * head_w);
            dl->AddTriangleFilled(tip, left, right, col);
        }

        // 随时间流动的光点（双脉冲）
        for (int pulse = 0; pulse < 2; ++pulse) {
            const float t = std::fmod(phase + 0.5f * static_cast<float>(pulse), 1.0f);
            const ImVec2 dot = evalCubicBezier(p0, p1, p2, p3, t);
            dl->AddCircleFilled(dot, 3.8f * scale, withAlpha(col_v, 0.35f));
            dl->AddCircleFilled(dot, 2.2f * scale, IM_COL32(255, 250, 232, 240));
        }

        // 矿车轨道站倾倒专属亮金菱形落点标识
        if (edge.kind == SupplyLinkKind::TrackStopDump) {
            const float r = 6.0f * scale;
            const ImVec2 diamond[4] = {
                ImVec2(p3.x, p3.y - r),
                ImVec2(p3.x + r, p3.y),
                ImVec2(p3.x, p3.y + r),
                ImVec2(p3.x - r, p3.y),
            };
            dl->AddConvexPolyFilled(diamond, 4, withAlpha(col_v, 0.36f));
            dl->AddPolyline(diamond, 4, col, ImDrawFlags_Closed, 1.8f * scale);
        }
    }
}

bool pointHitsAny(const std::vector<OverlayHitRect>& rects, float x, float y) noexcept {
    for (const auto& r : rects) {
        if (r.contains(x, y)) {
            return true;
        }
    }
    return false;
}

} // namespace

void M5SpatialOverlay::resetSessionState() noexcept {
    open_ = false;
    show_stockpiles_ = true;
    show_zones_ = true;
    show_supply_links_ = true;
    isolated_cycle_idx_ = 0;
    hospital_cycle_idx_ = 0;
}

bool M5SpatialOverlay::canRender(bool suspended_by_modal,
                                 const FortressSnapshot& snapshot,
                                 const ModConfig& config) const noexcept {
    return open_ &&
           !suspended_by_modal &&
           config.hud_visible &&
           snapshot.world_loaded &&
           snapshot.map_loaded &&
           (snapshot.ui_takeover_active || snapshot.in_dwarfmode_default);
}

void M5SpatialOverlay::renderBackground(const ImVec2& display_size,
                                        float top_bar_h,
                                        float scale,
                                        bool suspended_by_modal,
                                        const FortressSnapshot& snapshot,
                                        const ModConfig& config,
                                        const I18nManager& i18n,
                                        const ThemePalette& palette,
                                        float bottom_reserve) const {
    if (!canRender(suspended_by_modal, snapshot, config) || snapshot.overlay == nullptr) {
        return;
    }

    const float resolved_bottom = (bottom_reserve >= 0.0f)
        ? bottom_reserve
        : (snapshot.ui_takeover_active ? (config.hud_visible ? 42.0f * scale : 0.0f) : 62.0f * scale);
    const float safe_bottom = std::max(top_bar_h, display_size.y - resolved_bottom);
    const ImVec2 label_min(0.0f, top_bar_h);
    const ImVec2 label_max(display_size.x, safe_bottom);
    // 接管模式下空间叠层画布覆盖全屏 0..display_size.y（无 62*scale 原版死区），文字气泡仍在安全区钳位
    const ImVec2 canvas_min = snapshot.ui_takeover_active ? ImVec2(0.0f, 0.0f) : label_min;
    const ImVec2 canvas_max = snapshot.ui_takeover_active ? display_size : label_max;
    if (canvas_max.x <= canvas_min.x + 1.0f || canvas_max.y <= canvas_min.y + 1.0f) {
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display_size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##ModernUiSpatialCanvas", nullptr, kCanvasNoInputFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(canvas_min, canvas_max, true);

        const bool en = i18n.isEnglishUi();
        const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);
        const OverlaySnapshot& ov = *snapshot.overlay;

        // 1. 活动区与医院精确 spans 色块
        if (show_zones_) {
            for (const auto& zone : ov.zones) {
                if (zone.z != snapshot.viewport.window_z || zone.spans.empty()) {
                    continue;
                }
                const ImVec4 tint = zoneTintColor(zone, palette);
                const float fill_a = zone.is_hospital ? 0.24f : (zone.active ? 0.17f : 0.10f);
                const float rim_a = zone.is_hospital ? 0.90f : (zone.active ? 0.72f : 0.40f);
                ImVec2 first_vis{};
                if (!drawIrregularSpans(dl,
                                        snapshot.viewport,
                                        zone.z,
                                        zone.spans,
                                        canvas_min,
                                        canvas_max,
                                        withAlpha(tint, fill_a),
                                        withAlpha(tint, rim_a),
                                        zone.is_hospital ? 1.8f : 1.2f,
                                        false,
                                        0,
                                        scale,
                                        first_vis)) {
                    continue;
                }
                const ImVec2 anchor = resolveVisibleAnchor(
                    snapshot.viewport, zone.center, zone.spans, label_min, label_max, first_vis);
                if (zone.is_hospital) {
                    drawHospitalBubble(dl, zone, anchor, label_min, label_max, palette, scale, en);
                } else {
                    drawZoneSimpleLabel(dl, zone, anchor, label_min, label_max, tint, i18n, eff_mode, palette, scale);
                }
            }
        }

        // 2. 储藏区精确 spans 色块、占用率着色与断链告警轮廓
        if (show_stockpiles_) {
            for (const auto& sp : ov.stockpiles) {
                if (sp.z != snapshot.viewport.window_z || sp.spans.empty()) {
                    continue;
                }
                const int32_t denom = std::max<int32_t>(1, sp.total_tiles);
                const float occ = std::clamp(static_cast<float>(sp.occupied_tiles) / static_cast<float>(denom), 0.0f, 1.0f);
                const int occ_pct = static_cast<int>(std::round(occ * 100.0f));

                ImVec4 accent = palette.healthy;
                float fill_a = 0.22f;
                if (occ >= 0.95f) {
                    accent = palette.crisis;
                    fill_a = 0.30f;
                } else if (occ >= 0.75f) {
                    accent = palette.warning;
                    fill_a = 0.26f;
                }

                ImVec2 first_vis{};
                if (!drawIrregularSpans(dl,
                                        snapshot.viewport,
                                        sp.z,
                                        sp.spans,
                                        canvas_min,
                                        canvas_max,
                                        withAlpha(accent, fill_a),
                                        sp.isolated_links_only_warning ? palette.col_crisis : withAlpha(accent, 0.88f),
                                        sp.isolated_links_only_warning ? 2.0f : 1.4f,
                                        sp.isolated_links_only_warning,
                                        palette.col_crisis,
                                        scale,
                                        first_vis)) {
                    continue;
                }
                const ImVec2 anchor = resolveVisibleAnchor(
                    snapshot.viewport, sp.center, sp.spans, label_min, label_max, first_vis);
                drawStockpileBadge(dl, sp, anchor, label_min, label_max, accent, occ_pct, palette, scale, en);
            }
        }

        // 3. 动态物流供应链有向贝塞尔曲线
        if (show_supply_links_) {
            drawSupplyLinks(dl, ov, snapshot.viewport, palette, scale);
        }

        dl->PopClipRect();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void M5SpatialOverlay::renderFloatingToolbar(const ImVec2& display_size,
                                             float top_bar_h,
                                             float bottom_reserve,
                                             float scale,
                                             const FortressSnapshot& snapshot,
                                             const ThemePalette& palette,
                                             std::vector<OverlayHitRect>& out_interactive_rects,
                                             std::vector<UiCommand>& out_commands) {
    const bool en = t_m5_en;
    const float safe_bottom = std::max(top_bar_h, display_size.y - std::max(0.0f, bottom_reserve));
    const float pos_y = std::min(top_bar_h + 6.0f * scale, std::max(top_bar_h, safe_bottom - 34.0f * scale));

    ImGui::SetNextWindowPos(ImVec2(10.0f * scale, pos_y), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 6.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * scale, 3.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette.surface_dim);

    if (ImGui::Begin("##ModernUiSpatialBar", nullptr, kCompactControlFlags)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (ws.x > 0.0f && ws.y > 0.0f) {
            out_interactive_rects.push_back(OverlayHitRect{wp.x, wp.y, wp.x + ws.x, wp.y + ws.y});
        }

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(palette.text_primary, "%s", uiText(en, "空间图层", "Spatial Overlay"));
        ImGui::SameLine(0.0f, 6.0f * scale);

        auto toggleCapsule = [&](const char* label, bool& flag) {
            if (filterChip(label, label, flag, palette, scale)) {
                flag = !flag;
            }
        };

        toggleCapsule(uiText(en, "储藏区", "Stockpiles"), show_stockpiles_);
        ImGui::SameLine(0.0f, 4.0f * scale);
        toggleCapsule(uiText(en, "区域/医院", "Zones / Hospital"), show_zones_);
        ImGui::SameLine(0.0f, 4.0f * scale);
        toggleCapsule(uiText(en, "物流连线", "Supply Links"), show_supply_links_);

        if (snapshot.overlay != nullptr) {
            const auto& ov = *snapshot.overlay;
            std::vector<const StockpileOverlayItem*> isolated_list;
            for (const auto& sp : ov.stockpiles) {
                if (sp.isolated_links_only_warning && sp.center.valid()) {
                    isolated_list.push_back(&sp);
                }
            }
            const int32_t isolated_cnt = std::max<int32_t>(
                ov.isolated_stockpile_count,
                static_cast<int32_t>(isolated_list.size()));
            if (isolated_cnt > 0) {
                ImGui::SameLine(0.0f, 6.0f * scale);
                ImGui::PushStyleColor(ImGuiCol_Button, palette.crisis_container);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                                      ImVec4(palette.crisis.x * 0.28f + palette.crisis_container.x * 0.72f,
                                             palette.crisis.y * 0.28f + palette.crisis_container.y * 0.72f,
                                             palette.crisis.z * 0.28f + palette.crisis_container.z * 0.72f,
                                             1.0f));
                ImGui::PushStyleColor(ImGuiCol_Border, palette.crisis);
                char iso_buf[48];
                std::snprintf(iso_buf, sizeof(iso_buf),
                              uiText(en, "断链储藏区 (%d)", "Isolated Piles (%d)"),
                              isolated_cnt);
                if (ImGui::Button(iso_buf) && !isolated_list.empty()) {
                    const StockpileOverlayItem* target = isolated_list[isolated_cycle_idx_ % isolated_list.size()];
                    isolated_cycle_idx_ = (isolated_cycle_idx_ + 1) % isolated_list.size();
                    emitFocusCoord(target->center, out_commands);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", uiText(en,
                                                   "点击依次定位开启「仅接受连线」但无任何上游输入源的储藏区",
                                                   "Cycle through stockpiles set to links-only with no incoming supply links"));
                }
                ImGui::PopStyleColor(3);
            }

            std::vector<const CivzoneOverlayItem*> hospital_list;
            for (const auto& z : ov.zones) {
                if (z.is_hospital && z.center.valid()) {
                    hospital_list.push_back(&z);
                }
            }
            if (ov.hospital_zone_count > 0 || !hospital_list.empty()) {
                ImGui::SameLine(0.0f, 5.0f * scale);
                ImGui::PushStyleColor(ImGuiCol_Border, palette.healthy);
                if (ImGui::Button(uiText(en, "定位医院", "Find Hospital")) && !hospital_list.empty()) {
                    const CivzoneOverlayItem* target = hospital_list[hospital_cycle_idx_ % hospital_list.size()];
                    hospital_cycle_idx_ = (hospital_cycle_idx_ + 1) % hospital_list.size();
                    emitFocusCoord(target->center, out_commands);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", uiText(en,
                                                   "点击定位要塞医院区域与物资完备度气泡",
                                                   "Focus hospital zones and supply readiness bubbles"));
                }
                ImGui::PopStyleColor();
            }
        }

        ImGui::SameLine(0.0f, 6.0f * scale);
        if (ImGui::Button(uiText(en, "关闭", "Close"))) {
            open_ = false;
        }

        drawCarvedPanelDecor(ImGui::GetWindowDrawList(),
                             wp,
                             ImVec2(wp.x + ws.x, wp.y + ws.y),
                             palette,
                             scale,
                             false);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void M5SpatialOverlay::renderCrossZBadges(const ImVec2& canvas_min,
                                          const ImVec2& canvas_max,
                                          float scale,
                                          const FortressSnapshot& snapshot,
                                          const ThemePalette& palette,
                                          const std::vector<OverlayHitRect>& blocked_hud_rects,
                                          std::vector<OverlayHitRect>& out_interactive_rects,
                                          std::vector<UiCommand>& out_commands) const {
    if (!show_supply_links_ || snapshot.overlay == nullptr) {
        return;
    }

    struct CrossZBadgeItem {
        WorldCoord anchor_world;
        WorldCoord target_world;
        float anchor_x = 0.0f;
        float anchor_y = 0.0f;
        int32_t dz = 0;
        bool outgoing = true;
        SupplyLinkKind kind = SupplyLinkKind::PileToPile;
        std::string from_name;
        std::string to_name;
        int32_t count = 1;
    };

    std::vector<CrossZBadgeItem> badges;
    const auto& ov = *snapshot.overlay;
    const ViewportState& v = snapshot.viewport;

    for (const auto& edge : ov.links) {
        if (edge.delta_z == 0 || !edge.from_pos.valid() || !edge.to_pos.valid()) {
            continue;
        }

        auto tryAdd = [&](const WorldCoord& anchor_w,
                          const WorldCoord& other_w,
                          int32_t dz_step,
                          bool is_outgoing) {
            if (anchor_w.z != v.window_z || dz_step == 0) {
                return;
            }
            float ax = 0.0f;
            float ay = 0.0f;
            bool in_bounds = false;
            if (!ViewportProjector::worldXYToLogicalCenter(v, anchor_w.x, anchor_w.y, ax, ay, &in_bounds) ||
                !in_bounds) {
                return;
            }
            if (ax < canvas_min.x || ax > canvas_max.x ||
                ay < canvas_min.y || ay > canvas_max.y) {
                return;
            }

            // 同起点且同目标对端合并计数，避免重复叠放
            for (auto& existing : badges) {
                if (existing.anchor_world.x == anchor_w.x &&
                    existing.anchor_world.y == anchor_w.y &&
                    existing.target_world.x == other_w.x &&
                    existing.target_world.y == other_w.y &&
                    existing.target_world.z == other_w.z &&
                    existing.outgoing == is_outgoing) {
                    ++existing.count;
                    return;
                }
            }

            CrossZBadgeItem item{};
            item.anchor_world = anchor_w;
            item.target_world = other_w;
            item.anchor_x = ax;
            item.anchor_y = ay;
            item.dz = dz_step;
            item.outgoing = is_outgoing;
            item.kind = edge.kind;
            item.from_name = edge.from_name;
            item.to_name = edge.to_name;
            badges.push_back(std::move(item));
        };

        if (edge.from_pos.z == v.window_z) {
            tryAdd(edge.from_pos, edge.to_pos, edge.to_pos.z - edge.from_pos.z, true);
        }
        if (edge.to_pos.z == v.window_z) {
            tryAdd(edge.to_pos, edge.from_pos, edge.from_pos.z - edge.to_pos.z, false);
        }
    }

    if (badges.empty()) {
        return;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * scale, 2.5f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f * scale);
    ImGui::PushStyleColor(ImGuiCol_Button,
                          ImVec4(palette.surface_dim.x * 0.72f + palette.accent_primary.x * 0.28f,
                                 palette.surface_dim.y * 0.72f + palette.accent_primary.y * 0.28f,
                                 palette.surface_dim.z * 0.72f + palette.accent_primary.z * 0.28f,
                                 0.94f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          ImVec4(palette.accent_container.x * 0.65f + palette.accent_primary.x * 0.35f,
                                 palette.accent_container.y * 0.65f + palette.accent_primary.y * 0.35f,
                                 palette.accent_container.z * 0.65f + palette.accent_primary.z * 0.35f,
                                 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, palette.accent_primary);

    const float pad = 4.0f * scale;
    const float gap = 2.0f * scale;
    const ImGuiStyle& style = ImGui::GetStyle();

    for (size_t i = 0; i < badges.size(); ++i) {
        const auto& b = badges[i];

        char btn_label[64];
        const char* dir = b.outgoing ? "->" : "<-";
        const char* sign = (b.dz > 0) ? "+" : "";
        if (b.count > 1) {
            std::snprintf(btn_label, sizeof(btn_label), "%s Z%s%d (%d)",
                          dir, sign, static_cast<int>(b.dz), static_cast<int>(b.count));
        } else {
            std::snprintf(btn_label, sizeof(btn_label), "%s Z%s%d",
                          dir, sign, static_cast<int>(b.dz));
        }

        const ImVec2 txt_sz = ImGui::CalcTextSize(btn_label, nullptr, true);
        const float est_w = txt_sz.x + style.FramePadding.x * 2.0f;
        const float est_h = txt_sz.y;
        const float step_y = est_h + 4.0f * scale;

        const float min_x = std::ceil(canvas_min.x + pad);
        const float min_y = std::ceil(canvas_min.y + pad);
        const float max_x = std::floor(canvas_max.x - est_w - pad);
        const float max_y = std::floor(canvas_max.y - est_h - pad);
        if (max_x < min_x || max_y < min_y) {
            continue;
        }

        auto hasConflict = [&](const ImVec2& p) noexcept {
            const OverlayHitRect cand{p.x, p.y, p.x + est_w, p.y + est_h};
            for (const auto& r : blocked_hud_rects) {
                if (rectsOverlap(cand, r, gap)) {
                    return true;
                }
            }
            for (const auto& r : out_interactive_rects) {
                if (rectsOverlap(cand, r, gap)) {
                    return true;
                }
            }
            return false;
        };

        auto clampOrigin = [&](const ImVec2& raw) noexcept {
            return ImVec2(
                std::clamp(std::round(raw.x), min_x, max_x),
                std::clamp(std::round(raw.y), min_y, max_y));
        };

        auto tryPos = [&](const ImVec2& raw, ImVec2& out_pos) noexcept {
            const ImVec2 clamped = clampOrigin(raw);
            if (!hasConflict(clamped)) {
                out_pos = clamped;
                return true;
            }
            return false;
        };

        const ImVec2 base_raw(b.anchor_x + 8.0f * scale, b.anchor_y - est_h * 0.5f);
        const ImVec2 base_pos = clampOrigin(base_raw);
        const float left_x = b.anchor_x - 8.0f * scale - est_w;
        const int max_v_slots = std::max(
            4, static_cast<int>(std::ceil((canvas_max.y - canvas_min.y) / std::max(1.0f, step_y))) + 1);

        ImVec2 pos = base_pos;
        bool found = false;

        // 1. 右侧向下堆叠
        for (int slot = 0; slot <= max_v_slots && !found; ++slot) {
            found = tryPos(ImVec2(base_raw.x, base_raw.y + static_cast<float>(slot) * step_y), pos);
        }
        // 2. 右侧向上堆叠（靠近底边被钳位时向上展开）
        for (int slot = 1; slot <= max_v_slots && !found; ++slot) {
            const float dy = static_cast<float>(slot) * step_y;
            found = tryPos(ImVec2(base_pos.x, base_pos.y - dy), pos) ||
                    tryPos(ImVec2(base_raw.x, base_raw.y - dy), pos);
        }
        // 3. 左侧向下/向上堆叠（同时靠近右边与底边）
        if (!found) {
            found = tryPos(ImVec2(left_x, base_raw.y), pos) ||
                    tryPos(ImVec2(left_x, base_pos.y), pos);
        }
        for (int slot = 1; slot <= max_v_slots && !found; ++slot) {
            const float dy = static_cast<float>(slot) * step_y;
            found = tryPos(ImVec2(left_x, base_raw.y + dy), pos) ||
                    tryPos(ImVec2(left_x, base_pos.y - dy), pos) ||
                    tryPos(ImVec2(left_x, base_raw.y - dy), pos);
        }
        // 4. 完备障碍切线坐标搜索（消除步长量化漏缝）
        if (!found) {
            std::vector<float> cand_xs;
            std::vector<float> cand_ys;
            const size_t obs_count = blocked_hud_rects.size() + out_interactive_rects.size();
            cand_xs.reserve(4 + obs_count * 2);
            cand_ys.reserve(3 + obs_count * 2);

            cand_xs.push_back(min_x);
            cand_xs.push_back(max_x);
            cand_xs.push_back(base_pos.x);
            cand_xs.push_back(std::clamp(std::round(left_x), min_x, max_x));

            cand_ys.push_back(min_y);
            cand_ys.push_back(max_y);
            cand_ys.push_back(base_pos.y);

            auto collectObstacleTangents = [&](const std::vector<OverlayHitRect>& rects) {
                for (const auto& r : rects) {
                    cand_xs.push_back(std::clamp(std::ceil(r.max_x + gap), min_x, max_x));
                    cand_xs.push_back(std::clamp(std::floor(r.min_x - gap - est_w), min_x, max_x));
                    cand_ys.push_back(std::clamp(std::ceil(r.max_y + gap), min_y, max_y));
                    cand_ys.push_back(std::clamp(std::floor(r.min_y - gap - est_h), min_y, max_y));
                }
            };
            collectObstacleTangents(blocked_hud_rects);
            collectObstacleTangents(out_interactive_rects);

            auto dedup = [](std::vector<float>& vals) {
                std::sort(vals.begin(), vals.end());
                vals.erase(std::unique(vals.begin(), vals.end(),
                                       [](float a, float b) { return std::fabs(a - b) < 0.25f; }),
                           vals.end());
            };
            dedup(cand_xs);
            dedup(cand_ys);

            float best_dist_sq = std::numeric_limits<float>::infinity();
            for (const float gy : cand_ys) {
                for (const float gx : cand_xs) {
                    const ImVec2 candidate(gx, gy);
                    if (!hasConflict(candidate)) {
                        const float dx = gx - base_raw.x;
                        const float dy = gy - base_raw.y;
                        const float dist_sq = dx * dx + dy * dy;
                        if (!found || dist_sq < best_dist_sq) {
                            best_dist_sq = dist_sq;
                            pos = candidate;
                            found = true;
                        }
                    }
                }
            }
        }
        if (!found) {
            continue;
        }

        char win_name[48];
        std::snprintf(win_name, sizeof(win_name), "##M5CrossZBadge_%zu", i);
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        if (ImGui::Begin(win_name, nullptr, kCompactControlFlags | ImGuiWindowFlags_NoBackground)) {
            if (ImGui::SmallButton(btn_label)) {
                emitFocusCoord(b.target_world, out_commands);
            }
            if (ImGui::IsItemHovered()) {
                const bool en = t_m5_en;
                ImGui::BeginTooltip();
                ImGui::TextColored(palette.accent_primary,
                                   uiText(en, "跨 Z 层物流跳转 (%s)", "Cross-Z Supply Jump (%s)"),
                                   supplyLinkKindLabel(b.kind, en));
                if (!b.from_name.empty() || !b.to_name.empty()) {
                    ImGui::Text("%s → %s",
                                b.from_name.empty() ? uiText(en, "起点", "Source") : b.from_name.c_str(),
                                b.to_name.empty() ? uiText(en, "终点", "Target") : b.to_name.c_str());
                }
                ImGui::TextColored(palette.info,
                                   uiText(en, "目标坐标: (%d, %d, Z:%d)", "Target: (%d, %d, Z:%d)"),
                                   b.target_world.x, b.target_world.y, b.target_world.z);
                ImGui::TextDisabled("%s", uiText(en, "点击跳转到对端 Z 层", "Click to jump to linked Z-level"));
                ImGui::EndTooltip();
            }
            const ImVec2 bmin = ImGui::GetItemRectMin();
            const ImVec2 bmax = ImGui::GetItemRectMax();
            if (bmax.x > bmin.x && bmax.y > bmin.y) {
                out_interactive_rects.push_back(OverlayHitRect{bmin.x, bmin.y, bmax.x, bmax.y});
            }
        }
        ImGui::End();
    }

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(4);
}

void M5SpatialOverlay::renderHoverCard(const ImVec2& display_size,
                                       const ImVec2& canvas_min,
                                       const ImVec2& canvas_max,
                                       float scale,
                                       const FortressSnapshot& snapshot,
                                       const ModConfig& config,
                                       const I18nManager& i18n,
                                       const ThemePalette& palette,
                                       const std::vector<OverlayHitRect>& blocked_hud_rects,
                                       const std::vector<OverlayHitRect>& own_interactive_rects) const {
    if (snapshot.overlay == nullptr) {
        return;
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (!std::isfinite(mouse.x) || !std::isfinite(mouse.y)) {
        return;
    }
    if (mouse.x < canvas_min.x || mouse.x > canvas_max.x ||
        mouse.y < canvas_min.y || mouse.y > canvas_max.y) {
        return;
    }
    if (pointHitsAny(blocked_hud_rects, mouse.x, mouse.y) ||
        pointHitsAny(own_interactive_rects, mouse.x, mouse.y)) {
        return;
    }

    const WorldCoord hovered = logicalToWorldSafe(snapshot.viewport, mouse.x, mouse.y);
    if (!hovered.valid()) {
        return;
    }

    const OverlaySnapshot& ov = *snapshot.overlay;
    const StockpileOverlayItem* hit_sp = nullptr;
    if (show_stockpiles_) {
        for (const auto& sp : ov.stockpiles) {
            if (sp.z == hovered.z && spansContainXY(sp.spans, hovered.x, hovered.y)) {
                hit_sp = &sp;
                break;
            }
        }
    }

    const CivzoneOverlayItem* hit_zone = nullptr;
    if (show_zones_) {
        for (const auto& z : ov.zones) {
            if (z.z == hovered.z && spansContainXY(z.spans, hovered.x, hovered.y)) {
                hit_zone = &z;
                break;
            }
        }
    }

    if (hit_sp == nullptr && hit_zone == nullptr) {
        return;
    }

    struct HoverLine {
        std::string text;
        ImU32 color;
    };
    std::vector<HoverLine> lines;
    lines.reserve(14);

    const bool en = i18n.isEnglishUi();
    const GlossaryMode eff_mode = i18n.effectiveGlossaryMode(config.glossary_mode);

    if (hit_sp != nullptr) {
        const std::string cat_tr = svToStr(
            i18n.translateTerm(hit_sp->primary_category_key.empty()
                                   ? std::string_view("mixed")
                                   : std::string_view(hit_sp->primary_category_key),
                               eff_mode));
        const int32_t denom = std::max<int32_t>(1, hit_sp->total_tiles);
        const int occ_pct = static_cast<int>(std::round(
            100.0f * std::clamp(static_cast<float>(hit_sp->occupied_tiles) / static_cast<float>(denom), 0.0f, 1.0f)));

        char buf[256];
        std::snprintf(buf, sizeof(buf), uiText(en, "储藏区: %s (#%d)", "Stockpile: %s (#%d)"),
                      hit_sp->display_name.empty() ? uiText(en, "未命名储藏区", "Unnamed Stockpile") : hit_sp->display_name.c_str(),
                      hit_sp->stockpile_number);
        lines.push_back({buf, palette.col_accent_primary});

        std::snprintf(buf, sizeof(buf),
                      uiText(en, "主类别: %s  |  占用: %d/%d 格 (%d%%)", "Category: %s  |  Used: %d/%d tiles (%d%%)"),
                      cat_tr.c_str(), hit_sp->occupied_tiles, hit_sp->total_tiles, occ_pct);
        lines.push_back({buf, palette.col_text_primary});

        std::snprintf(buf, sizeof(buf),
                      uiText(en,
                             "容器配额: 木桶 %d/%d · 储物箱 %d/%d · 独轮车 %d/%d",
                             "Containers: Barrels %d/%d · Bins %d/%d · Wheelbarrows %d/%d"),
                      hit_sp->barrel_count, hit_sp->max_barrels,
                      hit_sp->bin_count, hit_sp->max_bins,
                      hit_sp->wheelbarrow_count, hit_sp->max_wheelbarrows);
        lines.push_back({buf, palette.col_text_secondary});

        if (hit_sp->isolated_links_only_warning) {
            lines.push_back({uiText(en,
                                    "输入模式: 仅接受连线 — 断链告警: 无上游输入源",
                                    "Input: Links Only — Warning: No incoming supply links"),
                             palette.col_crisis});
        } else if (hit_sp->use_links_only) {
            lines.push_back({uiText(en,
                                    "输入模式: 仅接受连线 (use_links_only)",
                                    "Input: Take from links only"),
                             palette.col_warning});
        } else {
            lines.push_back({uiText(en,
                                    "输入模式: 自由接收全要塞搬运",
                                    "Input: Take from anywhere"),
                             palette.col_healthy});
        }
    }

    if (hit_zone != nullptr) {
        const std::string_view key = !hit_zone->location_type_key.empty()
            ? std::string_view(hit_zone->location_type_key)
            : std::string_view(hit_zone->zone_type_key);
        const std::string type_tr = svToStr(i18n.translateTerm(key, eff_mode));

        char buf[256];
        std::snprintf(buf, sizeof(buf), uiText(en, "区域: %s (%s)%s", "Zone: %s (%s)%s"),
                      hit_zone->display_name.empty() ? type_tr.c_str() : hit_zone->display_name.c_str(),
                      type_tr.c_str(),
                      hit_zone->active ? "" : uiText(en, " [已停用]", " [Paused]"));
        lines.push_back({buf, palette.col_accent_primary});

        if (!hit_zone->owner_name.empty()) {
            std::snprintf(buf, sizeof(buf), uiText(en, "房间归属: %s", "Owner: %s"), hit_zone->owner_name.c_str());
            lines.push_back({buf, palette.col_text_primary});
        }
        if (hit_zone->assigned_unit_count > 0 || hit_zone->room_furniture_count > 0) {
            std::snprintf(buf, sizeof(buf),
                          uiText(en,
                                 "指派单位: %d  |  已完工家具: %d  |  面积: %d 格",
                                 "Assigned: %d  |  Furniture: %d  |  Area: %d tiles"),
                          hit_zone->assigned_unit_count,
                          hit_zone->room_furniture_count,
                          hit_zone->total_tiles);
            lines.push_back({buf, palette.col_text_secondary});
        }
        if (hit_zone->is_hospital) {
            const auto& h = hit_zone->hospital;
            std::snprintf(buf, sizeof(buf),
                          uiText(en,
                                 "医疗设施: 床 %d · 手术台 %d · 牵引床 %d · 医疗箱 %d",
                                 "Hospital Furniture: Beds %d · Tables %d · Traction %d · Chests %d"),
                          h.beds, h.tables, h.traction_benches, h.containers);
            lines.push_back({buf, palette.col_info});

            const auto supplies = collectHospitalSupplies(h, en);
            for (const auto& spec : supplies) {
                const auto& s = *spec.item;
                const bool met = isHospitalSupplyMet(s);
                const std::string cur_s = formatScaledQty(s.current, s.unit_scale);
                const std::string des_s = formatScaledQty(s.desired, s.unit_scale);
                if (spec.unit != nullptr && spec.unit[0] != '\0') {
                    std::snprintf(buf, sizeof(buf), "  %s: %s / %s %s%s",
                                  spec.label,
                                  cur_s.c_str(),
                                  des_s.c_str(),
                                  spec.unit,
                                  met ? uiText(en, " [达标]", " [OK]") : uiText(en, " [缺口]", " [Short]"));
                } else {
                    std::snprintf(buf, sizeof(buf), "  %s: %s / %s%s",
                                  spec.label,
                                  cur_s.c_str(),
                                  des_s.c_str(),
                                  met ? uiText(en, " [达标]", " [OK]") : uiText(en, " [缺口]", " [Short]"));
                }
                const ImU32 col = (s.desired <= 0 && s.current <= 0)
                    ? palette.col_text_secondary
                    : (met ? palette.col_healthy : (s.current <= 0 ? palette.col_crisis : palette.col_warning));
                lines.push_back({buf, col});
            }
        }
    }

    const float pad_x = 9.0f * scale;
    const float pad_y = 6.0f * scale;
    const float gap_y = 2.5f * scale;
    const float line_h = ImGui::GetTextLineHeight();
    float max_w = 0.0f;
    for (const auto& ln : lines) {
        max_w = std::max(max_w, ImGui::CalcTextSize(ln.text.c_str()).x);
    }
    const float card_w = max_w + pad_x * 2.0f;
    const float card_h = pad_y * 2.0f + static_cast<float>(lines.size()) * line_h +
                         static_cast<float>(lines.size() > 0 ? lines.size() - 1 : 0) * gap_y;

    ImVec2 desired(mouse.x + 16.0f * scale, mouse.y + 16.0f * scale);
    if (desired.x + card_w + 6.0f * scale > canvas_max.x) {
        desired.x = mouse.x - card_w - 14.0f * scale;
    }
    if (desired.y + card_h + 6.0f * scale > canvas_max.y) {
        desired.y = mouse.y - card_h - 14.0f * scale;
    }
    const ImVec2 origin = clampCardOrigin(desired, ImVec2(card_w, card_h), canvas_min, canvas_max, 6.0f * scale);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display_size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::Begin("##ModernUiSpatialHover", nullptr, kCanvasNoInputFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(canvas_min, canvas_max, true);

        const ImVec2 p1(origin.x + card_w, origin.y + card_h);
        dl->AddRectFilled(origin, p1, withAlpha(palette.surface_container_low, 0.98f), palette.radius_island);
        drawCarvedPanelDecor(dl, origin, p1, palette, scale, false);

        float y = origin.y + pad_y;
        for (const auto& ln : lines) {
            dl->AddText(ImVec2(origin.x + pad_x, y), ln.color, ln.text.c_str());
            y += line_h + gap_y;
        }

        dl->PopClipRect();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void M5SpatialOverlay::renderControlsAndHover(const ImVec2& display_size,
                                              float top_bar_h,
                                              float scale,
                                              bool suspended_by_modal,
                                              const FortressSnapshot& snapshot,
                                              const ModConfig& config,
                                              const I18nManager& i18n,
                                              const ThemePalette& palette,
                                              const std::vector<OverlayHitRect>& blocked_hud_rects,
                                              std::vector<OverlayHitRect>& out_interactive_rects,
                                              std::vector<UiCommand>& out_commands,
                                              float bottom_reserve) {
    if (!canRender(suspended_by_modal, snapshot, config)) {
        return;
    }

    const float resolved_bottom = (bottom_reserve >= 0.0f)
        ? bottom_reserve
        : (snapshot.ui_takeover_active ? (config.hud_visible ? 42.0f * scale : 0.0f) : 62.0f * scale);
    const float safe_bottom = std::max(top_bar_h, display_size.y - resolved_bottom);
    const ImVec2 canvas_min(0.0f, top_bar_h);
    const ImVec2 canvas_max(display_size.x, safe_bottom);
    if (canvas_max.x <= canvas_min.x + 1.0f || canvas_max.y <= canvas_min.y + 1.0f) {
        return;
    }

    const ScopedM5En en_guard(i18n.isEnglishUi());

    renderFloatingToolbar(display_size, top_bar_h, resolved_bottom, scale, snapshot, palette, out_interactive_rects, out_commands);
    if (!open_) {
        // 本帧点击「关闭」按钮后立即停止生成跨 Z 徽章与悬停卡片
        return;
    }

    renderCrossZBadges(canvas_min, canvas_max, scale, snapshot, palette, blocked_hud_rects, out_interactive_rects, out_commands);
    renderHoverCard(display_size, canvas_min, canvas_max, scale, snapshot, config, i18n, palette, blocked_hud_rects, out_interactive_rects);
}

} // namespace modern_ui
