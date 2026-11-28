#pragma once
#include "client/feature/module/Module.h"
#include <d2d1.h>
#include <wrl/client.h>

// Draws a red vignette around the screen that gets stronger the further the
// player's health is below the threshold. No HUD object: it is a full-screen
// overlay.
class LowHealthIndicator : public Module {
public:
    LowHealthIndicator();

private:
    void onRenderOverlay(Event& ev);
    void ensureVignetteBrush(ID2D1DeviceContext* ctx, D2D1_SIZE_F size);

    ValueType color = ColorValue(0.85f, 0.05f, 0.05f, 1.f);
    ValueType threshold = FloatValue(10.f);

    // The gradient only changes with the screen size or the colour, so it is
    // cached and only its opacity is set per frame.
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> brush;
    D2D1_SIZE_F brushSize {};
    D2D1_COLOR_F brushColor {};
};
