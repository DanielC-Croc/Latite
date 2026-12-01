#include "pch.h"
#include "Esp.h"

#include "HealthIndicator.h"
#include "Hitboxes.h"
#include "client/Latite.h"
#include "client/event/events/TickEvent.h"

namespace {
    // The names are the ones ModuleManager registers, so a failed lookup simply
    // means that module is missing from this build and ESP keeps working.
    Hitboxes* hitboxes() {
        auto mod = Latite::getModuleManager().find("hitboxes");
        return mod ? static_cast<Hitboxes*>(mod.get()) : nullptr;
    }

    HealthIndicator* healthIndicator() {
        auto mod = Latite::getModuleManager().find("healthindicator");
        return mod ? static_cast<HealthIndicator*>(mod.get()) : nullptr;
    }
}

Esp::Esp()
    : Module("esp", L"ESP",
             L"Turns Hitboxes and Health Indicator on and lets them show every player through walls and while "
             L"invisible. Draws nothing of its own and keeps Hitboxes on while it is enabled.",
             Module::CHEAT) {
    auto walls = addSetting("throughWalls", L"See through walls",
                            L"Draws the boxes and health bars over the world instead of behind blocks.",
                            throughWalls);
    walls->callback = [this](Setting&) { sync(); };

    auto invisible = addSetting("seeInvisible", L"See invisible players",
                                L"Also show players the game is not rendering because they are invisible.",
                                seeInvisible);
    invisible->callback = [this](Setting&) { sync(); };

    auto health = addSetting("showHealth", L"Show health",
                             L"Turns Health Indicator on too, so every player gets a health bar through walls.",
                             showHealth);
    health->callback = [this](Setting&) { sync(); };

    auto players = addSetting("playersOnly", L"Only players",
                              L"ESP only shows players. Turn this off to see mobs and other entities as well.",
                              playersOnly);
    players->callback = [this](Setting&) { sync(); };

    listen<TickEvent>(static_cast<EventListenerFunc>(&Esp::onTick));
}

void Esp::onEnable() {
    // setEnabled() runs onEnable() before it stores the enabled flag, so isEnabled()
    // is still false here; the tick right after enabling does the real sync.
    pendingSync = true;
}

void Esp::onDisable() {
    if (auto* hb = hitboxes()) {
        hb->setEspOverride(EspOverride {});
        if (ownsHitboxes) hb->setEnabled(false);
    }

    if (auto* hi = healthIndicator()) {
        hi->setEspOverride(EspOverride {});
        if (ownsHealth) hi->setEnabled(false);
    }

    ownsHitboxes = false;
    ownsHealth = false;
    pendingSync = false;
}

void Esp::onTick(Event&) {
    if (!isEnabled()) return;

    // Only the deferred first sync runs here. After that the user is free to
    // turn either module off again without ESP switching it back on.
    if (!pendingSync) return;

    pendingSync = false;
    sync();
}

void Esp::sync() {
    if (!isEnabled()) return;

    if (auto* hb = hitboxes()) {
        if (!hb->isEnabled()) {
            hb->setEnabled(true);
            ownsHitboxes = true;
        }
    }

    const bool wantHealth = std::get<BoolValue>(showHealth).value;
    if (auto* hi = healthIndicator()) {
        if (wantHealth && !hi->isEnabled()) {
            hi->setEnabled(true);
            ownsHealth = true;
        } else if (!wantHealth && ownsHealth) {
            hi->setEnabled(false);
            ownsHealth = false;
        }
    }

    const bool walls = std::get<BoolValue>(throughWalls).value;
    const bool invisible = std::get<BoolValue>(seeInvisible).value;
    const bool players = std::get<BoolValue>(playersOnly).value;

    if (auto* hb = hitboxes()) hb->setEspOverride(EspOverride { true, walls, invisible, players });

    // Show health is what asks for the health bar extension. With it off, a
    // Health Indicator the user enabled by hand keeps its own filters.
    if (auto* hi = healthIndicator()) hi->setEspOverride(EspOverride { wantHealth, walls, invisible, players });
}
