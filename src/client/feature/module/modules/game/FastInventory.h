#pragma once
#include "client/feature/module/Module.h"
#include "mc/common/network/packet/ContainerOpenPacket.h"
#include <chrono>

// Opens the inventory on the same frame E is pressed instead of waiting for
// the server's ContainerOpen round trip. The interact still goes to the
// server, so container transactions stay valid; the server's matching open is
// swallowed. Bedrock's Screen Animations setting is turned off while the
// module is enabled to remove the slide/fade, and restored on disable.
class FastInventory : public Module {
public:
    FastInventory();

    // Parked: never let a saved enabled flag keep a broken inventory hook armed.
    bool shouldPersistEnabled() override { return false; }

    void onEnable() override;
    void onDisable() override;

private:
    void onSendPacket(Event& ev);
    void onPacketReceive(Event& ev);
    void ensureScreenAnimationsDisabled();
    void sendClose(SDK::ContainerID containerId);

    bool screenAnimationsCaptured = false;
    bool originalScreenAnimations = true;
    bool locallyOpened = false;
    bool awaitingServerOpen = false;
    std::chrono::steady_clock::time_point serverOpenRequestedAt {};
};
