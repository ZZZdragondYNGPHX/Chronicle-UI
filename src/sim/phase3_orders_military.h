#pragma once
#include "modern_ui/contracts.h"
#include <memory>
#include <utility>
namespace DFHack { class color_ostream; }
namespace modern_ui {
// Simulation-thread only: no DF pointers escape these snapshots.
std::pair<std::shared_ptr<const WorkOrdersSnapshot>, std::shared_ptr<const MilitarySnapshot>>
collectOrdersAndMilitary(uint64_t orders_generation, uint64_t military_generation);
// Reset transient equipment reservations when leaving a loaded fortress.
void clearPhase3EquipmentReservations();
bool executePhase3Command(const UiCommand& command, DFHack::color_ostream& out);
}
