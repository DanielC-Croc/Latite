#include "pch.h"
#include "InventoryHUD.h"
#include "HudText.h"
#include "client/Latite.h"

namespace {
constexpr int columns = 9;
constexpr int rows = 3;
constexpr int slotCount = columns * rows;
constexpr int firstInventorySlot = 9; // Bedrock: 0-8 hotbar, 9-35 main inventory.
constexpr float iconSize = 28.f;
constexpr float slotGap = 2.f;
constexpr float countSize = 14.f;

bool hasItem(SDK::ItemStack* stack) {
    return stack && stack->item && *stack->item && stack->itemCount > 0;
}

SDK::ItemStack* inventorySlot(SDK::Player* player, int index) {
    if (!player || !player->supplies || !player->supplies->inventory) return nullptr;
    return player->supplies->inventory->getItem(index);
}

void drawSlotBackground(DrawUtil& dc, d2d::Rect const& slot) {
    dc.fillRoundedRectangle(slot, d2d::Color(1.f, 1.f, 1.f, 0.05f), 3.f);
    dc.drawRoundedRectangle(slot, d2d::Color(1.f, 1.f, 1.f, 0.10f), 3.f, 1.f,
                            DrawUtil::OutlinePosition::Inside);
}

void drawStackCount(DrawUtil& dc, d2d::Rect const& icon, SDK::ItemStack* stack,
                    Renderer::FontSelection font, d2d::Color const& color, std::wstring const& format) {
    if (!hasItem(stack) || stack->itemCount <= 1) return;

    const std::wstring text = hudtext::format(
        format, { { L"count", std::to_wstring(stack->itemCount) } });
    d2d::Rect textRect { icon.left, icon.top + iconSize * 0.42f, icon.right - 1.f, icon.bottom - 1.f };

    // Subtle offset shadow keeps the count readable over bright item textures.
    dc.drawText({ textRect.left + 1.f, textRect.top + 1.f, textRect.right + 1.f, textRect.bottom + 1.f }, text,
                d2d::Color(0.f, 0.f, 0.f, 0.85f), font, countSize, DWRITE_TEXT_ALIGNMENT_TRAILING,
                DWRITE_PARAGRAPH_ALIGNMENT_FAR, false);
    dc.drawText(textRect, text, color, font, countSize, DWRITE_TEXT_ALIGNMENT_TRAILING,
                DWRITE_PARAGRAPH_ALIGNMENT_FAR, false);
}
}

InventoryHUD::InventoryHUD()
    : HUDModule("inventoryhud", L"Inventory HUD", L"Shows your 9x3 main inventory grid.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the inventory.", plate);

    // Plate specs stay visible but greyed out until the plate is turned on.
    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the stack counts.", textColor);
    addSetting("bold", L"Bold text", L"Draw the stack counts in a heavier weight.", bold);
    addSetting("showCounts", L"Show stack counts", L"Show the item count on stacked items.", showCounts);
    addSetting("textOutput", L"Text Output",
               L"How each stack count is written. Variables: {count}", textOutput, "showCounts"_istrue);

    addSyncThemeSetting();
}

void InventoryHUD::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    (void)isDefault;
    (void)inEditor;

    SDK::Player* player = SDK::ClientInstance::get()->getLocalPlayer();
    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;
    const d2d::Color countColor = std::get<ColorValue>(textColor).getMainColor();
    const bool drawCounts = std::get<BoolValue>(showCounts);
    const std::wstring format = std::get<TextValue>(textOutput).str;
    const bool drawPlate = std::get<BoolValue>(plate);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 6.f : 0.f;

    const float contentWidth = iconSize * static_cast<float>(columns) + slotGap * static_cast<float>(columns - 1);
    const float contentHeight = iconSize * static_cast<float>(rows) + slotGap * static_cast<float>(rows - 1);
    d2d::Rect box { 0.f, 0.f, contentWidth + padX * 2.f, contentHeight + padY * 2.f };

    std::vector<SDK::ItemStack*> items(slotCount, nullptr);
    std::vector<Slot> slots;
    slots.reserve(slotCount);
    for (int i = 0; i < slotCount; ++i) {
        const int column = i % columns;
        const int row = i / columns;
        const int inventoryIndex = firstInventorySlot + i;
        items[i] = inventorySlot(player, inventoryIndex);

        const float x = padX + static_cast<float>(column) * (iconSize + slotGap);
        const float y = padY + static_cast<float>(row) * (iconSize + slotGap);
        slots.push_back({ inventoryIndex, { x, y, x + iconSize, y + iconSize } });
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

        // Flush the plate and slot backgrounds before the item icons.
        dc.flush(false, true);

        for (size_t i = 0; i < slots.size(); ++i) {
            if (!hasItem(items[i])) continue;
            // Real ItemStacks keep trims, glint and item icon variants exact.
            dc.drawItem(items[i], { slots[i].icon.left, slots[i].icon.top }, iconSize / 48.f);
        }

        if (drawCounts) {
            for (size_t i = 0; i < slots.size(); ++i) {
                drawStackCount(dc, slots[i].icon, items[i], font, countColor, format);
            }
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

    if (drawCounts) {
        for (size_t i = 0; i < slots.size(); ++i) {
            drawStackCount(ctx, slots[i].icon, items[i], font, countColor, format);
        }
    }

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;
    mcBackdropDrawn = false;

    ctx.flush();
}

void InventoryHUD::renderMcBackdrop(MCDrawUtil& dc) {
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
        SDK::ItemStack* stack = inventorySlot(player, slot.inventoryIndex);
        if (!hasItem(stack)) continue;
        dc.drawItem(stack, { slot.icon.left, slot.icon.top }, iconSize / 48.f);
    }

    mcBackdropDrawn = true;
}
