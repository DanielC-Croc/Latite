#include "pch.h"
#include "TotemCounter.h"
#include "client/Latite.h"
#include "mc/common/entity/component/ActorEquipmentComponent.h"

namespace {
constexpr float textSize = 22.f;
constexpr float iconSize = 28.f;
constexpr float iconGap = 8.f;

bool isTotem(SDK::ItemStack* stack) {
    if (!stack || !stack->item) return false;
    SDK::Item* item = *stack->item;
    return item && item->id.getString().find("totem") != std::string::npos;
}

int countTotems(SDK::Player* player, SDK::ItemStack** iconStack) {
    int count = 0;
    auto consider = [&](SDK::ItemStack* stack) {
        if (!isTotem(stack) || stack->itemCount == 0) return;
        count += stack->itemCount;
        if (iconStack && !*iconStack) *iconStack = stack;
    };

    if (player->supplies && player->supplies->inventory) {
        for (int i = 0; i < 36; ++i) {
            consider(player->supplies->inventory->getItem(i));
        }
    }

    // The equipment hand container is main hand (0) and off-hand (1).
    if (auto* equipment = player->tryGetComponent<SDK::ActorEquipmentComponent>()) {
        if (equipment->handContainer) {
            consider(equipment->handContainer->getItem(1));
        }
    }

    return count;
}
}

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
    addSetting("showIcon", L"Show icon", L"Draw the item icon next to the counter.", showIcon);
    addSetting("onlyIcon", L"Only show icon", L"Show just the item icon, with no count text.", onlyIcon);

    addSyncThemeSetting();
}

void TotemCounter::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    SDK::ItemStack* iconStack = nullptr;
    int count = 0;
    bool hasPlayer = false;

    if (auto* player = SDK::ClientInstance::get()->getLocalPlayer()) {
        hasPlayer = true;
        count = countTotems(player, &iconStack);
    }

    const bool iconOnly = std::get<BoolValue>(onlyIcon);
    const std::wstring text = iconOnly ? std::wstring()
                                       : (hasPlayer ? L"Totems: " + std::to_wstring(count) : L"Totems: --");
    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;
    const bool drawPlate = std::get<BoolValue>(plate);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 3.f : 0.f;
    const bool canIcon =
        hasPlayer && iconStack != nullptr && (std::get<BoolValue>(showIcon) || iconOnly);

    if (ctx.isMinecraft()) {
        auto& dc = static_cast<MCDrawUtil&>(ctx);
        const float textOffset = canIcon ? (text.empty() ? iconSize : iconSize + iconGap) : 0.f;
        const Vec2 measured = dc.getTextSize(text, font, textSize, false);
        const float contentH = std::max(measured.y, canIcon ? iconSize : 0.f);
        d2d::Rect box { 0.f, 0.f, textOffset + measured.x + padX * 2.f, contentH + padY * 2.f };

        if (drawPlate) {
            d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
            fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
            dc.fillRoundedRectangle(box, fill, 5.f);
        }
        if (canIcon) {
            // Flush the batched plate first, otherwise the icon can end up
            // underneath it.
            dc.flush(false, true);
            dc.drawItem(iconStack, { padX, (box.getHeight() - iconSize) / 2.f }, iconSize / 48.f);
        }

        dc.drawText({ padX + textOffset, 0.f, box.right - padX, box.bottom }, text,
                    std::get<ColorValue>(textColor).getMainColor(), font, textSize, DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

        rect.right = rect.left + box.right;
        rect.bottom = rect.top + box.bottom;
        mcBackdropDrawn = false;
        dc.flush();
        return;
    }

    const bool withIcon = mcBackdropDrawn && canIcon;
    const float textOffset = withIcon ? (text.empty() ? iconSize : iconSize + iconGap) : 0.f;
    const Vec2 measured = ctx.getTextSize(text, font, textSize, false);
    const float contentH = std::max(measured.y, withIcon ? iconSize : 0.f);
    d2d::Rect box { 0.f, 0.f, textOffset + measured.x + padX * 2.f, contentH + padY * 2.f };

    backdropBox = box;
    backdropIconPos = { padX, (box.getHeight() - iconSize) / 2.f };
    backdropIconSize = iconSize;

    if (drawPlate && !withIcon) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    ctx.drawText({ padX + textOffset, 0.f, box.right - padX, box.bottom }, text,
                 std::get<ColorValue>(textColor).getMainColor(), font, textSize, DWRITE_TEXT_ALIGNMENT_CENTER,
                 DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;
    mcBackdropDrawn = false;

    ctx.flush();
}

void TotemCounter::renderMcBackdrop(MCDrawUtil& dc) {
    SDK::ItemStack* iconStack = nullptr;
    if (auto* player = SDK::ClientInstance::get()->getLocalPlayer()) {
        countTotems(player, &iconStack);
    }
    mcBackdropDrawn = false;
    if ((!std::get<BoolValue>(showIcon) && !std::get<BoolValue>(onlyIcon)) || !iconStack ||
        backdropBox.getWidth() <= 0.f)
        return;

    if (std::get<BoolValue>(plate)) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        dc.fillRoundedRectangle(backdropBox, fill, 5.f);
        // Flush the plate before the icon so it cannot cover it.
        dc.flush(false, true);
    }

    dc.drawItem(iconStack, backdropIconPos, backdropIconSize / 48.f);
    mcBackdropDrawn = true;
}
