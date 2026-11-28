#pragma once
#include "../../HUDModule.h"

// Shows the computer's local time alongside the current in-game weather, or
// forced values when Force Client is on.
class ClientTimeWeather : public HUDModule {
public:
    // Vaulted: class, settings and config stay registered, but it is hidden
    // from the GUI and every draw path returns immediately.
    static constexpr bool vaulted = true;

    ClientTimeWeather();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;
    bool isActive() override { return false; }

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType use24Hour = BoolValue(false);

    // Show HUD: the real time/weather display and which halves appear.
    ValueType showHud = BoolValue(true);
    ValueType showTime = BoolValue(true);
    ValueType showWeather = BoolValue(true);

    // Force Client: display these values instead of the real ones.
    ValueType force = BoolValue(false);
    ValueType forcedHour = FloatValue(12.f);
    EnumData forcedWeather;
};
