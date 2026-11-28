#include "pch.h"
#include "TotemCounter.h"
#include "HudText.h"
#include "client/Latite.h"
#include "mc/common/client/renderer/TexturePtr.h"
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
        if (!isTotem(stack)) return;
        if (stack->itemCount > 0) {
            count += stack->itemCount;
            if (iconStack && !*iconStack) *iconStack = stack;
        } else if (iconStack && !*iconStack) {
            // Keep a zero-count stack as an icon fallback if one exists.
            *iconStack = stack;
        }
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

bool drawFallbackTotemIcon(MCDrawUtil& dc, Vec2 const& pos, float size) {
    if (!dc.renderCtx) return false;

    // Bedrock's item id is totem_of_undying, but its vanilla texture is totem.
    SDK::TexturePtr texture {};
    dc.renderCtx->getTexture(&texture, SDK::ResourceLocation("textures/items/totem", 0), false);
    if (!texture.textureData) return false;

    dc.drawImage(texture, pos, { size, size }, d2d::Colors::WHITE);
    return true;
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
    addSetting("textOutput", L"Text Output",
               L"How the counter is written. Variables: {totems}, {icon}", textOutput);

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

    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;
    const std::wstring pattern = std::get<TextValue>(textOutput).str;
    // An explicit {icon} token asks for the icon even when the automatic
    // Show icon option is off.
    const bool iconEnabled = std::get<BoolValue>(showIcon) || hudtext::splitIcon(pattern).hasIcon;
    // When the inventory has no totems, the texture fallback below still gives
    // the counter a real totem icon for zero-count layouts.
    const bool canIcon = hasPlayer && iconEnabled;
    const auto layout = hudtext::layoutIconText(
        ctx, pattern, { { L"totems", hasPlayer ? std::to_wstring(count) : std::wstring(L"--") } }, canIcon,
        iconSize, iconGap, font, textSize);

    // An empty format must not leave a plate behind. {icon} is the only way to
    // ask for an icon without any text.
    if (!layout.visible()) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        backdropBox = {};
        backdropIconPos = {};
        backdropIconShown = false;
        mcBackdropDrawn = false;
        return;
    }

    const bool drawPlate = std::get<BoolValue>(plate);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 3.f : 0.f;
    d2d::Rect box { 0.f, 0.f, layout.width + padX * 2.f, layout.height + padY * 2.f };
    const d2d::Color textCol = std::get<ColorValue>(textColor).getMainColor();

    auto drawTextPart = [&](DrawUtil& draw, std::wstring const& part, float x, float width) {
        if (part.empty() || width <= 0.f) return;
        draw.drawText({ padX + x, 0.f, padX + x + width, box.bottom }, part, textCol, font, textSize,
                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    };

    if (ctx.isMinecraft()) {
        auto& dc = static_cast<MCDrawUtil&>(ctx);
        if (drawPlate) {
            d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
            fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
            dc.fillRoundedRectangle(box, fill, 5.f);
        }
        if (layout.iconShown) {
            // Flush the batched plate first, otherwise the icon can end up
            // underneath it.
            dc.flush(false, true);
            const Vec2 iconPos { padX + layout.iconX, (box.getHeight() - iconSize) / 2.f };
            if (iconStack) {
                dc.drawItem(iconStack, iconPos, iconSize / 48.f);
            } else {
                drawFallbackTotemIcon(dc, iconPos, iconSize);
            }
        }

        drawTextPart(dc, layout.before, layout.beforeX, layout.beforeWidth);
        drawTextPart(dc, layout.after, layout.afterX, layout.afterWidth);

        rect.right = rect.left + box.right;
        rect.bottom = rect.top + box.bottom;
        mcBackdropDrawn = false;
        dc.flush();
        return;
    }

    backdropBox = box;
    backdropIconPos = { padX + layout.iconX, (box.getHeight() - iconSize) / 2.f };
    backdropIconSize = iconSize;
    backdropIconShown = layout.iconShown;

    if (drawPlate && !layout.iconShown) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    drawTextPart(ctx, layout.before, layout.beforeX, layout.beforeWidth);
    drawTextPart(ctx, layout.after, layout.afterX, layout.afterWidth);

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
    if (!backdropIconShown || backdropBox.getWidth() <= 0.f) return;

    if (std::get<BoolValue>(plate)) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        dc.fillRoundedRectangle(backdropBox, fill, 5.f);
        // Flush the plate before the icon so it cannot cover it.
        dc.flush(false, true);
    }

    if (iconStack) {
        dc.drawItem(iconStack, backdropIconPos, backdropIconSize / 48.f);
    } else {
        drawFallbackTotemIcon(dc, backdropIconPos, backdropIconSize);
    }
    mcBackdropDrawn = true;
}
