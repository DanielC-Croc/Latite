#include "pch.h"
#include "Freelook.h"
#include "client/event/Eventing.h"
#include "client/event/events/BeforeMoveEvent.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "client/event/events/SensitivityEvent.h"
#include "client/event/events/TurnDeltaEvent.h"
#include "client/event/events/UpdateEvent.h"
#include "client/event/events/UpdatePlayerCameraEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/game/MinecraftGame.h"
#include "mc/common/client/player/LocalPlayer.h"

Freelook::Freelook()
    : Module("freelook", L"Freelook",
             L"Hold the key to look around without turning your player. Other players only see your "
             L"normal rotation.",
             Module::GAME, 'V') {
    visible = false;
    if (vaulted) return;

    Eventing::get().listen<KeyUpdateEvent, &Freelook::onKeyUpdate>(this, 0, false);
    Eventing::get().listen<BeforeMoveEvent, &Freelook::onBeforeMove>(this, 0, false);
    Eventing::get().listen<TurnDeltaEvent, &Freelook::onTurnDelta>(this, 0, false);
    Eventing::get().listen<UpdatePlayerCameraEvent, &Freelook::onUpdateCamera>(this, 0, false);
    Eventing::get().listen<SensitivityEvent, &Freelook::onSensitivity>(this, -1, false);
    Eventing::get().listen<UpdateEvent, &Freelook::onUpdate>(this, 0, false);
}

void Freelook::onDisable() {
    keyHeld = false;
    endLook();
}

void Freelook::beginLook() {
    if (vaulted) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::LocalPlayer* player = client ? client->getLocalPlayer() : nullptr;
    if (!player || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) return;

    baseRot = player->getRot();
    offset = {};
    sensitivityFactor = 1.f;
    looking = true;
}

void Freelook::endLook() {
    looking = false;
    offset = {};
}

void Freelook::onKeyUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    if (ev.getKey() != getKeybind().value) return;

    if (!ev.isDown()) {
        keyHeld = false;
        endLook();
        return;
    }

    if (ev.inUI()) {
        keyHeld = false;
        endLook();
        return;
    }

    // Ignore the OS key-repeat while the key is already held.
    if (!keyHeld) {
        keyHeld = true;
        beginLook();
    }
}

void Freelook::onBeforeMove(Event& evGeneric) {
    if (!looking) return;

    auto& ev = reinterpret_cast<BeforeMoveEvent&>(evGeneric);
    SDK::MoveInputComponent* input = ev.getMoveInputHandler();
    if (!input) return;

    // The input tick applies this delta to the player's rotation. Take it for
    // the camera instead and hand the game zero, so the player never turns.
    const Vec2 delta = input->lookDelta;
    if (delta.x == 0.f && delta.y == 0.f) return;

    offset.x += delta.x;
    offset.y += delta.y;
    offset.y = std::clamp(offset.y, -89.f, 89.f);
    input->lookDelta = {};
}

void Freelook::onTurnDelta(Event& evGeneric) {
    if (!looking) return;

    auto& ev = reinterpret_cast<TurnDeltaEvent&>(evGeneric);
    Vec2& delta = ev.getDelta();

    offset.x += delta.x * sensitivityFactor;
    offset.y += delta.y * sensitivityFactor;
    offset.y = std::clamp(offset.y, -89.f, 89.f);

    // Keep the player's own rotation exactly where it was; the accumulated
    // delta is only applied to the camera below.
    ev.setDelta({});
}

void Freelook::onUpdateCamera(Event& evGeneric) {
    if (!looking) return;

    auto& ev = reinterpret_cast<UpdatePlayerCameraEvent&>(evGeneric);
    Vec2 angles { baseRot.x + offset.x, std::clamp(baseRot.y + offset.y, -89.f, 89.f) };
    ev.setViewAngles(angles);
}

void Freelook::onSensitivity(Event& evGeneric) {
    if (!looking) return;

    // Captured after Zoom has adjusted it, so the TurnDelta fallback keeps the
    // same speed as normal turning (including while zoomed).
    auto& ev = reinterpret_cast<SensitivityEvent&>(evGeneric);
    sensitivityFactor = ev.getValue();
}

void Freelook::onUpdate(Event&) {
    if (!looking) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    const bool inGame = client && client->minecraftGame && client->minecraftGame->isCursorGrabbed();
    if (!isEnabled() || !inGame) {
        keyHeld = false;
        endLook();
    }
}
