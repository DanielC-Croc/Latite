#include "pch.h"
#include "Coordinates.h"
#include "HudText.h"
#include "client/Latite.h"

Coordinates::Coordinates()
    : HUDModule("coordinates", L"Coordinates", L"Shows your position in the world.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the coordinates.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the coordinates.", textColor);
    addSetting("bold", L"Bold text", L"Draw the coordinates in a heavier weight.", bold);
    addSetting("textOutput", L"Text Output",
               L"How the coordinates are written. Variables: {x}, {y}, {z}", textOutput);

    addSyncThemeSetting();
}

void Coordinates::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const auto& pattern = std::get<TextValue>(textOutput).str;
    std::wstring text;

    if (auto* player = SDK::ClientInstance::get()->getLocalPlayer()) {
        const auto& pos = player->getPos();
        // The game displays the block below the feet for Y, so match that.
        text = hudtext::format(
            pattern,
            { { L"x", std::to_wstring(static_cast<int>(std::floor(pos.x))) },
              { L"y", std::to_wstring(static_cast<int>(std::floor(pos.y)) - 1) },
              { L"z", std::to_wstring(static_cast<int>(std::floor(pos.z))) } });
    } else if (pattern == L"X: {x}  Y: {y}  Z: {z}") {
        // Keep the old no-player placeholder until a world position exists.
        text = L"--";
    } else {
        text = hudtext::format(pattern, { { L"x", L"--" }, { L"y", L"--" }, { L"z", L"--" } });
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

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
