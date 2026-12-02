#pragma once
#include "EspOverride.h"
#include "client/feature/module/Module.h"

// Draws a small health bar above each entity's head in the world, optionally
// limited to players. The fill runs from red at low health through yellow to
// green at full health, and bars are skipped for actors hidden behind blocks,
// spectators and invisible entities.
class HealthIndicator : public Module {
public:
    HealthIndicator();

    // ESP drives this module while it is on: bars ignore the invisibility and
    // range filters, and playersOnly replaces this module's own Only players
    // setting. A default-constructed override leaves every setting alone.
    void setEspOverride(EspOverride const& value);

private:
    void onRenderOverlay(Event& ev);
    void onLeaveGame(Event& ev);
    void onTick(Event& ev);

    EspOverride esp;

    // Set by Level::startLeaveGame and cleared by the next level tick, so a
    // teardown frame cannot walk an actor list that is already gone.
    bool worldGone = false;

    ValueType range = FloatValue(48.f);
    ValueType onlyPlayers = BoolValue(false);
    ValueType width = FloatValue(48.f);
    ValueType height = FloatValue(4.f);
    ValueType opacity = FloatValue(0.75f);
};
