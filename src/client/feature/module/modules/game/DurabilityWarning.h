#pragma once
#include "client/feature/module/Module.h"
#include <array>
#include <string>

namespace SDK {
    class ItemStack;
}

// Warns in chat whenever worn armour or the held tool loses durability.
class DurabilityWarning : public Module {
public:
    DurabilityWarning();

    void onTick(Event& ev);
    void onEnable() override;
    void onDisable() override;

private:
    // The last damage value seen for one slot, plus what item it was, so a
    // different item in the slot is treated as a fresh baseline instead of a
    // durability drop.
    struct Tracked {
        bool known = false;
        std::string id;
        int maxDamage = 0;
        int damage = 0;
    };

    // Returns true when the stack lost durability since the previous tick.
    bool dropped(Tracked& tracked, SDK::ItemStack* stack, int& percent, int& remaining);
    void reset();

    // 0-3 are the armour slots, held is the selected hotbar slot.
    // Warnings only start once the item is at or below this percentage.
    ValueType threshold = FloatValue(20.f);

    std::array<Tracked, 4> armor {};
    Tracked held {};
};
