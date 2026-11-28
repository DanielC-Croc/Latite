#include "pch.h"
#include "ModuleManager.h"

#include "client/event/events/KeyUpdateEvent.h"

// Latite ships with no built-in modules. Register your own modules here, e.g.
//   this->items.push_back(std::make_shared<MyModule>());
// or from a plugin with Client.getModuleManager().registerModule(...).
//
// Everything else (ClickGUI listing, HUD editor, settings panels, keybinds and
// config serialization) iterates this registry at runtime, so a module added
// here automatically gets a UI entry and persistent settings.
ModuleManager::ModuleManager() {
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
