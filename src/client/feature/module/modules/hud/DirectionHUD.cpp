#include "pch.h"
#include "DirectionHUD.h"
#include "HudText.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/actor/player/Player.h"

#include <cmath>

namespace {
    // Yaw 0 faces south in Minecraft, so a compass heading turns that into
    // 0 = north before the label is picked.
    int compassHeading(float yaw) {
        float value = std::fmod(yaw + 180.f, 360.f);
        if (value < 0.f) value += 360.f;
        return static_cast<int>(std::lround(value)) % 360;
    }

    const wchar_t* directionName(int heading) {
        static const wchar_t* names[] { L"N", L"NE", L"E", L"SE", L"S", L"SW", L"W", L"NW" };
        const int index = static_cast<int>((heading + 22) / 45) % 8;
        return names[index];
    }
}

DirectionHUD::DirectionHUD()
    : HUDModule("directionhud", L"Direction HUD", L"Shows which direction you are facing.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the readout.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the readout.", textColor);
    addSetting("bold", L"Bold text", L"Draw the readout in a heavier weight.", bold);
    addSetting("textOutput", L"Text Output",
               L"How the direction is written. Variables: {direction}, {degrees}", textOutput);

    addSyncThemeSetting();
}

void DirectionHUD::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const auto& pattern = std::get<TextValue>(textOutput).str;
    std::wstring text;

    SDK::LocalPlayer* player = SDK::ClientInstance::get()->getLocalPlayer();
    if (player && player->actorRotation) {
        const int heading = compassHeading(player->getRot().y);
        text = hudtext::format(pattern, { { L"direction", directionName(heading) },
                                          { L"degrees", std::to_wstring(heading) } });
    } else {
        text = hudtext::format(pattern, { { L"direction", L"--" }, { L"degrees", L"--" } });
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
