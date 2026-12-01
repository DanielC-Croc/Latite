#pragma once
#include "client/feature/module/Module.h"

namespace SDK {
    class MinecraftUIRenderContext;
}

// Parked (NOT WORKING). Replaces the block fire flipbooks with the low fire
// pack's height subpacks: the Fire height setting picks one of the pack's 16
// subpacks (0 = no flames, 15 = full vanilla height) and the texture group's
// fire_0/fire_1 entries are swapped to the chosen strips while enabled, with
// the game's own textures put back on disable. The swap never changed the
// first-person overlay in game, so the module is filed under NOT WORKING and
// registers no listeners until it gets a mechanism the overlay actually reads.
class LowFire : public Module {
public:
    LowFire();
    ~LowFire() override = default;

    // Parked: never let a saved enabled flag arm a hook that does nothing.
    bool shouldPersistEnabled() override { return false; }

    void onEnable() override;
    void onDisable() override;

private:
    void onRenderLayer(Event& ev);
    [[nodiscard]] int selectedHeight() const;

    // 0..15, matching the low fire pack's subpacks.
    ValueType height = FloatValue(6.f);

    bool applied = false;
    int appliedHeight = -1;
    int verifyFrames = 0;
    int cooldown = 0;
};
