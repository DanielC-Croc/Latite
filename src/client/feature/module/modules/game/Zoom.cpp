#include "pch.h"
#include "Zoom.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/ClickEvent.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "client/event/events/RenderLevelEvent.h"
#include "client/event/events/SensitivityEvent.h"
#include "client/event/events/UpdateEvent.h"
#include "mc/common/client/renderer/game/LevelRenderer.h"

Zoom::Zoom()
    : Module("zoom", L"Zoom", L"Hold the key to zoom in and slow your aim.", Module::GAME, 'C') {
    instance = this;

    // Always listening: the update tick keeps easing after release, and the
    // render/key/sensitivity handlers check the state themselves.
    Eventing::get().listen<UpdateEvent, &Zoom::onUpdate>(this, 0, true);
    Eventing::get().listen<RenderLevelEvent, &Zoom::onRenderLevel>(this, 0, true);
    Eventing::get().listen<KeyUpdateEvent, &Zoom::onKeyUpdate>(this, 0, true);
    Eventing::get().listen<ClickEvent, &Zoom::onClick>(this, 0, true);
    Eventing::get().listen<SensitivityEvent, &Zoom::onSensitivity>(this, 0, true);

    addSliderSetting("sensitivity", L"Sensitivity",
                     L"Mouse sensitivity while zoomed, as a fraction of your normal sensitivity.", sensitivity,
                     FloatValue(0.05f), FloatValue(1.f), FloatValue(0.01f));
    addSliderSetting("strength", L"Strength",
                     L"How far the view zooms in. 3 means a third of the normal field of view.", strength,
                     FloatValue(1.f), FloatValue(10.f), FloatValue(0.25f));

    addSetting("advanced", L"Advanced config", L"Reveal the speed and smoothness sliders.", advanced);
    Setting::Condition advancedCondition("advanced");
    addSliderSetting("speed", L"Speed", L"How quickly the zoom slides in and out.", speed, FloatValue(0.05f),
                     FloatValue(1.f), FloatValue(0.01f), advancedCondition);
    addSliderSetting("smoothness", L"Smoothness", L"How soft the start and end of the zoom feel.", smoothness,
                     FloatValue(0.f), FloatValue(1.f), FloatValue(0.01f), advancedCondition);
}

Zoom::~Zoom() {
    if (instance == this) instance = nullptr;
}

void Zoom::onDisable() {
    keyHeld = false;
    scrollBoost = 0.f;
}

float Zoom::easedProgress() {
    // Smoothstep mixed in by the smoothness slider; 0 leaves the motion linear.
    const float smooth = progress * progress * (3.f - 2.f * progress);
    return std::lerp(progress, smooth, std::get<FloatValue>(smoothness));
}

void Zoom::onKeyUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    if (ev.getKey() != getKeybind().value) return;

    // Releasing the key while a menu is open is still a release; opening a
    // menu with the key held stops the zoom rather than leaving it stuck.
    keyHeld = ev.isDown() && !ev.inUI();
}

void Zoom::onClick(Event& evGeneric) {
    auto& ev = reinterpret_cast<ClickEvent&>(evGeneric);
    if (ev.getClickType() != ClickEvent::ClickType::Wheel) return;

    // Only while the zoom key is held: scrolling the hotbar normally must keep
    // working when the module is armed but not in use.
    if (!isEnabled() || !keyHeld) return;

    // Scrolling up (positive delta) zooms in further. Cancelling the event
    // removes it from the game's mouse queue, so the hotbar never scrolls.
    const float step = ev.getWheelDelta() < 0 ? -1.f : 1.f;
    const float base = std::get<FloatValue>(strength);
    scrollBoost = std::clamp(scrollBoost + step, 1.f - base, 20.f - base);
    ev.setCancelled(true);
}

void Zoom::onUpdate(Event&) {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    const bool inGame = client && client->minecraftGame && client->minecraftGame->isCursorGrabbed();

    // Enabled = armed. The zoom itself only happens while the key is held.
    const float target = (isEnabled() && keyHeld && inGame) ? 1.f : 0.f;

    const float dt = std::clamp(Latite::getRenderer().getDeltaTime(), 0.02f, 4.f);
    const float alpha = std::clamp(dt * (0.05f + std::get<FloatValue>(speed) * 0.35f), 0.f, 1.f);

    progress = std::lerp(progress, target, alpha);
    if (std::abs(progress - target) < 0.002f) progress = target;

    // The wheel adjustment lasts for one zoom, not forever.
    if (target == 0.f && progress <= 0.0001f) scrollBoost = 0.f;
}

void Zoom::onSensitivity(Event& evGeneric) {
    if (progress <= 0.f) return;

    auto& ev = reinterpret_cast<SensitivityEvent&>(evGeneric);
    const float eased = easedProgress();
    const float factor = 1.f + (std::get<FloatValue>(sensitivity) - 1.f) * eased;
    ev.getValue() *= factor;
}

void Zoom::onRenderLevel(Event& evGeneric) {
    auto& ev = reinterpret_cast<RenderLevelEvent&>(evGeneric);
    SDK::LevelRenderer* level = ev.getLevelRenderer();
    SDK::LevelRendererPlayer* player = level ? level->getLevelRendererPlayer() : nullptr;
    if (!player) return;

    float& fx = player->getFovX();
    float& fy = player->getFovY();

    // If the current value is not the one we wrote, the game has rebuilt the
    // projection and that is the new base. Otherwise the base is kept, so the
    // zoom cannot compound frame after frame.
    if (!wroteFov || fx != writtenX || fy != writtenY) {
        baseX = fx;
        baseY = fy;
    }

    const float eased = easedProgress();
    if (eased <= 0.0001f) {
        if (wroteFov && fx == writtenX) fx = baseX;
        if (wroteFov && fy == writtenY) fy = baseY;
        wroteFov = false;
        return;
    }

    if (baseX <= 0.001f || baseY <= 0.001f) return;

    const float effectiveStrength = std::clamp(std::get<FloatValue>(strength) + scrollBoost, 1.f, 20.f);
    const float factor = 1.f + (effectiveStrength - 1.f) * eased;
    writtenX = baseX * factor;
    writtenY = baseY * factor;
    fx = writtenX;
    fy = writtenY;
    wroteFov = true;
}
