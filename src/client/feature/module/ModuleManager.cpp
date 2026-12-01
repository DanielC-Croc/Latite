#include "pch.h"
#include "ModuleManager.h"

#include "client/event/events/KeyUpdateEvent.h"

#include "modules/hud/CPSCounter.h"
#include "modules/hud/Coordinates.h"
#include "modules/hud/SpeedDisplay.h"
#include "modules/hud/ServerDisplay.h"
#include "modules/hud/Ping.h"
#include "modules/hud/TotemCounter.h"
#include "modules/hud/ArrowCounter.h"
#include "modules/hud/BowIndicator.h"
#include "modules/hud/EffectTimer.h"
#include "modules/hud/Keystrokes.h"
#include "modules/hud/ArmorHUD.h"
#include "modules/hud/InventoryHUD.h"
#include "modules/game/ItemTooltip.h"
#include "modules/hud/PitchDisplay.h"
#include "modules/hud/Memory.h"
#include "modules/hud/EntityCounter.h"
#include "modules/game/ItemCounter.h"
#include "modules/game/TntTimer.h"
#include "modules/misc/AntiSpam.h"
#include "modules/misc/MessageLogger.h"
#include "modules/misc/PlayerNotifier.h"
#include "modules/game/ItemTracker.h"
#include "modules/game/DurabilityWarning.h"
#include "modules/hud/DirectionHUD.h"
#include "modules/misc/DeathLogger.h"
#include "modules/game/ShulkerPreview.h"
#include "modules/game/ArrowCycler.h"
#include "modules/game/Zoom.h"
#include "modules/game/ToggleSneak.h"
#include "modules/game/ToggleSprint.h"
#include "modules/game/Fullbright.h"
#include "modules/game/LowFire.h"
#include "modules/hud/ClientTimeWeather.h"
#include "modules/game/LowHealthIndicator.h"
#include "modules/hud/FPSCounter.h"
#include "modules/hud/ComboDisplay.h"
#include "modules/hud/ReachDisplay.h"
#include "modules/hud/ItemNotifier.h"
#include "modules/game/Freelook.h"
#include "modules/game/BehindYou.h"
#include "modules/game/BlockOutline.h"
#include "modules/game/ChunkBorders.h"
#include "modules/game/Hitboxes.h"
#include "modules/game/ThirdPersonNametag.h"
#include "modules/game/HealthIndicator.h"
#include "modules/game/Nametags.h"
#include "modules/game/Esp.h"
#include "modules/game/OffhandKey.h"
#include "modules/game/FastInventory.h"
#include "modules/misc/CommandShortcuts.h"

// Built-in modules. Register new ones here: everything else (ClickGUI listing,
// HUD editor, settings panels, keybinds and config serialization) iterates this
// registry at runtime, so a module added below automatically gets a UI entry and
// persistent settings.
ModuleManager::ModuleManager() {
    this->items.push_back(std::make_shared<FPSCounter>());
    this->items.push_back(std::make_shared<CPSCounter>());
    this->items.push_back(std::make_shared<Coordinates>());
    this->items.push_back(std::make_shared<SpeedDisplay>());
    this->items.push_back(std::make_shared<ServerDisplay>());
    this->items.push_back(std::make_shared<Ping>());
    this->items.push_back(std::make_shared<TotemCounter>());
    this->items.push_back(std::make_shared<ArrowCounter>());
    this->items.push_back(std::make_shared<BowIndicator>());
    this->items.push_back(std::make_shared<EffectTimer>());
    this->items.push_back(std::make_shared<Keystrokes>());
    this->items.push_back(std::make_shared<ArmorHUD>());
    this->items.push_back(std::make_shared<InventoryHUD>());
    this->items.push_back(std::make_shared<ItemTooltip>());
    this->items.push_back(std::make_shared<ShulkerPreview>());
    this->items.push_back(std::make_shared<ArrowCycler>());
    this->items.push_back(std::make_shared<PitchDisplay>());
    this->items.push_back(std::make_shared<Memory>());
    this->items.push_back(std::make_shared<EntityCounter>());
    this->items.push_back(std::make_shared<ItemCounter>());
    this->items.push_back(std::make_shared<TntTimer>());
    this->items.push_back(std::make_shared<ItemTracker>());
    this->items.push_back(std::make_shared<DurabilityWarning>());
    this->items.push_back(std::make_shared<PlayerNotifier>());
    this->items.push_back(std::make_shared<MessageLogger>());
    // After MessageLogger on purpose: a repeat is still written to the chat
    // log before Anti Spam cancels the insert.
    this->items.push_back(std::make_shared<AntiSpam>());
    this->items.push_back(std::make_shared<DirectionHUD>());
    this->items.push_back(std::make_shared<DeathLogger>());
    this->items.push_back(std::make_shared<Zoom>());
    this->items.push_back(std::make_shared<ToggleSneak>());
    this->items.push_back(std::make_shared<ToggleSprint>());
    this->items.push_back(std::make_shared<Fullbright>());
    this->items.push_back(std::make_shared<LowFire>());
    this->items.push_back(std::make_shared<ClientTimeWeather>());
    this->items.push_back(std::make_shared<LowHealthIndicator>());
    this->items.push_back(std::make_shared<ComboDisplay>());
    this->items.push_back(std::make_shared<ReachDisplay>());
    this->items.push_back(std::make_shared<ItemNotifier>());
    this->items.push_back(std::make_shared<Freelook>());
    this->items.push_back(std::make_shared<Hitboxes>());
    this->items.push_back(std::make_shared<Esp>());
    this->items.push_back(std::make_shared<BlockOutline>());
    this->items.push_back(std::make_shared<ChunkBorders>());
    this->items.push_back(std::make_shared<BehindYou>());
    this->items.push_back(std::make_shared<ThirdPersonNametag>());
    this->items.push_back(std::make_shared<HealthIndicator>());
    this->items.push_back(std::make_shared<Nametags>());
    this->items.push_back(std::make_shared<OffhandKey>());
    this->items.push_back(std::make_shared<FastInventory>());
    this->items.push_back(std::make_shared<CommandShortcuts>());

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
