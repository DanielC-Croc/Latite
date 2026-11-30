#pragma once
#include "client/feature/module/Module.h"

// Draws the stack count above dropped item entities.
class ItemCounter : public Module {
public:
    ItemCounter();

    void onRenderOverlay(Event& ev);

private:
    ValueType range = FloatValue(32.f);
    ValueType showSingle = BoolValue(true);
    ValueType size = FloatValue(16.f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType plate = BoolValue(true);
    ValueType textOutput = TextValue(L"x{count}");
    ValueType combineThreshold = FloatValue(1.f);
};
