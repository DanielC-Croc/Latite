#pragma once
#include "../../HUDModule.h"

// Shows the local player's movement speed in blocks per second.
class SpeedDisplay : public HUDModule {
public:
    SpeedDisplay();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType decimals = FloatValue(2.f);
    ValueType includeY = BoolValue(false);
    ValueType textOutput = TextValue(L"{speed} m/s");
};
