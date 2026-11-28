#pragma once
#include "client/feature/module/Module.h"

// Hold the key to zoom: narrows the field of view and slows mouse movement
// while the key is held. Turning the module on only arms it; the key does the
// zooming.
class Zoom : public Module {
public:
    inline static Zoom* instance = nullptr;

    Zoom();
    ~Zoom() override;

    // The key is handled here rather than by ModuleManager, because enabling
    // the module arms it and the key only zooms while held.
    bool handlesOwnKeybind() override { return true; }

    void onDisable() override;

private:
    void onUpdate(Event& ev);
    void onRenderLevel(Event& ev);
    void onKeyUpdate(Event& ev);
    void onClick(Event& ev);
    void onSensitivity(Event& ev);

    [[nodiscard]] float easedProgress();

    // Basic config: what a normal user needs.
    ValueType sensitivity = FloatValue(0.45f);
    ValueType strength = FloatValue(3.f);

    // Advanced config, revealed by the toggle.
    ValueType advanced = BoolValue(false);
    ValueType speed = FloatValue(0.5f);
    ValueType smoothness = FloatValue(0.5f);

    // 0 = no zoom, 1 = fully zoomed. Eased every frame so releasing the key
    // slides back out instead of snapping.
    float progress = 0.f;
    bool keyHeld = false;
    // Mouse-wheel adjustment for the current zoom, reset when it ends.
    float scrollBoost = 0.f;

    // LevelRendererPlayer's FOV fields are camera projection scales, so they
    // are multiplied (a larger scale means a narrower view). The base is kept
    // so the unzoomed value comes back exactly.
    float baseX = 0.f;
    float baseY = 0.f;
    float writtenX = 0.f;
    float writtenY = 0.f;
    bool wroteFov = false;
};
