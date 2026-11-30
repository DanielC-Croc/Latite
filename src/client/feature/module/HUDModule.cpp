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
    // 0.5/0.5 is the new default; 0/0 is the old top-left default that most
    // existing configs still hold, so both are treated as "never placed".
    centerPending = (sp.x == 0.5f && sp.y == 0.5f) || (sp.x == 0.f && sp.y == 0.f);
    setPos({ sp.x * ss.x, sp.y * ss.y });
}

void HUDModule::applyPendingCenter() {
    if (!centerPending) return;

    const float width = rect.getWidth();
    const float height = rect.getHeight();
    // Content-less modules collapse to nothing on their first frames; wait for
    // a real size before centring so they do not end up off screen.
    if (width <= 0.f || height <= 0.f) return;

    centerPending = false;

    const Vec2 screen = SDK::ClientInstance::get()->getGuiData()->screenSize;
    rect.left = std::clamp(rect.left - width * 0.5f, 0.f, (std::max)(0.f, screen.x - width));
    rect.top = std::clamp(rect.top - height * 0.5f, 0.f, (std::max)(0.f, screen.y - height));
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
}

void HUDModule::storePos(Vec2 const& ss) {
    if (ss.x <= 0.f || ss.y <= 0.f) return;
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

    auto target = addEnumSetting(
        "syncThemeTarget", L"Sync theme to module",
        L"Choose a HUD module, then use the button below to copy this theme to only that module.",
        syncThemeTargets);
    target->visual = true;
    // The module list is live, so rebuild it whenever the setting is drawn.
    target->beforeRender = [this]() { refreshSyncThemeTargets(); };

    auto targetButton = std::make_shared<Setting>(
        "syncThemeTargetButton", L"Apply theme to selected module",
        L"Copies this module's theme to the selected module. Position, size and keybind stay as they "
        L"are. Click again to confirm.");
    targetButton->visual = true;
    targetButton->ownedValue = std::make_unique<ValueType>(ActionValue {});
    targetButton->value = targetButton->ownedValue.get();
    targetButton->defaultValue = ActionValue {};
    targetButton->action = [this]() {
        if (isTargetSyncArmed()) {
            targetSyncArmed = false;
            applyThemeToTarget();
        } else {
            targetSyncArmed = true;
            targetSyncArmedAt = std::chrono::steady_clock::now();
        }
    };
    targetButton->armedCheck = [this]() { return isTargetSyncArmed(); };
    settings->addSetting(targetButton);
}

bool HUDModule::isSyncArmed() {
    if (syncArmed && std::chrono::steady_clock::now() - syncArmedAt > std::chrono::seconds(6)) {
        syncArmed = false;
    }
    return syncArmed;
}

bool HUDModule::isTargetSyncArmed() {
    if (targetSyncArmed && std::chrono::steady_clock::now() - targetSyncArmedAt > std::chrono::seconds(6)) {
        targetSyncArmed = false;
    }
    return targetSyncArmed;
}

void HUDModule::refreshSyncThemeTargets() {
    const auto* entries = syncThemeTargets.getEntries();
    std::wstring selected;
    if (entries && !entries->empty()) selected = syncThemeTargets.getSelectedName();

    std::vector<EnumEntry> refreshed;
    std::vector<std::string> names;
    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        if (!mod || !mod->isHud() || mod.get() == this || !mod->isVisible()) return;
        refreshed.emplace_back(static_cast<int>(refreshed.size()), mod->getDisplayName());
        names.push_back(mod->name());
    });

    int selectedIndex = 0;
    if (!selected.empty()) {
        for (int i = 0; i < static_cast<int>(refreshed.size()); ++i) {
            if (refreshed[i].name() == selected) {
                selectedIndex = i;
                break;
            }
        }
    }

    syncThemeTargets.replaceEntries(std::move(refreshed), selectedIndex);
    syncThemeTargetNames = std::move(names);
}

void HUDModule::applyThemeTo(HUDModule& target) {
    // Geometry, keybind and the renderer backend are per-instance, so they are
    // deliberately left alone. Formats and the sync controls are also local.
    static const std::set<std::string> skipped = {
        "enabled",      "key",          "pos",        "snapX",        "snapY",
        "scale",        "sizeX",        "sizeY",      "forceMinecraftRend",
        "syncTheme",    "syncThemeTarget", "syncThemeTargetButton", "textOutput",
    };

    settings->forEach([&](std::shared_ptr<Setting> source) {
        if (!source->value || skipped.contains(source->name())) return;

        target.settings->forEach([&](std::shared_ptr<Setting> dest) {
            if (dest->name() != source->name() || !dest->value) return;
            if (dest->value->index() != source->value->index()) return;

            std::visit([&](auto&& value) { *dest->value = value; }, *source->value);
            dest->update();
            dest->userUpdate();
        });
    });
}

void HUDModule::applyThemeToAll() {
    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        if (!mod->isHud() || mod.get() == this) return;
        applyThemeTo(*static_cast<HUDModule*>(mod.get()));
    });
}

void HUDModule::applyThemeToTarget() {
    const auto* entries = syncThemeTargets.getEntries();
    if (!entries || entries->empty()) return;

    const int index = syncThemeTargets.getSelectedKey();
    if (index < 0 || index >= static_cast<int>(syncThemeTargetNames.size())) return;

    auto mod = Latite::getModuleManager().find(syncThemeTargetNames[index]);
    if (!mod || !mod->isHud() || mod.get() == this) return;
    applyThemeTo(*static_cast<HUDModule*>(mod.get()));
}

void HUDModule::loadConfig(SettingGroup& resolvedGroup) {
    Module::loadConfig(resolvedGroup);
}
