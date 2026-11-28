#pragma once
#include "client/feature/module/Module.h"
#include "util/LMath.h"
#include <vector>

namespace SDK {
    class ItemStackBase;
    class ScreenView;
}

// Draws durability and NBT lines for the hovered item with Latite's D2D
// overlay. The native tooltip is left exactly as the game renders it.
class ItemTooltip : public Module {
public:
    inline static ItemTooltip* instance = nullptr;

    // Vaulted: the class, settings and config stay registered so the work is
    // not lost, but every entry point returns immediately. Nothing renders.
    static constexpr bool vaulted = true;

    ItemTooltip();
    ~ItemTooltip() override;

    // Called from the getHoverName hook; a last-resort source of the hovered
    // stack when the container selected slot and GUI icons are unavailable.
    void rememberHoverName(SDK::ItemStackBase* stack, std::string const& name);

    // Called from the renderGuiItemNew hook.
    void recordRenderedItem(SDK::ItemStackBase* stack, float x, float y, float scale);

    void onDisable() override;

private:
    struct HoveredName {
        SDK::ItemStackBase* stack = nullptr;
        std::string name;
    };

    struct RenderedItem {
        SDK::ItemStackBase* stack = nullptr;
        float x = 0.f;
        float y = 0.f;
        float scale = 1.f;
    };

    void onRenderLayer(Event& ev);
    void onRenderOverlay(Event& ev);
    SDK::ItemStackBase* selectedSlotStack(SDK::ScreenView* view);
    SDK::ItemStackBase* findHoveredStack(SDK::ScreenView* view, std::vector<RenderedItem> const& frameItems,
                                         Vec2 const& cursor, float guiScale);
    std::vector<std::wstring> buildLines(SDK::ItemStackBase* stack) const;

    SDK::ItemStackBase* hoveredStack = nullptr;
    std::vector<HoveredName> hoveredNames;
    std::vector<RenderedItem> renderedItems;

    ValueType showDurability = BoolValue(true);
    ValueType showTags = BoolValue(true);
};
