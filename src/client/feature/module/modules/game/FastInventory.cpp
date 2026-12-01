#include "pch.h"
#include "FastInventory.h"
#include "client/event/events/PacketReceiveEvent.h"
#include "client/event/events/SendPacketEvent.h"
#include "client/memory/hook/hooks/PacketHooks.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/game/Options.h"
#include "mc/common/network/MinecraftPackets.h"
#include "mc/common/network/PacketSender.h"
#include "mc/common/network/packet/ContainerClosePacket.h"
#include "mc/common/network/packet/ContainerOpenPacket.h"
#include "mc/common/network/packet/InteractPacket.h"

namespace {
    SDK::Options* currentOptions() {
        auto* client = SDK::ClientInstance::get();
        return client ? client->getOptions() : nullptr;
    }

    bool isInventoryContainer(SDK::ContainerID id) {
        return id == SDK::ContainerID::Inventory || id == SDK::ContainerID::None;
    }
}

FastInventory::FastInventory()
    : Module("fastinventory", L"Fast Inventory",
             L"Opens your inventory instantly instead of waiting for the server, with no slide animation. "
             L"While enabled, Bedrock's Screen Animations setting is turned off and restored on disable.",
             Module::DEVELOPMENT) {
    // Parked 2026-11-30: the fabricated local ContainerOpen can leave the
    // client with no usable inventory screen, because the server's real open
    // is cancelled and the local screen does not always attach. Do not
    // register listeners or touch Screen Animations until this goes through
    // the game's own container manager.
    markNotWorking();
}

void FastInventory::onEnable() {
    locallyOpened = false;
    awaitingServerOpen = false;
}

void FastInventory::onDisable() {
    if (screenAnimationsCaptured) {
        if (auto* options = currentOptions()) options->setScreenAnimations(originalScreenAnimations);
        screenAnimationsCaptured = false;
    }

    locallyOpened = false;
    awaitingServerOpen = false;
}

void FastInventory::ensureScreenAnimationsDisabled() {
    if (screenAnimationsCaptured) return;

    auto* options = currentOptions();
    if (!options) return;

    originalScreenAnimations = options->getScreenAnimations();
    if (options->setScreenAnimations(false)) screenAnimationsCaptured = true;
}

void FastInventory::onSendPacket(Event& evGeneric) {
    ensureScreenAnimationsDisabled();

    auto& ev = reinterpret_cast<SendPacketEvent&>(evGeneric);
    SDK::Packet* packet = ev.getPacket();
    if (!packet) return;

    const SDK::PacketID id = packet->getID();

    if (id == SDK::PacketID::INTERACT) {
        auto* interact = static_cast<SDK::InteractPacket*>(packet);
        if (interact->action != SDK::InteractPacket::Action::OpenInventory) return;

        // The interact itself is still sent, so the server knows the inventory
        // is open and accepts the item transactions that follow.
        if (PacketHooks::openInventoryLocally()) {
            locallyOpened = true;
            awaitingServerOpen = true;
            serverOpenRequestedAt = std::chrono::steady_clock::now();
        }
        return;
    }

    if (id == SDK::PacketID::CONTAINER_CLOSE) {
        auto* close = static_cast<SDK::ContainerClosePacket*>(packet);
        if (isInventoryContainer(close->containerId)) locallyOpened = false;
    }
}

void FastInventory::onPacketReceive(Event& evGeneric) {
    auto& ev = reinterpret_cast<PacketReceiveEvent&>(evGeneric);
    SDK::Packet* packet = ev.getPacket();
    if (!packet) return;

    const SDK::PacketID id = packet->getID();

    if (id == SDK::PacketID::CONTAINER_OPEN) {
        auto* open = static_cast<SDK::ContainerOpenPacket*>(packet);
        if (open->containerType != SDK::ContainerType::Inventory) return;

        const auto now = std::chrono::steady_clock::now();
        const bool isRecentReply =
            awaitingServerOpen && now - serverOpenRequestedAt < std::chrono::seconds(5);

        if (locallyOpened) {
            // The screen was already opened locally; the server's copy would
            // open it a second time, so drop it.
            awaitingServerOpen = false;
            ev.setCancelled();
        } else if (isRecentReply) {
            // The player closed the inventory before the server answered. Drop
            // the late open and tell the server to close the container so the
            // two sides stay in sync.
            awaitingServerOpen = false;
            ev.setCancelled();
            sendClose(open->containerId);
        }
        return;
    }

    if (id == SDK::PacketID::CONTAINER_CLOSE) {
        auto* close = static_cast<SDK::ContainerClosePacket*>(packet);
        if (isInventoryContainer(close->containerId)) {
            locallyOpened = false;
            awaitingServerOpen = false;
        }
        return;
    }

    if (id == SDK::PacketID::CHANGE_DIMENSION) {
        locallyOpened = false;
        awaitingServerOpen = false;
    }
}

void FastInventory::sendClose(SDK::ContainerID containerId) {
    auto* client = SDK::ClientInstance::get();
    if (!client || !client->packetSender) return;

    auto packet = SDK::MinecraftPackets::createPacket(SDK::PacketID::CONTAINER_CLOSE);
    if (!packet) return;

    auto* close = static_cast<SDK::ContainerClosePacket*>(packet.get());
    close->containerId = containerId;
    close->serverInitiatedClose = false;
    client->packetSender->sendToServer(packet.get());
}
