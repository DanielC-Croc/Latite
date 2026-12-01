#pragma once
#include "EspOverride.h"
#include "client/feature/module/Module.h"

// A deliberately unfair utility: it turns the regular Hitboxes and Health
// Indicator modules on and lets them read through walls and invisibility. It
// draws nothing itself, so the boxes and bars keep the look, colours and
// settings those two modules already have; turning ESP off puts both modules
// back the way they were.
class Esp : public Module {
public:
    Esp();

    void onEnable() override;
    void onDisable() override;

private:
    void onTick(Event& ev);
    void sync();

    ValueType throughWalls = BoolValue(true);
    ValueType seeInvisible = BoolValue(true);
    ValueType showHealth = BoolValue(true);
    ValueType playersOnly = BoolValue(true);

    // Only modules ESP turned on itself are turned off again.
    bool ownsHitboxes = false;
    bool ownsHealth = false;

    // Applied on the next tick so config loading cannot disable Hitboxes after
    // ESP enabled it.
    bool pendingSync = false;
};
