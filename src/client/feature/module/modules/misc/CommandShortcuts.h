#pragma once
#include "client/feature/module/Module.h"
#include <cstddef>
#include <memory>
#include <set>
#include <vector>

// Runs any number of configured commands or chat messages from their own keys.
class CommandShortcuts final : public Module {
public:
    static constexpr size_t maxShortcuts = 16;

    CommandShortcuts();

    // Every row has its own key; there is no single module toggle key.
    bool handlesOwnKeybind() override { return true; }

    void onEnable() override;
    void onDisable() override;
    void afterLoadConfig() override;

    [[nodiscard]] size_t shortcutCount() const { return activeShortcuts; }
    [[nodiscard]] Setting* commandSetting(size_t index) const;
    [[nodiscard]] Setting* keySetting(size_t index) const;

    // Returns the new row's index, or maxShortcuts when the list is full.
    size_t addShortcut();
    void removeShortcut(size_t index);

private:
    struct Slot {
        std::unique_ptr<ValueType> command;
        std::unique_ptr<ValueType> key;
        std::shared_ptr<Setting> commandSetting;
        std::shared_ptr<Setting> keySetting;
    };

    void onKeyUpdate(Event& ev);
    void runShortcut(size_t index);
    void clearSlot(size_t index);
    void syncCount();

    std::vector<Slot> slots;
    size_t activeShortcuts = 1;
    std::set<int> heldKeys;

    // Hidden settings: the row count and the old single-command settings are
    // persisted through the normal config path but never drawn as settings.
    ValueType storedShortcutCount = IntValue(1);
    ValueType legacyCommand = TextValue(L"");
    ValueType legacyKey = KeyValue(0);
};
