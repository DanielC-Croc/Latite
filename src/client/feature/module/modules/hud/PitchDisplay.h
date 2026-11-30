#pragma once
#include "../../HUDModule.h"

// Shows the camera pitch and yaw in degrees.
class PitchDisplay : public HUDModule {
public:
    PitchDisplay();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType decimals = FloatValue(1.f);
    ValueType yawDecimals = FloatValue(1.f);
    ValueType textOutput = TextValue(L"Pitch: {pitch}\u00B0  Yaw: {yaw}\u00B0");
};
