#include "pch.h"
#include "ToggleSprint.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/AfterMoveEvent.h"

ToggleSprint::ToggleSprint()
    : Module("togglesprint", L"Auto Sprint",
             L"Press your sprint key to sprint automatically until you press it again.", Module::GAME,
             Module::nokeybind) {
    Eventing::get().listen<AfterMoveEvent, &ToggleSprint::onAfterMove>(this, 0, true);
}

void ToggleSprint::onDisable() {
    toggled = false;
    lastSprintKey = false;
}

void ToggleSprint::onAfterMove(Event& evGeneric) {
    auto& ev = reinterpret_cast<AfterMoveEvent&>(evGeneric);
    SDK::MoveInputComponent* input = ev.getMoveInputHandler();
    if (!input) return;

    // The game has already resolved the real sprint binding into this field.
    const bool sprintKey = input->rawInputState.sprintDown;
    if (sprintKey && !lastSprintKey) toggled = !toggled;
    lastSprintKey = sprintKey;

    if (!isEnabled()) {
        toggled = false;
        return;
    }

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) return;

    if (toggled) input->rawInputState.sprintDown = true;
}
