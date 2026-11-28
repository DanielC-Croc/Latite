#pragma once
#include "../../HUDModule.h"

// Shows the live network connection's ping. The RakPeer average-ping event is
// not fired during normal play, so this reads the connection status directly.
class Ping : public HUDModule {
public:
    Ping();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType textOutput = TextValue(L"{ping} ms");
};
