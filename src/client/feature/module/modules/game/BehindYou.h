#pragma once
#include "client/feature/module/Module.h"

// Hold the module's Key to switch to the chosen perspective, defaulting to
// third person front so you can see what is behind you. Releasing the Key
// returns to the player's own perspective.
class BehindYou final : public Module {
public:
    BehindYou();

    // The Key is a hold, not a module toggle.
    bool handlesOwnKeybind() override { return true; }

    void onEnable() override;
    void onDisable() override;

private:
    void onKeyUpdate(Event& ev);
    void onPerspective(Event& ev);

    EnumData perspective;
    bool keyHeld = false;
};
