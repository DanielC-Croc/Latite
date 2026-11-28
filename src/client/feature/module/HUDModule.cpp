#include "pch.h"
#include "HUDModule.h"
#include <client/Latite.h>
#include <client/feature/module/ModuleManager.h>
#include <set>

void HUDModule::renderSelected(DrawUtil& ctx) {
    ctx.fillRectangle(this->getRect(), { 1.f, 1.f, 1.f, 0.2f });
}

void HUDModule::renderFrame(DrawUtil& ctx) {
    ctx.fillRectangle(this->getRect(), { 0.F, 0.F, 0.F, 0.4F });
    ctx.drawRectangle(this->getRect(), d2d::Colors::BLACK, 1.5f);
}

void HUDModule::renderPost(DrawUtil&) {
    // Intentionally empty. Modules draw their own content; the old cyan name
    // label sat on top of it and read as duplicated text.
}

void HUDModule::afterLoadConfig() {
    loadStoredPosition();
}

void HUDModule::loadStoredPosition() {
    auto ss = SDK::ClientInstance::get()->getGuiData()->screenSize;
    auto& sp = std::get<Vec2Value>(this->storedPos);
    setPos({ sp.x * ss.x, sp.y * ss.y });
}

void HUDModule::storePos(Vec2 const& ss) {
    auto& vec = std::get<Vec2Value>(storedPos);
    vec.x = rect.left / ss.x;
    vec.y = rect.top / ss.y;
}

d2d::Rect HUDModule::getRect() {
    return { rect.left, rect.top, rect.left + ((rect.getWidth()) * getScaleX()),
             rect.top + ((rect.getHeight()) * getScaleY()) };
}

void HUDModule::addSyncThemeSetting() {
    auto set = std::make_shared<Setting>(
        "syncTheme", L"Sync theme to all HUDs",
        L"Copies this module's exact theme and settings (colours, plate, text) to every other HUD "
        L"module. Position, size and keybind stay as they are. Click again to confirm.");
    set->visual = true;
    set->ownedValue = std::make_unique<ValueType>(ActionValue {});
    set->value = set->ownedValue.get();
    set->defaultValue = ActionValue {};
    set->action = [this]() {
        if (isSyncArmed()) {
            syncArmed = false;
            applyThemeToAll();
        } else {
            syncArmed = true;
            syncArmedAt = std::chrono::steady_clock::now();
        }
    };
    set->armedCheck = [this]() { return isSyncArmed(); };
    settings->addSetting(set);
}

bool HUDModule::isSyncArmed() {
    if (syncArmed && std::chrono::steady_clock::now() - syncArmedAt > std::chrono::seconds(6)) {
        syncArmed = false;
    }
    return syncArmed;
}

void HUDModule::applyThemeToAll() {
    // Geometry, keybind and the renderer backend are per-instance, so they are
    // deliberately left alone.
    static const std::set<std::string> skipped = { "enabled",  "key",     "pos",  "snapX", "snapY",
                                                   "scale",    "sizeX",   "sizeY", "forceMinecraftRend",
                                                   "syncTheme" };

    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        if (!mod->isHud() || mod.get() == this) return;
        auto* target = static_cast<HUDModule*>(mod.get());

        settings->forEach([&](std::shared_ptr<Setting> source) {
            if (!source->value || skipped.contains(source->name())) return;

            target->settings->forEach([&](std::shared_ptr<Setting> dest) {
                if (dest->name() != source->name() || !dest->value) return;
                if (dest->value->index() != source->value->index()) return;

                std::visit([&](auto&& value) { *dest->value = value; }, *source->value);
                dest->update();
                dest->userUpdate();
            });
        });
    });
}

void HUDModule::loadConfig(SettingGroup& resolvedGroup) {
    Module::loadConfig(resolvedGroup);
}
