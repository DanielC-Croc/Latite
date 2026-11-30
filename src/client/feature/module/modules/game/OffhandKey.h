#pragma once
#include "client/feature/module/Module.h"
#include "mc/common/network/packet/ContainerOpenPacket.h"
#include <chrono>
#include <cstdint>

// Swaps the selected hotbar stack with the offhand stack, like Java's F key.
// Bedrock only accepts item stack requests while a container screen is open
// on the server, so the module briefly opens and closes the player inventory
// server-side and cancels the server's ContainerOpen before it can show a UI.
class OffhandKey : public Module {
public:
    OffhandKey();

    bool handlesOwnKeybind() override { return true; }

    void onEnable() override;
    void onDisable() override;

private:
    void onKeyUpdate(Event& ev);
    void onPacketReceive(Event& ev);
    void onTick(Event& ev);

    bool beginSwap();
    bool sendPendingSwap();
    bool sendClose(SDK::ContainerID containerId);

    bool keyHeld = false;
    bool pending = false;
    bool awaitingClose = false;
    std::chrono::steady_clock::time_point pendingSince {};
    std::chrono::steady_clock::time_point closeAt {};

    bool hasHotbar = false;
    bool hasOffhand = false;
    int hotbarCount = 0;
    int hotbarNetId = 0;
    int offhandCount = 0;
    int offhandNetId = 0;
    uint8_t hotbarSlot = 0;
};
