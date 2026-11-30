#include "pch.h"
#include "DurabilityWarning.h"

#include <cmath>
#include <format>
#include <string>

#include "client/Latite.h"
#include "client/misc/ClientMessageQueue.h"
#include "client/event/events/TickEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/entity/component/ActorEquipmentComponent.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"

namespace {
    constexpr int armorSlots = 4;

    // Item::id is the id without the namespace on most versions, but strip one
    // if it is there, then turn "diamond_pickaxe" into "Diamond Pickaxe".
    std::string prettyItemName(SDK::ItemStack* stack) {
        if (!stack || !stack->item || IsBadReadPtr(stack->item, sizeof(void*))) return "item";
        SDK::Item* item = *stack->item;
        if (!item || IsBadReadPtr(item, sizeof(SDK::Item))) return "item";

        std::string id = item->id.getString();
        if (id.empty()) return "item";
        if (const auto colon = id.find(':'); colon != std::string::npos) id.erase(0, colon + 1);

        bool startOfWord = true;
        for (char& c : id) {
            if (c == '_') {
                c = ' ';
                startOfWord = true;
            } else if (startOfWord && c >= 'a' && c <= 'z') {
                c = static_cast<char>(c - 'a' + 'A');
                startOfWord = false;
            } else {
                startOfWord = false;
            }
        }
        return id;
    }
}

DurabilityWarning::DurabilityWarning()
    : Module("durabilitywarning", L"Durability Warning",
             L"Warns in chat when worn armour or the held item loses durability.", Module::GAME) {
    // No call-when-inactive flag: the module only runs while it is enabled.
    listen<TickEvent>(static_cast<EventListenerFunc>(&DurabilityWarning::onTick));

    addSliderSetting("threshold", L"Threshold",
                      L"Only warn once an item's remaining durability is at or below this percentage.",
                      threshold, FloatValue(1.f), FloatValue(100.f), FloatValue(1.f));
}

void DurabilityWarning::reset() {
    armor = {};
    held = {};
}

void DurabilityWarning::onEnable() {
    // Start from a fresh baseline, so gear that is already damaged does not
    // warn the moment the module is turned on.
    reset();
}

void DurabilityWarning::onDisable() {
    reset();
}

bool DurabilityWarning::dropped(Tracked& tracked, SDK::ItemStack* stack, int& percent, int& remaining) {
    if (!stack || stack->itemCount == 0 || !stack->item) {
        tracked = {};
        return false;
    }

    SDK::Item* item = *stack->item;
    if (!item || IsBadReadPtr(item, sizeof(SDK::Item))) {
        tracked = {};
        return false;
    }

    const int maxDamage = item->getMaxDamage();
    if (maxDamage <= 0) {
        tracked = {};
        return false;
    }

    const std::string id = item->id.getString();
    const int damage = stack->getDamageValue();

    // First sight of this item, a different item, or a different max damage:
    // remember the current damage and stay quiet.
    if (!tracked.known || tracked.id != id || tracked.maxDamage != maxDamage) {
        tracked = Tracked { true, id, maxDamage, damage };
        return false;
    }

    const int previous = tracked.damage;
    tracked.damage = damage;

    if (damage <= previous) return false;

    remaining = maxDamage - damage;
    percent = static_cast<int>(100.f * static_cast<float>(remaining) / static_cast<float>(maxDamage));
    return true;
}

void DurabilityWarning::onTick(Event& evGeneric) {
    auto& ev = reinterpret_cast<TickEvent&>(evGeneric);
    if (!ev.getLevel()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    if (!player || !player->supplies) return;

    auto* equipment = player->tryGetComponent<SDK::ActorEquipmentComponent>();
    SDK::Inventory* armorContainer = equipment ? equipment->armorContainer : nullptr;

    const int warnAt = static_cast<int>(std::lround(std::get<FloatValue>(threshold).value));

    for (int slot = 0; slot < armorSlots; ++slot) {
        SDK::ItemStack* stack = armorContainer ? armorContainer->getItem(slot) : nullptr;
        int percent = 0, remaining = 0;
        if (!dropped(armor[slot], stack, percent, remaining)) continue;
        if (percent > warnAt) continue;

        Latite::getClientMessageQueue().push(std::format("[Durability] {} at {}% ({} uses left)",
                                                         prettyItemName(stack), percent, remaining));
    }

    SDK::Inventory* inventory = player->supplies->inventory;
    if (!inventory) {
        held = {};
        return;
    }

    SDK::ItemStack* stack = inventory->getItem(player->supplies->selectedSlot);
    int percent = 0, remaining = 0;
    if (dropped(held, stack, percent, remaining) && percent <= warnAt) {
        Latite::getClientMessageQueue().push(std::format("[Durability] {} at {}% ({} uses left)",
                                                         prettyItemName(stack), percent, remaining));
    }
}
