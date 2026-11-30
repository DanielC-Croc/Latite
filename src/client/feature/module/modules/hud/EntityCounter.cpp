#include "pch.h"
#include "EntityCounter.h"
#include "HudText.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Minecraft.h"

EntityCounter::EntityCounter()
    : HUDModule("entitycounter", L"Entity Counter", L"Shows how many entities are loaded.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the count.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the count.", textColor);
    addSetting("bold", L"Bold text", L"Draw the count in a heavier weight.", bold);
    addSetting("playersOnly", L"Players only", L"Count other players instead of every entity.", playersOnly);
    addSetting("textOutput", L"Text Output", L"How the count is written. Variables: {count}", textOutput);

    addSyncThemeSetting();
}

void EntityCounter::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    const auto& pattern = std::get<TextValue>(textOutput).str;
    const bool onlyPlayers = std::get<BoolValue>(playersOnly);

    std::wstring text;
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::Level* level = (client && client->minecraft) ? client->minecraft->getLevel() : nullptr;
    if (level) {
        int count = 0;
        for (SDK::Actor* actor : level->getRuntimeActorList()) {
            if (!actor) continue;
            if (onlyPlayers && !actor->isPlayer()) continue;
            ++count;
        }
        text = hudtext::format(pattern, { { L"count", std::to_wstring(count) } });
    } else {
        text = hudtext::format(pattern, { { L"count", L"--" } });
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
