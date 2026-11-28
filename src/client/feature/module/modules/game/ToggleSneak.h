#pragma once
#include "client/feature/module/Module.h"

// Press the game's crouch key once to stay crouched, press it again to stand
// up. The key is read from the game's own move input, so any crouch binding
// (CapsLock included) works.
class ToggleSneak : public Module {
public:
    ToggleSneak();

    void onDisable() override;
    bool handlesOwnKeybind() override { return true; }

private:
    void onAfterMove(Event& ev);

    bool toggled = false;
    bool lastSneakKey = false;
};
