#pragma once
#include "client/feature/module/Module.h"

// Draws the collision boxes of entities in the world, optionally with a line
// across their eye level and a line showing where they are looking.
class Hitboxes : public Module {
public:
    Hitboxes();

    // Vaulted: the hit indicator never lit reliably in game, so it is switched
    // off and its settings are no longer registered (they stay in the saved
    // config harmlessly). The implementation is kept for a later fix; see
    // "Vaulted Modules and Settings.txt". Reviving it means removing this flag
    // and re-adding the three settings in the constructor.
    static constexpr bool hitIndicatorVaulted = true;

private:
    void onRenderLevel(Event& ev);

    ValueType boxColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType onlyPlayers = BoolValue(false);
    ValueType hitIndicator = BoolValue(false);
    ValueType hitIndicatorColor = ColorValue(1.f, 0.f, 0.f, 1.f);
    ValueType hitDistance = FloatValue(3.f);
    ValueType showEyeLine = BoolValue(true);
    ValueType eyeLineColor = ColorValue(1.f, 0.25f, 0.25f, 1.f);
    ValueType showLookingAt = BoolValue(false);
    ValueType lookingAtColor = ColorValue(0.3f, 1.f, 0.3f, 1.f);
    ValueType items = BoolValue(false);
};
