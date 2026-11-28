#pragma once
#include "../../HUDModule.h"

// Shows the local player's block position.
class Coordinates : public HUDModule {
public:
    Coordinates();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType textOutput = TextValue(L"X: {x}  Y: {y}  Z: {z}");
};
