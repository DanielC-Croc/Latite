#pragma once
#include "EspOverride.h"
#include "client/feature/module/Module.h"

// Draws the collision boxes of entities in the world, optionally with a line
// across their eye level and a line showing where they are looking.
class Hitboxes : public Module {
public:
    Hitboxes();

    // ESP drives this module while it is on: throughWalls draws the boxes over
    // the world, showInvisible keeps boxes on invisible actors and playersOnly
    // replaces this module's own Only players setting. A default-constructed
    // override leaves every setting alone.
    void setEspOverride(EspOverride const& value);

private:
    void onRenderLevel(Event& ev);
    void onLeaveGame(Event& ev);
    void onTick(Event& ev);

    EspOverride esp;

    // Set by Level::startLeaveGame and cleared by the next level tick: while it
    // is set the world is mid-teardown, so the actor list and the local player
    // may already be freed and must not be touched.
    bool worldGone = false;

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
