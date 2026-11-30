#include "pch.h"
#include "FPSCounter.h"
#include "HudText.h"
#include "client/Latite.h"

FPSCounter::FPSCounter()
    : HUDModule("fpscounter", L"FPS Counter", L"Shows how many frames per second the game is rendering.",
                Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the counter.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the counter.", textColor);
    addSetting("bold", L"Bold text", L"Draw the counter in a heavier weight.", bold);
    addSetting("textOutput", L"Text Output",
               L"How the counter is written. Variables: {fps}, {ms} (average frame time)", textOutput);

    addSetting("advanced", L"Advanced config", L"Reveal the update speed and frame time settings.", advanced);
    Setting::Condition advancedCondition("advanced");
    addSliderSetting("updateSpeed", L"Update speed", L"How often the counter refreshes, in seconds.", updateSpeed,
                     FloatValue(0.1f), FloatValue(5.f), FloatValue(0.1f), advancedCondition);
    addSetting("showFrameTime", L"Show frame time",
               L"Append the last frame time in milliseconds. The {ms} variable is also available in Text "
               L"Output.",
               showFrameTime, advancedCondition);

    addSyncThemeSetting();
}

void FPSCounter::onEnable() {
    sampling = false;
    frames = 0;
    frameTimeAccum = 0.f;
    frameTimeSamples = 0;
}

void FPSCounter::onDisable() {
    sampling = false;
    frames = 0;
    frameTimeAccum = 0.f;
    frameTimeSamples = 0;
}

void FPSCounter::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const auto now = std::chrono::steady_clock::now();

    if (!sampling) {
        sampling = true;
        sampleStart = now;
        frames = 0;
        // Start from the client-wide value so the counter never shows 0 for a
        // whole interval right after being enabled.
        displayedFps = Latite::get().getTimings().getFPS();
        displayedFrameTime = Latite::get().getTimings().getFrameTime();
        frameTimeAccum = 0.f;
        frameTimeSamples = 0;
    }

    ++frames;
    frameTimeAccum += Latite::get().getTimings().getFrameTime();
    ++frameTimeSamples;

    const float interval = std::max(0.05f, static_cast<float>(std::get<FloatValue>(updateSpeed)));
    const float elapsed = std::chrono::duration<float>(now - sampleStart).count();
    if (elapsed >= interval) {
        displayedFps = static_cast<int>(std::lround(static_cast<float>(frames) / elapsed));
        if (frameTimeSamples > 0) displayedFrameTime = frameTimeAccum / static_cast<float>(frameTimeSamples);
        frames = 0;
        frameTimeAccum = 0.f;
        frameTimeSamples = 0;
        sampleStart = now;
    }

    std::wstring text = hudtext::format(std::get<TextValue>(textOutput).str,
                                        { { L"fps", std::to_wstring(displayedFps) },
                                          { L"ms", std::format(L"{:.1f}", displayedFrameTime) } });
    if (std::get<BoolValue>(showFrameTime)) {
        text += L" (" + std::format(L"{:.1f}", displayedFrameTime) + L" ms)";
    }
    if (text.empty()) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }
    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;

    constexpr float textSize = 22.f;
    const bool drawPlate = std::get<BoolValue>(plate);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 3.f : 0.f;

    const Vec2 measured = ctx.getTextSize(text, font, textSize, false);
    d2d::Rect box { 0.f, 0.f, measured.x + padX * 2.f, measured.y + padY * 2.f };

    if (drawPlate) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    ctx.drawText(box, text, std::get<ColorValue>(textColor).getMainColor(), font, textSize,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    // The HUD editor and the screen-size retainer work in this local space.
    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
