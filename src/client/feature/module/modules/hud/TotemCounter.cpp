#include "pch.h"
#include "TotemCounter.h"
#include "client/Latite.h"
#include "mc/common/entity/component/ActorEquipmentComponent.h"

TotemCounter::TotemCounter()
    : HUDModule("totemcounter", L"Totem Counter", L"Counts the totems of undying in your inventory.",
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

    addSyncThemeSetting();
}

void TotemCounter::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    int count = 0;
    bool hasPlayer = false;

    if (auto* player = SDK::ClientInstance::get()->getLocalPlayer()) {
        hasPlayer = true;
        if (player->supplies && player->supplies->inventory) {
            for (int i = 0; i < 36; ++i) {
                SDK::ItemStack* stack = player->supplies->inventory->getItem(i);
                if (!stack || !stack->item) continue;
                SDK::Item* item = *stack->item;
                if (!item) continue;

                if (item->id.getString().find("totem") != std::string::npos) {
                    count += stack->itemCount;
                }
            }
        }

        // The equipment hand container is main hand (0) and off-hand (1).
        if (auto* equipment = player->tryGetComponent<SDK::ActorEquipmentComponent>()) {
            if (equipment->handContainer) {
                SDK::ItemStack* stack = equipment->handContainer->getItem(1);
                if (stack && stack->item) {
                    SDK::Item* item = *stack->item;
                    if (item && item->id.getString().find("totem") != std::string::npos) {
                        count += stack->itemCount;
                    }
                }
            }
        }
    }

    const std::wstring text = hasPlayer ? L"Totems: " + std::to_wstring(count) : L"Totems: --";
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
