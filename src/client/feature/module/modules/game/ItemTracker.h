#pragma once
#include "client/feature/module/Module.h"

// Draws a box around dropped items so they stand out, with an optional item
// filter and a stack count label.
class ItemTracker : public Module {
public:
    ItemTracker();

    void onRenderOverlay(Event& ev);

private:
    ValueType range = FloatValue(48.f);
    ValueType filter = TextValue(L"");
    ValueType color = ColorValue(0.35f, 1.f, 0.45f, 1.f);
    ValueType fill = BoolValue(true);
    ValueType fillOpacity = FloatValue(0.20f);
    ValueType thickness = FloatValue(1.5f);
    ValueType showCount = BoolValue(true);
    ValueType combineThreshold = FloatValue(1.f);
};
