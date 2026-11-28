#pragma once
#include "../../HUDModule.h"

// Counts consecutive hits and resets when the local player takes damage.
class ComboDisplay : public HUDModule {
public:
    ComboDisplay();

    void onEnable() override;
    void onDisable() override;
    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    void onAttack(Event& ev);
    void onUpdate(Event& ev);

    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(true);
    ValueType includeMobs = BoolValue(false);
    ValueType alwaysShow = BoolValue(false);
    ValueType textOutput = TextValue(L"{combo} Combo");

    int combo = 0;
    uint64_t targetId = 0;
    float lastHealth = -1.f;
    int lastHurtTime = -1;
};
