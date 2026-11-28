#pragma once
#include "../../HUDModule.h"
#include <map>

// Tracks active potion effects from MobEffect packets and shows their
// remaining duration, with the vanilla effect icon on each line.
class EffectTimer : public HUDModule {
public:
    EffectTimer();

    void onInit() override;
    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;
    bool hasMcBackdrop() override { return true; }
    void renderMcBackdrop(MCDrawUtil& dc) override;

private:
    struct Effect {
        int amplifier = 0;
        int remainingTicks = 0; // negative means infinite
    };

    void onPacket(Event& ev);
    void onTick(Event& ev);

    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType showIcon = BoolValue(true);
    ValueType iconSize = FloatValue(18.f);
    ValueType textOutput = TextValue(L"{effect} {level}  {duration}");

    std::map<int, Effect> effects;
    uint64_t trackedRuntimeId = 0;

    d2d::Rect backdropBox {};
    float backdropLineHeight = 0.f;
    float backdropIconColumn = 0.f;
    float backdropIconSize = 18.f;
    bool mcBackdropDrawn = false;
};
