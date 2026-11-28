#pragma once
#include "../../HUDModule.h"
#include <chrono>

// Shows the distance from the local player's eyes to the hitbox of the last
// entity they hit, for a few seconds after the hit.
class ReachDisplay : public HUDModule {
public:
    ReachDisplay();

    void onEnable() override;
    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    void onAttack(Event& ev);

    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(true);
    ValueType includeMobs = BoolValue(false);
    ValueType alwaysShow = BoolValue(false);
    ValueType textOutput = TextValue(L"{reach} blocks");

    float lastReach = 0.f;
    bool hasHit = false;
    std::chrono::steady_clock::time_point lastHit {};
};
