#include "pch.h"
#include "BehindYou.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "client/event/events/PerspectiveEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/game/MinecraftGame.h"

BehindYou::BehindYou()
    : Module("behindYou", LocalizeString::get("client.module.behindYou.name"),
             LocalizeString::get("client.module.behindYou.desc"), Module::GAME, 'G') {
    perspective.addEntry({ 0, LocalizeString::get("client.module.behindYouState0.name") });
    perspective.addEntry({ 1, LocalizeString::get("client.module.behindYouState1.name") });
    perspective.addEntry({ 2, LocalizeString::get("client.module.behindYouState2.name") });
    addEnumSetting("perspective", LocalizeString::get("client.module.behindYou.perspective.name"),
                   LocalizeString::get("client.module.behindYou.perspective.desc"), perspective);

    listen<KeyUpdateEvent>((EventListenerFunc)&BehindYou::onKeyUpdate);
    listen<PerspectiveEvent>((EventListenerFunc)&BehindYou::onPerspective);
}

void BehindYou::onEnable() {
    keyHeld = false;
}

void BehindYou::onDisable() {
    keyHeld = false;
}

void BehindYou::onKeyUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    const int bind = getKeybind().value;
    if (bind == 0 || ev.getKey() != bind) return;

    keyHeld = ev.isDown() && !ev.inUI();
}

void BehindYou::onPerspective(Event& evGeneric) {
    if (!keyHeld) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) {
        keyHeld = false;
        return;
    }

    auto& ev = reinterpret_cast<PerspectiveEvent&>(evGeneric);
    // The game's options enum is 0 = first person, 1 = third person back and
    // 2 = third person front, the reverse of the order shown in the setting.
    ev.getView() = 2 - perspective.getSelectedKey();
}
