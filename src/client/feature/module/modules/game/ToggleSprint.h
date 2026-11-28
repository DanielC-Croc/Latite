#pragma once
#include "client/feature/module/Module.h"

// Press the game's sprint key once to keep sprinting, press it again to stop.
// Reading the game's own move input means any sprint binding works.
class ToggleSprint : public Module {
public:
    ToggleSprint();

    void onDisable() override;
    bool handlesOwnKeybind() override { return true; }

private:
    void onAfterMove(Event& ev);

    bool toggled = false;
    bool lastSprintKey = false;
};
