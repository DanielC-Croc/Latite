#include "pch.h"
#include "PitchDisplay.h"
#include "HudText.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/actor/player/Player.h"

PitchDisplay::PitchDisplay()
    : HUDModule("pitchdisplay", L"Pitch/Yaw Display",
                L"Shows your camera pitch and yaw. Variables: {pitch}, {yaw}", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the readout.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the readout.", textColor);
    addSetting("bold", L"Bold text", L"Draw the readout in a heavier weight.", bold);
    addSliderSetting("decimals", L"Pitch decimals", L"How many decimal places the pitch is shown with.", decimals,
                     FloatValue(0.f), FloatValue(3.f), FloatValue(1.f));
    addSliderSetting("yawDecimals", L"Yaw decimals", L"How many decimal places the yaw is shown with.",
                     yawDecimals, FloatValue(0.f), FloatValue(3.f), FloatValue(1.f));
    addSetting("textOutput", L"Text Output", L"How the angles are written. Variables: {pitch}, {yaw}", textOutput);

    addSyncThemeSetting();
}

void PitchDisplay::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const auto& pattern = std::get<TextValue>(textOutput).str;
    std::wstring text;

    SDK::LocalPlayer* player = SDK::ClientInstance::get()->getLocalPlayer();
    if (player && player->actorRotation) {
        // The rotation component stores pitch in x and yaw in y.
        const Vec2 rot = player->getRot();
        const int pitchPlaces = std::clamp(static_cast<int>(std::get<FloatValue>(decimals)), 0, 3);
        const int yawPlaces = std::clamp(static_cast<int>(std::get<FloatValue>(yawDecimals)), 0, 3);
        text = hudtext::format(
            pattern,
            { { L"pitch", std::format(L"{:.{}f}", rot.x, pitchPlaces) },
              { L"yaw", std::format(L"{:.{}f}", rot.y, yawPlaces) } });
    } else {
        text = hudtext::format(pattern, { { L"pitch", L"--" }, { L"yaw", L"--" } });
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
