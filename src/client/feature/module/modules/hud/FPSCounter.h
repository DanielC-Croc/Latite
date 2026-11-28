#pragma once
#include "../../HUDModule.h"

// Shows the frame rate. It counts its own frames instead of reading Timings so
// the refresh interval is configurable per module.
class FPSCounter : public HUDModule {
public:
    FPSCounter();

    void onEnable() override;
    void onDisable() override;
    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;

private:
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType advanced = BoolValue(false);
    ValueType updateSpeed = FloatValue(1.f);
    ValueType textOutput = TextValue(L"FPS {fps}");

    int displayedFps = 0;
    int frames = 0;
    bool sampling = false;
    std::chrono::steady_clock::time_point sampleStart {};
};
