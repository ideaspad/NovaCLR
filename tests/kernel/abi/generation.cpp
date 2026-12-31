#include "runtime/context_slot.h"

#include <cstdint>
#include <cstdio>

using novaclr::runtime::ContextSlot;
using novaclr::runtime::SlotStatus;

int main() {
    // Exercise the final usable generation without a public test switch.
    ContextSlot slot(ContextSlot::max_generation - 1);
    std::uint64_t owner = 0;
    std::uint64_t handle = 0;
    if (slot.create(owner, handle) != SlotStatus::Ok || owner != handle || !handle) {
        return 1;
    }
    std::uint64_t other = 0;
    std::uint64_t sentinel = 37;
    if (slot.create(other, sentinel) != SlotStatus::Busy || sentinel != 37 || other != 0 ||
        slot.close(other, handle) != SlotStatus::NotOwner ||
        slot.close(owner, handle) != SlotStatus::Ok || owner != 0) {
        return 2;
    }
    if (slot.create(owner, sentinel) != SlotStatus::Exhausted || sentinel != 37 || owner != 0 ||
        slot.close(owner, handle) != SlotStatus::Stale ||
        slot.create(other, sentinel) != SlotStatus::Exhausted || sentinel != 37 || other != 0) {
        return 3;
    }
    std::puts("R0 generation retirement OK");
    return 0;
}
