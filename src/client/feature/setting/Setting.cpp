#include "pch.h"
#include "Setting.h"
#include "SettingGroup.h"

bool Setting::shouldRender(SettingGroup& group) {
    if (this->condition.type == Condition::NONE) return true;

    auto evaluate = [this](SettingGroup& source) -> std::optional<bool> {
        std::optional<bool> result;
        source.forEach([this, &result](std::shared_ptr<Setting> set) {
            if (result) return;
            if (set->name() != this->condition.settingName) return;
            std::visit(
                [this, &result](auto&& item) {
                    int val = item.getInt();
                    result = std::find(this->condition.values.begin(), this->condition.values.end(), val) !=
                             this->condition.values.end();
                },
                *set->value);
        });
        return result;
    };

    // Conditions normally point at a sibling setting, but modules may also gate
    // their advanced options on a client-wide switch such as "advancedConfigs".
    auto matched = evaluate(group);
    if (!matched) matched = evaluate(Latite::getSettings());

    const bool has = matched.value_or(false);
    return condition.type == Condition::EQUALS ? has : !has;
}

StoredColor ColorValue::getMainColor() const {
    return color1;
}
