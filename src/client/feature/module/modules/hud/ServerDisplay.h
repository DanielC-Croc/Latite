#pragma once
#include "../../HUDModule.h"

// Shows the address of the server you are connected to.
class ServerDisplay : public HUDModule {
public:
    ServerDisplay();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    EnumData showPort;
    ValueType featuredName = BoolValue(false);
    ValueType textOutput = TextValue(L"{server}");
};
