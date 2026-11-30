#include "pch.h"
#include "ArrowCycler.h"

#include <string>
#include <utility>
#include <vector>

#include "ItemMove.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"

namespace {
    constexpr int inventorySlots = 36;
    // The captured packets only cover the main inventory (slots 9-35). The
    // hotbar's container id has not been captured yet, so it is left alone.
    constexpr int firstSlot = 9;

    std::string lower(std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        return text;
    }

    SDK::Item* itemOf(SDK::ItemStackBase* stack) {
        if (!stack || IsBadReadPtr(stack, sizeof(SDK::ItemStackBase))) return nullptr;
        if (!stack->item || IsBadReadPtr(stack->item, sizeof(void*))) return nullptr;
        return *stack->item;
    }

    std::string itemId(SDK::ItemStackBase* stack) {
        if (!stack || stack->itemCount == 0) return {};
        SDK::Item* item = itemOf(stack);
        if (!item || IsBadReadPtr(item, sizeof(SDK::Item))) return {};
        return lower(item->id.getString());
    }

    bool isArrow(SDK::ItemStackBase* stack) {
        const std::string id = itemId(stack);
        return !id.empty() && id.find("arrow") != std::string::npos;
    }
}

ArrowCycler::ArrowCycler()
    : Module("arrowcycler", L"Arrow Cycler", L"Cycles the arrow stacks in your inventory.",
             Module::DEVELOPMENT, 'V') {
    listen<KeyUpdateEvent>((EventListenerFunc)&ArrowCycler::onKeyUpdate);
    markNotWorking();
}

void ArrowCycler::onEnable() {
    keyHeld = false;
}

void ArrowCycler::onDisable() {
    keyHeld = false;
}

void ArrowCycler::onKeyUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    const int bind = getKeybind().value;

    if (bind == 0 || ev.getKey() != bind) return;

    if (!ev.isDown()) {
        keyHeld = false;
        return;
    }
    if (keyHeld) return;

    keyHeld = true;
    cycle();
}

void ArrowCycler::cycle() {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    if (!player || !player->supplies) return;

    SDK::Inventory* inventory = player->supplies->inventory;
    if (!inventory) return;

    // The slots holding arrows, in order, and what is in each one.
    std::vector<int> positions;
    std::vector<ItemMove::StackInfo> occupants;
    for (int slot = firstSlot; slot < inventorySlots; ++slot) {
        SDK::ItemStack* stack = inventory->getItem(slot);
        if (!isArrow(stack)) continue;

        ItemMove::StackInfo info;
        if (!ItemMove::readStack(stack, info)) return;
        positions.push_back(slot);
        occupants.push_back(info);
    }

    if (positions.size() < 2) return;

    // Plain press: one swap request per swap. Shift + press: the three-request
    // click sequence (take, swap, place). Both are experiments while we find
    // out which one the server accepts.
    const bool viaCursor = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    // A left rotation built from adjacent swaps: the first stack ends up in
    // the last arrow slot and every other stack moves one slot earlier. The
    // local inventory is not changed by our packets, so the occupants are
    // tracked here instead of being read back.
    std::string error;
    for (std::size_t i = 0; i + 1 < positions.size(); ++i) {
        if (!ItemMove::swapSlots(positions[i], occupants[i], positions[i + 1], occupants[i + 1], viaCursor, error)) {
            return;
        }
        std::swap(occupants[i], occupants[i + 1]);
    }
}

// Kept for the existing declaration in ArrowCycler.h: swaps two arrow stacks.
bool ArrowCycler::swapStacks(SDK::Inventory* inventory, int first, int second) {
    if (!inventory) return false;

    ItemMove::StackInfo a, b;
    if (!ItemMove::readStack(inventory->getItem(first), a) || !ItemMove::readStack(inventory->getItem(second), b)) {
        return false;
    }

    std::string error;
    return ItemMove::swapSlots(first, a, second, b, false, error);
}
