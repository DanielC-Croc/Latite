#pragma once
#include "client/feature/module/Module.h"

// Draws the remaining fuse time above primed TNT.
class TntTimer : public Module {
public:
    TntTimer();

    void onRenderOverlay(Event& ev);

private:
    ValueType range = FloatValue(48.f);
    ValueType fuseTicks = FloatValue(80.f);
    ValueType size = FloatValue(16.f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType plate = BoolValue(true);
    ValueType textOutput = TextValue(L"{time}s");
};
