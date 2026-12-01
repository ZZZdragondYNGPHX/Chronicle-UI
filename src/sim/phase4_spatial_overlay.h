#pragma once

#include "modern_ui/contracts.h"

namespace modern_ui {
// Call only while the simulation thread owns core execution; publishes values only.
std::shared_ptr<const OverlaySnapshot> collectSpatialOverlay(uint64_t generation);
}
