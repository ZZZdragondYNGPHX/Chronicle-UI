#pragma once
#include "modern_ui/contracts.h"
#include <algorithm>
#include <cstdint>
namespace modern_ui {
class ViewportProjector {
public:
    static bool worldToLogical(const ViewportState& viewport, WorldCoord world, float& x, float& y) noexcept;
    static WorldCoord logicalToWorld(const ViewportState& viewport, float x, float y) noexcept;

    // 严格对齐 renderer_2d.hpp:1438-1441 的整数像素格投影，裁剪到当前可见地图视口范围
    static inline bool tileSpanToLogicalRect(const ViewportState& v,
                                             int32_t z,
                                             int32_t y,
                                             int32_t x1,
                                             int32_t x2,
                                             float& min_x,
                                             float& min_y,
                                             float& max_x,
                                             float& max_y) noexcept {
        if (z != v.window_z || v.viewport_zoom_factor <= 0 || v.map_dim_x <= 0 || v.map_dim_y <= 0 || x2 < x1) {
            return false;
        }
        const int64_t dy = static_cast<int64_t>(y) - v.window_y;
        if (dy < 0 || dy >= v.map_dim_y) {
            return false;
        }
        const int64_t raw_dx1 = static_cast<int64_t>(x1) - v.window_x;
        const int64_t raw_dx2 = static_cast<int64_t>(x2) - v.window_x;
        if (raw_dx2 < 0 || raw_dx1 >= v.map_dim_x) {
            return false;
        }
        const int64_t dx1 = std::max<int64_t>(0, raw_dx1);
        const int64_t dx2 = std::min<int64_t>(static_cast<int64_t>(v.map_dim_x) - 1, raw_dx2);
        const int64_t zoom = v.viewport_zoom_factor;
        const int64_t tile_px = (zoom * 32) / 128;
        if (tile_px <= 0) {
            return false;
        }
        const int64_t px0 = (zoom * 32 * dx1) / 128 + v.origin_x;
        const int64_t px1 = (dx2 > dx1)
            ? ((zoom * 32 * (dx2 + 1)) / 128 + v.origin_x)
            : (px0 + tile_px);
        const int64_t py0 = (zoom * 32 * dy) / 128 + v.origin_y;
        min_x = static_cast<float>(px0);
        max_x = static_cast<float>(std::max<int64_t>(px0 + tile_px, px1));
        min_y = static_cast<float>(py0);
        max_y = static_cast<float>(py0 + tile_px);
        return true;
    }

    // 投影任意 (world_x, world_y) 格中心到逻辑像素空间（不限 Z 层与屏幕边界，供跨屏/跨 Z 流向连线使用）
    static inline bool worldXYToLogicalCenter(const ViewportState& v,
                                              int32_t world_x,
                                              int32_t world_y,
                                              float& x,
                                              float& y,
                                              bool* out_in_bounds = nullptr) noexcept {
        if (v.viewport_zoom_factor <= 0 || v.map_dim_x <= 0 || v.map_dim_y <= 0) {
            if (out_in_bounds != nullptr) {
                *out_in_bounds = false;
            }
            return false;
        }
        const int64_t dx = static_cast<int64_t>(world_x) - v.window_x;
        const int64_t dy = static_cast<int64_t>(world_y) - v.window_y;
        const int64_t zoom = v.viewport_zoom_factor;
        const int64_t tile_px = (zoom * 32) / 128;
        if (tile_px <= 0) {
            if (out_in_bounds != nullptr) {
                *out_in_bounds = false;
            }
            return false;
        }
        if (out_in_bounds != nullptr) {
            *out_in_bounds = (dx >= 0 && dy >= 0 && dx < v.map_dim_x && dy < v.map_dim_y);
        }
        x = static_cast<float>((zoom * 32 * dx) / 128 + v.origin_x) + 0.5f * static_cast<float>(tile_px);
        y = static_cast<float>((zoom * 32 * dy) / 128 + v.origin_y) + 0.5f * static_cast<float>(tile_px);
        return true;
    }
};
}
