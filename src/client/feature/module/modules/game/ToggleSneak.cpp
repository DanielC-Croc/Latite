#include "pch.h"
#include "ToggleSneak.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/AfterMoveEvent.h"

ToggleSneak::ToggleSneak()
    : Module("togglesneak", L"Toggle Sneak",
             L"Press your crouch key to stay crouched until you press it again.", Module::GAME,
             Module::nokeybind) {
    Eventing::get().listen<AfterMoveEvent, &ToggleSneak::onAfterMove>(this, 0, true);
}

void ToggleSneak::onDisable() {
    toggled = false;
    lastSneakKey = false;
}

void ToggleSneak::onAfterMove(Event& evGeneric) {
    auto& ev = reinterpret_cast<AfterMoveEvent&>(evGeneric);
    SDK::MoveInputComponent* input = ev.getMoveInputHandler();
    if (!input) return;

    // rawInputState.sneakDown is what the game worked out from the real crouch
    // binding this tick, so it already accounts for remapped keys.
    const bool sneakKey = input->rawInputState.sneakDown;
    if (sneakKey && !lastSneakKey) toggled = !toggled;
    lastSneakKey = sneakKey;

    if (!isEnabled()) {
        toggled = false;
        return;
    }

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) return;

    if (toggled) input->rawInputState.sneakDown = true;
}
