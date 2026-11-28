#pragma once
#include "../../HUDModule.h"

// Shows equipped armor pieces with durability bars, plus an optional offhand
// item. The real ItemStack is passed to the game's renderer so trims and glint
// match the inventory icons.
class ArmorHUD : public HUDModule {
public:
    ArmorHUD();

    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;
    bool hasMcBackdrop() override { return true; }
    void renderMcBackdrop(MCDrawUtil& dc) override;

private:
    struct Slot {
        int armorIndex = -1; // -1 means the offhand slot
        d2d::Rect icon {};
    };

    ValueType vertical = BoolValue(false);
    ValueType showOffhand = BoolValue(true);
    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.55f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(false);
    ValueType textOutput = TextValue(L"No armor");

    std::vector<Slot> backdropSlots;
    d2d::Rect backdropBox {};
    bool mcBackdropDrawn = false;
};
