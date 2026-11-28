#include "pch.h"
#include "ArmorHUD.h"
#include "HudText.h"
#include "client/Latite.h"
#include "mc/common/entity/component/ActorEquipmentComponent.h"

namespace {
constexpr float iconSize = 32.f;
constexpr float barGap = 2.f;
constexpr float barHeight = 3.f;
constexpr float slotGap = 4.f;
constexpr float slotHeight = iconSize + barGap + barHeight;
constexpr float textSize = 20.f;

bool hasItem(SDK::ItemStack* stack) {
    return stack && stack->item && *stack->item && stack->itemCount > 0;
}

SDK::ItemStack* armorSlot(SDK::Player* player, int index) {
    if (!player) return nullptr;
    auto* equipment = player->tryGetComponent<SDK::ActorEquipmentComponent>();
    if (!equipment || !equipment->armorContainer) return nullptr;

    SDK::ItemStack* stack = equipment->armorContainer->getItem(index);
    return hasItem(stack) ? stack : nullptr;
}

SDK::ItemStack* offhandSlot(SDK::Player* player) {
    if (!player) return nullptr;
    auto* equipment = player->tryGetComponent<SDK::ActorEquipmentComponent>();
    if (!equipment || !equipment->handContainer) return nullptr;

    SDK::ItemStack* stack = equipment->handContainer->getItem(1);
    return hasItem(stack) ? stack : nullptr;
}

float durability(SDK::ItemStack* stack) {
    if (!hasItem(stack)) return -1.f;

    SDK::Item* item = stack->getItem();
    if (!item) return -1.f;

    const int maxDamage = item->getMaxDamage();
    if (maxDamage <= 0) return -1.f;

    const float ratio = 1.f - static_cast<float>(stack->getDamageValue()) / static_cast<float>(maxDamage);
    return std::clamp(ratio, 0.f, 1.f);
}

d2d::Color durabilityColor(float ratio) {
    if (ratio > 0.5f) return d2d::Color(0.35f, 1.f, 0.45f, 1.f);
    if (ratio > 0.25f) return d2d::Color(1.f, 0.8f, 0.25f, 1.f);
    return d2d::Color(1.f, 0.3f, 0.3f, 1.f);
}

void drawSlotBackground(DrawUtil& dc, d2d::Rect const& slot) {
    dc.fillRoundedRectangle(slot, d2d::Color(1.f, 1.f, 1.f, 0.06f), 4.f);
    dc.drawRoundedRectangle(slot, d2d::Color(1.f, 1.f, 1.f, 0.12f), 4.f, 1.f, DrawUtil::OutlinePosition::Inside);
}

void drawDurabilityBar(DrawUtil& dc, d2d::Rect const& icon, SDK::ItemStack* item) {
    const float ratio = durability(item);
    if (ratio < 0.f) return;

    d2d::Rect bar { icon.left, icon.bottom + barGap, icon.right, icon.bottom + barGap + barHeight };
    dc.fillRoundedRectangle(bar, d2d::Color(0.f, 0.f, 0.f, 0.65f), barHeight * 0.5f);

    if (ratio > 0.f) {
        d2d::Rect fill { bar.left, bar.top, bar.left + bar.getWidth() * ratio, bar.bottom };
        dc.fillRoundedRectangle(fill, durabilityColor(ratio), barHeight * 0.5f);
    }
}
}

ArmorHUD::ArmorHUD()
    : HUDModule("armorhud", L"Armor HUD", L"Shows your equipped armor, durability and offhand item.", Module::HUD) {
    addSetting("vertical", L"Vertical layout",
               L"Stack the armor pieces top to bottom instead of side by side.", vertical);
    addSetting("showOffhand", L"Show offhand", L"Show the item in your offhand slot.", showOffhand);

    addSetting("plate", L"Plate", L"Draw a background behind the armor.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the empty-slot message.", textColor);
    addSetting("bold", L"Bold text", L"Draw the empty-slot message in a heavier weight.", bold);
    addSetting("textOutput", L"Text Output",
               L"Shown when no armor is equipped. Variables: {pieces}", textOutput);

    addSyncThemeSetting();
}

void ArmorHUD::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    (void)isDefault;
    (void)inEditor;

    SDK::Player* player = SDK::ClientInstance::get()->getLocalPlayer();
    const bool drawPlate = std::get<BoolValue>(plate);
    const bool verticalLayout = std::get<BoolValue>(vertical);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 6.f : 0.f;

    std::vector<SDK::ItemStack*> items;
    std::vector<int> armorIndices;
    if (player) {
        for (int i = 0; i < 4; ++i) {
            if (SDK::ItemStack* stack = armorSlot(player, i)) {
                items.push_back(stack);
                armorIndices.push_back(i);
            }
        }
        if (std::get<BoolValue>(showOffhand)) {
            if (SDK::ItemStack* stack = offhandSlot(player)) {
                items.push_back(stack);
                armorIndices.push_back(-1);
            }
        }
    }

    if (items.empty()) {
        const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                    : Renderer::FontSelection::PrimaryRegular;
        const std::wstring text = hudtext::format(
            std::get<TextValue>(textOutput).str, { { L"pieces", std::to_wstring(items.size()) } });
        if (text.empty()) {
            rect.right = rect.left;
            rect.bottom = rect.top;
            backdropSlots.clear();
            backdropBox = {};
            mcBackdropDrawn = false;
            return;
        }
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
        backdropSlots.clear();
        backdropBox = {};
        mcBackdropDrawn = false;
        ctx.flush();
        return;
    }

    const int count = static_cast<int>(items.size());
    const float contentWidth =
        verticalLayout ? iconSize : iconSize * static_cast<float>(count) + slotGap * static_cast<float>(count - 1);
    const float contentHeight =
        verticalLayout ? slotHeight * static_cast<float>(count) + slotGap * static_cast<float>(count - 1) : slotHeight;
    d2d::Rect box { 0.f, 0.f, contentWidth + padX * 2.f, contentHeight + padY * 2.f };

    std::vector<Slot> slots;
    slots.reserve(items.size());
    for (int i = 0; i < count; ++i) {
        const float x = padX + (verticalLayout ? 0.f : static_cast<float>(i) * (iconSize + slotGap));
        const float y = padY + (verticalLayout ? static_cast<float>(i) * (slotHeight + slotGap) : 0.f);
        slots.push_back({ armorIndices[i], { x, y, x + iconSize, y + iconSize } });
    }

    backdropBox = box;
    backdropSlots = slots;

    if (ctx.isMinecraft()) {
        auto& dc = static_cast<MCDrawUtil&>(ctx);

        if (drawPlate) {
            d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
            fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
            dc.fillRoundedRectangle(box, fill, 5.f);
        }

        for (auto const& slot : slots) {
            drawSlotBackground(dc, slot.icon);
        }

        // Flush the plate and slot backgrounds before the items so they cannot
        // cover the icons.
        dc.flush(false, true);

        for (size_t i = 0; i < slots.size(); ++i) {
            // Use the real ItemStack so the game's GUI item renderer applies
            // armor trims, glint and item icon variants exactly.
            dc.drawItem(items[i], { slots[i].icon.left, slots[i].icon.top }, iconSize / 48.f);
        }

        for (size_t i = 0; i < slots.size(); ++i) {
            drawDurabilityBar(dc, slots[i].icon, items[i]);
        }

        rect.right = rect.left + box.right;
        rect.bottom = rect.top + box.bottom;
        mcBackdropDrawn = false;
        dc.flush();
        return;
    }

    const bool withIcons = mcBackdropDrawn;
    if (drawPlate && !withIcons) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    if (!withIcons) {
        for (auto const& slot : slots) {
            drawSlotBackground(ctx, slot.icon);
        }
    }

    for (size_t i = 0; i < slots.size(); ++i) {
        drawDurabilityBar(ctx, slots[i].icon, items[i]);
    }

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;
    mcBackdropDrawn = false;

    ctx.flush();
}

void ArmorHUD::renderMcBackdrop(MCDrawUtil& dc) {
    mcBackdropDrawn = false;
    if (backdropSlots.empty() || backdropBox.getWidth() <= 0.f) return;

    if (std::get<BoolValue>(plate)) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        dc.fillRoundedRectangle(backdropBox, fill, 5.f);
    }

    for (auto const& slot : backdropSlots) {
        drawSlotBackground(dc, slot.icon);
    }

    // Flush the plate and slot backgrounds before the item icons.
    dc.flush(false, true);

    SDK::Player* player = SDK::ClientInstance::get()->getLocalPlayer();
    for (auto const& slot : backdropSlots) {
        SDK::ItemStack* item = slot.armorIndex >= 0 ? armorSlot(player, slot.armorIndex) : offhandSlot(player);
        if (!item) continue;
        dc.drawItem(item, { slot.icon.left, slot.icon.top }, iconSize / 48.f);
    }

    mcBackdropDrawn = true;
}
