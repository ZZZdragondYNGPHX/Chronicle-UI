#include "viewport_projector.h"
#include <cmath>
namespace modern_ui {
bool ViewportProjector::worldToLogical(const ViewportState& v,WorldCoord p,float& x,float& y) noexcept {
    if(!p.valid()||p.z!=v.window_z||v.viewport_zoom_factor<=0||v.map_dim_x<=0||v.map_dim_y<=0) return false;
    const auto dx=static_cast<int64_t>(p.x)-v.window_x, dy=static_cast<int64_t>(p.y)-v.window_y;
    if(dx<0||dy<0||dx>=v.map_dim_x||dy>=v.map_dim_y) return false;
    return worldXYToLogicalCenter(v,p.x,p.y,x,y);
}
WorldCoord ViewportProjector::logicalToWorld(const ViewportState& v,float x,float y) noexcept {
    if(v.viewport_zoom_factor<=0||v.map_dim_x<=0||v.map_dim_y<=0||!std::isfinite(x)||!std::isfinite(y)) return {};
    const int64_t zoom=v.viewport_zoom_factor;
    if((zoom*32)/128<=0) return {};
    const auto unproject=[zoom](double rel_px,int32_t dim) noexcept -> int32_t {
        if(rel_px<0.0) return -1;
        const int64_t max_px=(zoom*32*static_cast<int64_t>(dim))/128;
        if(rel_px>=static_cast<double>(max_px)) return -1;
        int64_t idx=std::clamp<int64_t>(static_cast<int64_t>((rel_px*128.0)/static_cast<double>(zoom*32)),0,static_cast<int64_t>(dim)-1);
        while(idx>0&&rel_px<static_cast<double>((zoom*32*idx)/128)) --idx;
        while(idx+1<dim&&rel_px>=static_cast<double>((zoom*32*(idx+1))/128)) ++idx;
        return static_cast<int32_t>(idx);
    };
    const int32_t dx=unproject(static_cast<double>(x)-static_cast<double>(v.origin_x),v.map_dim_x);
    const int32_t dy=unproject(static_cast<double>(y)-static_cast<double>(v.origin_y),v.map_dim_y);
    if(dx<0||dy<0) return {};
    return {v.window_x+dx,v.window_y+dy,v.window_z};
}
}
