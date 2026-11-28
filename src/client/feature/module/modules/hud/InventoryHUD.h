#pragma once
#include "../../HUDModule.h"

// Shows the player's 9x3 main inventory grid with real item icons and stack
// counts. The hotbar is intentionally separate.
class InventoryHUD : public HUDModule {
public:
    InventoryHUD();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;
    bool hasMcBackdrop() override { return true; }
    void renderMcBackdrop(MCDrawUtil& dc) override;

private:
    struct Slot {
        int inventoryIndex = 0;
        d2d::Rect icon {};
    };

    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType showCounts = BoolValue(true);
    ValueType textOutput = TextValue(L"{count}");

    std::vector<Slot> backdropSlots;
    d2d::Rect backdropBox {};
    bool mcBackdropDrawn = false;
};
