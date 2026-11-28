#pragma once
#include "../../HUDModule.h"

// Shows clicks per second from the client-wide Timings. Left clicks only by
// default; the both-clicks mode adds the right button after a separator.
class CPSCounter : public HUDModule {
public:
    CPSCounter();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType textOutput = TextValue(L"{cps} CPS");
};
