#pragma once
#include "client/feature/module/Module.h"

// The module toggle arms Freelook; holding the Key temporarily detaches the
// camera into a third-person orbit. Disabled means the Key does nothing.
class Freelook : public Module {
public:
    Freelook();

    bool handlesOwnKeybind() override { return true; }

    void onEnable() override;
    void onDisable() override;

private:
    void onKeyUpdate(Event& ev);
    void onCameraUpdate(Event& ev);
    void onPerspective(Event& ev);
    void onUpdate(Event& ev);

    void beginLook();
    void endLook();

    bool keyHeld = false;
    bool looking = false;
    Vec2 lastRot {};
};
