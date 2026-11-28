#include "pch.h"
#include "ModuleManager.h"

#include "client/event/events/KeyUpdateEvent.h"

#include "modules/hud/CPSCounter.h"
#include "modules/hud/Coordinates.h"
#include "modules/hud/Ping.h"
#include "modules/hud/TotemCounter.h"
#include "modules/hud/ArrowCounter.h"
#include "modules/hud/EffectTimer.h"
#include "modules/hud/Keystrokes.h"
#include "modules/hud/ArmorHUD.h"
#include "modules/hud/InventoryHUD.h"
#include "modules/hud/FPSCounter.h"

// Built-in modules. Register new ones here: everything else (ClickGUI listing,
// HUD editor, settings panels, keybinds and config serialization) iterates this
// registry at runtime, so a module added below automatically gets a UI entry and
// persistent settings.
ModuleManager::ModuleManager() {
    this->items.push_back(std::make_shared<FPSCounter>());
    this->items.push_back(std::make_shared<CPSCounter>());
    this->items.push_back(std::make_shared<Coordinates>());
    this->items.push_back(std::make_shared<Ping>());
    this->items.push_back(std::make_shared<TotemCounter>());
    this->items.push_back(std::make_shared<ArrowCounter>());
    this->items.push_back(std::make_shared<EffectTimer>());
    this->items.push_back(std::make_shared<Keystrokes>());
    this->items.push_back(std::make_shared<ArmorHUD>());
    this->items.push_back(std::make_shared<InventoryHUD>());

    for (auto& mod : items) {
        mod->onInit();
    }
    Eventing::get().listen<KeyUpdateEvent>(this, (EventListenerFunc)&ModuleManager::onKey);
}

ModuleManager::~ModuleManager() {
    shutdownForEject();
}

void ModuleManager::shutdownForEject() {
    if (shuttingDown.exchange(true, std::memory_order_acq_rel)) return;

    for (auto& mod : items) {
        if (mod->isEnabled()) mod->setEnabled(false);
    }
}

void ModuleManager::onKey(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    for (auto& mod : items) {
        if (ev.inUI()) return;
        if (mod->getKeybind() == ev.getKey()) {
            if (mod->shouldHoldToToggle()) {
                if (!mod->isEnabled() && ev.isDown()) {
                    mod->setEnabled(true);
                } else if (mod->isEnabled() && !ev.isDown()) {
                    mod->setEnabled(false);
                }
                continue;
            } else if (ev.isDown()) {
                mod->setEnabled(!mod->isEnabled());
            }
        }
    }
}
