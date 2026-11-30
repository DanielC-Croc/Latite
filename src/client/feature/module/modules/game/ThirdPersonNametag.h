#pragma once
#include "client/feature/module/Module.h"
#include <cstddef>

// Shows the local player's own nametag in third person. The game skips drawing
// it through a short conditional jump; while this module is on, that jump is
// replaced with two NOPs and restored exactly when the module is turned off.
class ThirdPersonNametag final : public Module {
public:
    ThirdPersonNametag();
    ~ThirdPersonNametag() override;

    void onEnable() override;
    void onDisable() override;

private:
    static constexpr size_t patchSize = 2;

    unsigned char* patchAddress = nullptr;
    char originalBytes[patchSize] = {};
    bool patched = false;
};
