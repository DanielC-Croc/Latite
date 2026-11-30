#pragma once
#include "client/feature/module/Module.h"

namespace SDK {
    class Inventory;
}

// Cycles the arrow stacks of the player inventory so the crossbow loads the
// next arrow type: each stack moves one arrow slot forward and the last one
// wraps around to the first.
class ArrowCycler : public Module {
public:
    ArrowCycler();

    // The module key cycles arrows instead of toggling the module.
    bool handlesOwnKeybind() override { return true; }

    void onEnable() override;
    void onDisable() override;

private:
    void onKeyUpdate(Event& ev);
    void cycle();

    // Swaps the two arrow stacks through an empty inventory slot, so no stack
    // copy is ever held outside the inventory.
    bool swapStacks(SDK::Inventory* inventory, int first, int second);

    bool keyHeld = false;
};
