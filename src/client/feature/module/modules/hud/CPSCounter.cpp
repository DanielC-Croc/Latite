#include "pch.h"
#include "CPSCounter.h"
#include "client/Latite.h"

CPSCounter::CPSCounter()
    : HUDModule("cpscounter", L"CPS Counter", L"Shows your clicks per second.", Module::HUD) {
    addSetting("bothClicks", L"Show both clicks",
               L"Show left | right instead of left clicks only.", bothClicks);

    addSetting("plate", L"Plate", L"Draw a background behind the counter.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the counter.", textColor);
    addSetting("bold", L"Bold text", L"Draw the counter in a heavier weight.", bold);
    addSyncThemeSetting();
}

void CPSCounter::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    auto& timings = Latite::get().getTimings();
    const int left = timings.getCPSL();

    // Left-only mode reads as a single labelled figure; both-clicks mode is the
    // "left | right" pair.
    std::wstring text = std::to_wstring(left);
    if (std::get<BoolValue>(bothClicks)) {
        text += L" | " + std::to_wstring(timings.getCPSR());
    } else {
        text += L" CPS";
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

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
