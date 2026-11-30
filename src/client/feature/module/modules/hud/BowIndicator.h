#pragma once
#include "../../HUDModule.h"

// Shows how charged the bow, crossbow or trident in the main hand is, either
// as a percentage of the draw time or as a filling bar.
class BowIndicator : public HUDModule {
public:
    BowIndicator();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    // Bar mode
    ValueType visual = BoolValue(false);
    ValueType barColor = ColorValue(0.1f, 0.6f, 0.1f, 1.f);
    ValueType chargedColor = ColorValue(1.f, 0.3f, 0.3f, 1.f);
    ValueType barBgColor = ColorValue(0.1f, 0.1f, 0.1f, 0.8f);
    ValueType horizontal = BoolValue(false);
    ValueType hideWhenCharged = BoolValue(false);
    ValueType indicatorLength = FloatValue(120.f);
    ValueType indicatorWidth = FloatValue(30.f);
    ValueType indicatorRadius = FloatValue(0.f);
    ValueType indicatorPadding = FloatValue(6.f);

    // Text mode
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(true);
    ValueType textOutput = TextValue(L"{percent}%");
};
