#pragma once
#include "client/feature/module/Module.h"

namespace SDK {
    class LocalPlayer;
}

// Hold the key to rotate the camera without changing the player's rotation.
// The player never turns, so no rotation is sent to the server.
class Freelook : public Module {
public:
    // The mouse-look path on this build never matched the camera/turn events,
    // so the module is kept for a later attempt but never registered for
    // input or shown in the GUI.
    static constexpr bool vaulted = true;

    Freelook();

    // The key is handled here because enabling only arms the module; the
    // camera only detaches while the key is held.
    bool handlesOwnKeybind() override { return true; }

    void onDisable() override;

private:
    void onKeyUpdate(Event& ev);
    void onBeforeMove(Event& ev);
    void onTurnDelta(Event& ev);
    void onUpdateCamera(Event& ev);
    void onSensitivity(Event& ev);
    void onUpdate(Event& ev);

    void beginLook();
    void endLook();

    bool keyHeld = false;
    bool looking = false;

    Vec2 baseRot {};
    Vec2 offset {};
    float sensitivityFactor = 1.f;
};
