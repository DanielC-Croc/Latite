#include "pch.h"
#include "BowIndicator.h"
#include "HudText.h"
#include "client/Latite.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStackBase.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"

namespace {
constexpr float textSize = 22.f;

// Draw progress of the item currently in use, or nothing when the player is
// not charging one.
std::optional<float> getBowCharge(SDK::Player* player) {
    if (!player || !player->supplies || !player->supplies->inventory) return std::nullopt;

    SDK::ItemStack* stack = player->supplies->inventory->getItem(player->supplies->selectedSlot);
    if (!stack || !stack->item) return std::nullopt;

    SDK::Item* item = *stack->item;
    if (!item) return std::nullopt;

    const std::string id = item->id.getString();
    if (id != "bow" && id != "crossbow" && id != "trident") return std::nullopt;

    // The remaining ticks of the current use; zero means the item is idle.
    const int remainingTicks = player->getItemUseDuration();
    if (remainingTicks <= 0) return std::nullopt;

    const int maxUseTicks = item->getMaxUseDuration(stack);
    if (maxUseTicks <= 0 || remainingTicks > maxUseTicks) return std::nullopt;

    // A bow reaches full charge after 20 ticks and a riptide trident after 10;
    // the crossbow's use duration already accounts for Quick Charge.
    float fullChargeTicks = 20.f;
    if (id == "crossbow") {
        fullChargeTicks = static_cast<float>(maxUseTicks);
    } else if (id == "trident") {
        fullChargeTicks = 10.f;
    }

    const float elapsedTicks = static_cast<float>(maxUseTicks - remainingTicks);
    return std::clamp(elapsedTicks / fullChargeTicks, 0.f, 1.f);
}
}

BowIndicator::BowIndicator()
    : HUDModule("bowindicator", L"Bow Indicator", L"Shows how charged your bow is.", Module::HUD) {
    addSetting("visual", L"Visual indicator", L"Draw a bar instead of text.", visual);

    // Bar specs stay visible but greyed out until the bar is turned on.
    Setting::Condition visualCondition("visual");
    visualCondition.hideWhenUnmet = false;

    addSetting("fgCol", L"Color", L"The bar fill colour.", barColor, visualCondition);
    addSetting("chargedCol", L"Full charge color",
               L"Colour used at full charge, for both the bar fill and the text.", chargedColor);
    addSetting("bgCol", L"Background color", L"The bar background colour.", barBgColor, visualCondition);
    addSetting("horizontal", L"Horizontal", L"Fill the bar sideways instead of upwards.", horizontal,
               visualCondition);
    addSetting("hideWhenCharged", L"Hide when charged", L"Hide the bar once the item is fully charged.",
               hideWhenCharged, visualCondition);
    addSliderSetting("size", L"Length", L"Length of the bar.", indicatorLength, FloatValue(10.f),
                     FloatValue(400.f), FloatValue(2.5f), visualCondition);
    addSliderSetting("width", L"Width", L"Thickness of the bar.", indicatorWidth, FloatValue(2.f),
                     FloatValue(200.f), FloatValue(2.5f), visualCondition);
    addSliderSetting("rad", L"Radius", L"How rounded the bar's corners are.", indicatorRadius, FloatValue(0.f),
                     FloatValue(5.f), FloatValue(1.f), visualCondition);
    addSliderSetting("padding", L"Padding", L"Space between the bar's edge and the fill.", indicatorPadding,
                     FloatValue(0.f), FloatValue(20.f), FloatValue(1.f), visualCondition);

    const auto textCondition = "visual"_isfalse;

    addSetting("plate", L"Plate", L"Draw a background behind the percentage.", plate, textCondition);

    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;
    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the percentage.", textColor, textCondition);
    addSetting("bold", L"Bold text", L"Draw the percentage in a heavier weight.", bold, textCondition);
    addSetting("textOutput", L"Text Output", L"How the charge is written. Variables: {percent}", textOutput,
               textCondition);

    addSyncThemeSetting();
}

void BowIndicator::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    (void)isDefault;

    SDK::Player* player = SDK::ClientInstance::get()->getLocalPlayer();
    const auto charge = getBowCharge(player);

    const float percent = charge.value_or(inEditor ? 0.5f : 0.f);
    const bool fullyCharged = charge && *charge >= 0.999f;
    const d2d::Color chargedFill = std::get<ColorValue>(chargedColor).getMainColor();

    auto collapse = [&]() {
        rect.right = rect.left;
        rect.bottom = rect.top;
    };

    if (std::get<BoolValue>(visual)) {
        // With no charge the bar is meaningless, but the editor previews it at
        // half charge so it can still be positioned and sized.
        if (!charge && !inEditor) {
            collapse();
            return;
        }
        if (charge && std::get<BoolValue>(hideWhenCharged) && *charge > 0.95f) {
            collapse();
            return;
        }

        const bool horiz = std::get<BoolValue>(horizontal);
        const float length = std::get<FloatValue>(indicatorLength);
        const float thickness = std::get<FloatValue>(indicatorWidth);
        const d2d::Rect box { 0.f, 0.f, horiz ? length : thickness, horiz ? thickness : length };

        const float rad = (std::get<FloatValue>(indicatorRadius) / 10.f) * std::min(box.getWidth(), box.getHeight());
        ctx.fillRoundedRectangle(box, std::get<ColorValue>(barBgColor).getMainColor(), rad);

        // Keep the padding inside the bar so thin bars cannot invert the fill.
        const float padSetting = std::get<FloatValue>(indicatorPadding);
        const float pad = std::min(padSetting, std::min(box.getWidth(), box.getHeight()) * 0.45f);
        d2d::Rect fill = box;
        fill.left += pad;
        fill.top += pad;
        fill.right -= pad;
        fill.bottom -= pad;
        if (horiz) {
            fill.right = fill.left + fill.getWidth() * percent;
        } else {
            fill.top = fill.bottom - fill.getHeight() * percent;
        }
        if (fill.right > fill.left && fill.bottom > fill.top) {
            ctx.fillRoundedRectangle(fill, fullyCharged ? chargedFill
                                                        : std::get<ColorValue>(barColor).getMainColor(), rad);
        }

        rect.right = rect.left + box.right;
        rect.bottom = rect.top + box.bottom;

        ctx.flush();
        return;
    }

    // Outside the editor the indicator is hidden unless an item is charging.
    if (!charge && !inEditor) {
        collapse();
        return;
    }

    const std::wstring text = hudtext::format(
        std::get<TextValue>(textOutput).str,
        { { L"percent", std::to_wstring(std::lround(percent * 100.f)) } });
    if (text.empty()) {
        collapse();
        return;
    }

    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;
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

    ctx.drawText(box, text, fullyCharged ? chargedFill : std::get<ColorValue>(textColor).getMainColor(), font,
                 textSize, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
