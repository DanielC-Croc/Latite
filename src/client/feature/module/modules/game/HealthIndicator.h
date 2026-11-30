#pragma once
#include "client/feature/module/Module.h"

// Draws a small health bar above each entity's head in the world, optionally
// limited to players. The fill runs from red at low health through yellow to
// green at full health, and bars are skipped for actors hidden behind blocks,
// spectators and invisible entities.
class HealthIndicator : public Module {
public:
    HealthIndicator();

private:
    void onRenderOverlay(Event& ev);

    ValueType range = FloatValue(48.f);
    ValueType onlyPlayers = BoolValue(false);
    ValueType width = FloatValue(48.f);
    ValueType height = FloatValue(4.f);
    ValueType opacity = FloatValue(0.75f);
};
