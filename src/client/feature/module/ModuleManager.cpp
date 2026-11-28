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
#include "modules/game/ItemTooltip.h"
#include "modules/game/ShulkerPreview.h"
#include "modules/game/Zoom.h"
#include "modules/game/ToggleSneak.h"
#include "modules/game/ToggleSprint.h"
#include "modules/game/Fullbright.h"
#include "modules/hud/ClientTimeWeather.h"
#include "modules/game/LowHealthIndicator.h"
#include "modules/hud/FPSCounter.h"
#include "modules/hud/ComboDisplay.h"
#include "modules/hud/ReachDisplay.h"
#include "modules/hud/ItemNotifier.h"
#include "modules/game/Freelook.h"
#include "modules/game/Hitboxes.h"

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
    this->items.push_back(std::make_shared<ItemTooltip>());
    this->items.push_back(std::make_shared<ShulkerPreview>());
    this->items.push_back(std::make_shared<Zoom>());
    this->items.push_back(std::make_shared<ToggleSneak>());
    this->items.push_back(std::make_shared<ToggleSprint>());
    this->items.push_back(std::make_shared<Fullbright>());
    this->items.push_back(std::make_shared<ClientTimeWeather>());
    this->items.push_back(std::make_shared<LowHealthIndicator>());
    this->items.push_back(std::make_shared<ComboDisplay>());
    this->items.push_back(std::make_shared<ReachDisplay>());
    this->items.push_back(std::make_shared<ItemNotifier>());
    this->items.push_back(std::make_shared<Freelook>());
    this->items.push_back(std::make_shared<Hitboxes>());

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
        if (mod->handlesOwnKeybind()) continue;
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
