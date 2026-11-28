#pragma once
#include "../../HUDModule.h"
#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace SDK {
    class ItemStack;
}

// Shows a small toast when new items appear in the inventory, with the item's
// icon, name and the amount gained.
class ItemNotifier : public HUDModule {
public:
    ItemNotifier();

    void onEnable() override;
    void onDisable() override;
    void render(DrawUtil& ctx, bool isDefault, bool inEditor) override;
    bool hasMcBackdrop() override { return true; }
    void renderMcBackdrop(MCDrawUtil& dc) override;

private:
    struct Toast {
        std::wstring name;
        int amount = 0;
        std::string key;
        std::chrono::steady_clock::time_point created {};
    };

    struct IconDraw {
        std::string key;
        Vec2 pos {};
        float size = 26.f;
        float opacity = 1.f;
    };

    void onUpdate(Event& ev);

    ValueType plate = BoolValue(true);
    ValueType plateColor = ColorValue(0.f, 0.f, 0.f, 1.f);
    ValueType plateOpacity = FloatValue(0.8f);
    ValueType textColor = ColorValue(1.f, 1.f, 1.f, 1.f);
    ValueType bold = BoolValue(true);
    ValueType duration = FloatValue(3.f);
    ValueType textOutput = TextValue(L"{item} x{amount}");

    std::map<std::string, int> counts;
    bool initialized = false;
    std::vector<Toast> toasts;
    std::vector<IconDraw> backdropIcons;
};
