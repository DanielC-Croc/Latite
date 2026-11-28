#pragma once
#include "../../HUDModule.h"

// Counts totems of undying in the player's inventory.
class TotemCounter : public HUDModule {
public:
    TotemCounter();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;
    bool hasMcBackdrop() override { return true; }
    void renderMcBackdrop(MCDrawUtil& dc) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType showIcon = BoolValue(true);
    ValueType textOutput = TextValue(L"Totems: {totems}");

    d2d::Rect backdropBox {};
    Vec2 backdropIconPos {};
    float backdropIconSize = 28.f;
    bool mcBackdropDrawn = false;
    bool backdropIconShown = false;
};
