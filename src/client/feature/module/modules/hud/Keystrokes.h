#pragma once
#include "../../HUDModule.h"

// Shows the movement, jump and sneak keys plus the mouse buttons, lighting each
// one up while it is held.
class Keystrokes : public HUDModule {
public:
    Keystrokes();

    void onInit() override;
    void onEnable() override;
    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    void onClick(Event& ev);

    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType keyColor = ColorValue(0.06f, 0.06f, 0.06f, 0.82f);
    ValueType pressedColor = ColorValue(0.95f, 0.97f, 1.f, 0.95f);
    ValueType showSpace = BoolValue(true);
    ValueType showMouse = BoolValue(true);
    ValueType textOutput = TextValue(L"{key}");

    bool mouseLeft = false;
    bool mouseRight = false;
};
