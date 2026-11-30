#include "pch.h"
#include "SpeedDisplay.h"
#include "HudText.h"

SpeedDisplay::SpeedDisplay()
    : HUDModule("speeddisplay", L"Speed Display", L"Shows how fast you are moving.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the readout.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the readout.", textColor);
    addSetting("bold", L"Bold text", L"Draw the readout in a heavier weight.", bold);

    addSliderSetting("decimals", L"Decimals", L"How many decimal places the speed is shown with.", decimals,
                     FloatValue(0.f), FloatValue(3.f), FloatValue(1.f));
    addSetting("includeY", L"Include vertical speed",
               L"Count falling and jumping towards the speed. Off measures horizontal movement only.", includeY);
    addSetting("textOutput", L"Text Output", L"How the speed is written. Variables: {speed}", textOutput);

    addSyncThemeSetting();
}

void SpeedDisplay::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const auto& pattern = std::get<TextValue>(textOutput).str;
    std::wstring text;

    if (auto* player = SDK::ClientInstance::get()->getLocalPlayer()) {
        Vec3 pos = player->getPos();
        Vec3 oldPos = player->getPosOld();

        // The old position is one tick behind; dropping Y measures horizontal
        // movement, which is what sprinting and elytra speeds are judged by.
        if (!std::get<BoolValue>(includeY)) oldPos.y = pos.y;

        const float speed = pos.distance(oldPos) * 20.f;
        const int places = std::clamp(static_cast<int>(std::get<FloatValue>(decimals)), 0, 3);
        text = hudtext::format(pattern, { { L"speed", std::format(L"{:.{}f}", speed, places) } });
    } else {
        text = hudtext::format(pattern, { { L"speed", L"--" } });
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
