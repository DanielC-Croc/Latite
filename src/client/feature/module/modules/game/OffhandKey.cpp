#include "pch.h"
#include "OffhandKey.h"
#include "ItemMove.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "client/event/events/PacketReceiveEvent.h"
#include "client/event/events/TickEvent.h"
#include "client/memory/hook/hooks/PacketHooks.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/entity/component/ActorEquipmentComponent.h"
#include "mc/common/network/MinecraftPackets.h"
#include "mc/common/network/PacketSender.h"
#include "mc/common/network/packet/ContainerClosePacket.h"
#include "mc/common/network/packet/InteractPacket.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"

namespace {
    bool isInventoryContainer(SDK::ContainerID id) {
        return id == SDK::ContainerID::Inventory || id == SDK::ContainerID::None;
    }
}

OffhandKey::OffhandKey()
    : Module("offhandkey", L"Offhand Key", L"Swaps the selected hotbar item with your offhand.",
             Module::DEVELOPMENT, 'F') {
    // Parked: register no listeners at all. The swap path opens the inventory
    // through a silent Interact, cancels the server's ContainerOpen, sends a
    // Item Stack Request that the server never accepts, and then closes the
    // container again. That can leave the session's container state desynced,
    // so pressing F must not reach any of it while the module is marked NOT
    // WORKING. Re-add these listeners together with the rework (which has to
    // let the game's own container manager create the request).
    markNotWorking();
}

void OffhandKey::onEnable() {
    keyHeld = false;
    pending = false;
    awaitingClose = false;
}

void OffhandKey::onDisable() {
    // During eject the packet hooks and network system are already going away;
    // sending a close here can call into unmapped code. Drop the state instead.
    if (!Latite::get().isEjectQueued() && (pending || awaitingClose)) {
        sendClose(SDK::ContainerID::Inventory);
    }
    keyHeld = false;
    pending = false;
    awaitingClose = false;
}

void OffhandKey::onKeyUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    const int bind = getKeybind().value;

    // Do not swap while chat, an inventory or a client screen owns the keyboard.
    if (ev.inUI()) return;
    if (bind == 0 || ev.getKey() != bind) return;

    if (!ev.isDown()) {
        keyHeld = false;
        return;
    }
    if (keyHeld) return;

    keyHeld = true;
    beginSwap();
}

bool OffhandKey::beginSwap() {
    if (pending || awaitingClose) return false;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->packetSender) return false;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    if (!player || !player->supplies || !player->supplies->inventory) return false;

    auto* equipment = player->tryGetComponent<SDK::ActorEquipmentComponent>();
    if (!equipment || !equipment->handContainer) return false;

    const int selectedSlot = player->supplies->selectedSlot;
    if (selectedSlot < 0 || selectedSlot > 8) return false;

    SDK::ItemStack* hotbarStack = player->supplies->inventory->getItem(selectedSlot);
    SDK::ItemStack* offhandStack = equipment->handContainer->getItem(1);

    ItemMove::StackInfo hotbarInfo;
    ItemMove::StackInfo offhandInfo;
    hasHotbar = ItemMove::readStack(hotbarStack, hotbarInfo);
    hasOffhand = ItemMove::readStack(offhandStack, offhandInfo);
    if (!hasHotbar && !hasOffhand) return false;

    hotbarSlot = static_cast<uint8_t>(selectedSlot);
    hotbarCount = hotbarInfo.count;
    hotbarNetId = hotbarInfo.netId;
    offhandCount = offhandInfo.count;
    offhandNetId = offhandInfo.netId;

    auto packet = SDK::MinecraftPackets::createPacket(SDK::PacketID::INTERACT);
    if (!packet) return false;

    auto* interact = static_cast<SDK::InteractPacket*>(packet.get());
    interact->action = SDK::InteractPacket::Action::OpenInventory;

    pending = true;
    pendingSince = std::chrono::steady_clock::now();

    if (!PacketHooks::sendPacketSilently(client->packetSender, packet.get())) {
        pending = false;
        return false;
    }
    return true;
}

bool OffhandKey::sendPendingSwap() {
    const ItemMove::Slot hotbar { ItemMove::hotbarContainer, hotbarSlot,
                                  hasHotbar ? hotbarNetId : 0 };
    const ItemMove::Slot offhand { ItemMove::offhandContainer, 0, hasOffhand ? offhandNetId : 0 };
    const ItemMove::Slot cursor { ItemMove::cursorContainer, 0, 0 };

    std::string error;
    bool ok = false;

    if (hasHotbar && hasOffhand) {
        ok = ItemMove::sendRequest(ItemMove::ActionType::Swap, 0, hotbar, offhand, error);
    } else if (hasHotbar) {
        ok = ItemMove::sendRequest(ItemMove::ActionType::Take, hotbarCount, hotbar, cursor, error) &&
             ItemMove::sendRequest(ItemMove::ActionType::Place, hotbarCount,
                                   ItemMove::Slot { ItemMove::cursorContainer, 0, hotbarNetId },
                                   ItemMove::Slot { ItemMove::offhandContainer, 0, 0 }, error);
    } else {
        ok = ItemMove::sendRequest(ItemMove::ActionType::Take, offhandCount, offhand, cursor, error) &&
             ItemMove::sendRequest(ItemMove::ActionType::Place, offhandCount,
                                   ItemMove::Slot { ItemMove::cursorContainer, 0, offhandNetId },
                                   ItemMove::Slot { ItemMove::hotbarContainer, hotbarSlot, 0 }, error);
    }

    if (!ok) {
        Logger::Warn("Offhand swap failed: {}",
                     error.empty() ? std::string("the request was rejected") : error);
    }
    return ok;
}

bool OffhandKey::sendClose(SDK::ContainerID containerId) {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->packetSender) return false;

    auto packet = SDK::MinecraftPackets::createPacket(SDK::PacketID::CONTAINER_CLOSE);
    if (!packet) return false;

    auto* close = static_cast<SDK::ContainerClosePacket*>(packet.get());
    close->containerId = containerId;
    close->serverInitiatedClose = false;
    return PacketHooks::sendPacketSilently(client->packetSender, packet.get());
}

void OffhandKey::onPacketReceive(Event& evGeneric) {
    if (!pending && !awaitingClose) return;

    auto& ev = reinterpret_cast<PacketReceiveEvent&>(evGeneric);
    SDK::Packet* packet = ev.getPacket();
    if (!packet) return;

    const SDK::PacketID id = packet->getID();

    if (id == SDK::PacketID::CONTAINER_OPEN) {
        // Only the open we asked for may be swallowed. Once the swap has been
        // sent, a later open belongs to the player (E) and must not be touched.
        if (!pending) return;

        auto* open = static_cast<SDK::ContainerOpenPacket*>(packet);
        if (open->containerType != SDK::ContainerType::Inventory) return;

        // Keep the server's container context without letting the client show
        // the inventory screen for the one round trip the swap needs.
        ev.setCancelled();

        sendPendingSwap();
        pending = false;

        // Give the server a moment to process the request before the screen
        // context is closed. Closing in the same tick can cancel the queued
        // request on some server implementations.
        awaitingClose = true;
        closeAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
        return;
    }

    if (id == SDK::PacketID::CONTAINER_CLOSE) {
        auto* close = static_cast<SDK::ContainerClosePacket*>(packet);
        if (isInventoryContainer(close->containerId)) {
            pending = false;
            awaitingClose = false;
        }
    }
}

void OffhandKey::onTick(Event&) {
    if (Latite::get().isEjectQueued()) return;

    const auto now = std::chrono::steady_clock::now();

    if (pending && now - pendingSince > std::chrono::seconds(2)) {
        // The server never answered the open. Drop the phantom state.
        sendClose(SDK::ContainerID::Inventory);
        pending = false;
    }

    if (awaitingClose && now >= closeAt) {
        sendClose(SDK::ContainerID::Inventory);
        awaitingClose = false;
    }
}
