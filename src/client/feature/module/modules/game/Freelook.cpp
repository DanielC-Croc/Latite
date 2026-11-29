#include "pch.h"
#include "Freelook.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "client/event/events/PerspectiveEvent.h"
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
    // These only run while the module is enabled, so an off module ignores its
    // Key completely. The Key itself is handled here instead of by
    // ModuleManager because it arms a temporary hold, not the module toggle.
    listen<KeyUpdateEvent>((EventListenerFunc)&Freelook::onKeyUpdate);
    listen<UpdatePlayerCameraEvent>((EventListenerFunc)&Freelook::onCameraUpdate);
    listen<PerspectiveEvent>((EventListenerFunc)&Freelook::onPerspective);
    listen<UpdateEvent>((EventListenerFunc)&Freelook::onUpdate);
}

void Freelook::onEnable() {
    keyHeld = false;
    looking = false;
}

void Freelook::onDisable() {
    endLook();
}

void Freelook::beginLook() {
    if (looking) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::LocalPlayer* player = client ? client->getLocalPlayer() : nullptr;
    if (!player || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) return;

    lastRot = player->getRot();
    looking = true;
}

void Freelook::endLook() {
    keyHeld = false;
    looking = false;
}

void Freelook::onKeyUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    if (ev.getKey() != getKeybind().value) return;

    if (!ev.isDown() || ev.inUI()) {
        endLook();
        return;
    }

    if (!keyHeld) {
        keyHeld = true;
        beginLook();
    }
}

void Freelook::onCameraUpdate(Event& evGeneric) {
    if (!looking) return;

    auto& ev = reinterpret_cast<UpdatePlayerCameraEvent&>(evGeneric);

    // Pin the camera's world-space orientation. The player keeps turning with
    // the mouse underneath, so the third-person camera orbits the player.
    ev.setViewAngles(lastRot);
}

void Freelook::onPerspective(Event& evGeneric) {
    if (!looking) return;

    auto& ev = reinterpret_cast<PerspectiveEvent&>(evGeneric);
    ev.getView() = 1;
}

void Freelook::onUpdate(Event&) {
    if (!looking) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) {
        endLook();
    }
}
