#pragma once
#include "client/feature/module/Module.h"
#include "util/LMath.h"
#include <chrono>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace SDK {
    class ItemStackBase;
    class MinecraftUIRenderContext;
    class ScreenView;
    class TexturePtr;
}

// Shows the contents of the shulker box under the cursor as a 9x3 grid.
//
// Bedrock's ContainerScreenController stores the slot under the pointer in
// mHoveredSlotData (a SlotData: collection std::string + int index). It is the
// same record the game uses to build item hover text, so reading it needs no
// hover callback, no vtable call and no cursor/icon coordinate maths.
class ShulkerPreview : public Module {
public:
    inline static ShulkerPreview* instance = nullptr;

    ShulkerPreview();
    ~ShulkerPreview() override;

    void onDisable() override;

private:
    struct ContentItem {
        int slot = 0;
        std::string name;
        int count = 1;
    };

    // One resolved icon path per item id. A miss is remembered with its time so
    // a texture that is still loading can be retried without reloading it every
    // frame.
    struct IconEntry {
        std::string path;
        std::chrono::steady_clock::time_point failedAt {};
    };

    void onRenderLayer(Event& ev);
    void onRenderOverlay(Event& ev);

    // Locates mHoveredSlotData once per controller by its structural landmark
    // (three consecutive SlotData records, a time_point and a fourth SlotData).
    std::size_t findHoveredRecord(void* controller);
    SDK::ItemStackBase* hoveredSlotStack();
    SDK::ItemStackBase* hoveredSlotStackSafe();
    bool isShulker(SDK::ItemStackBase* stack) const;
    bool readContentsStructurally(SDK::ItemStackBase* stack, std::vector<ContentItem>& items, int& usedOffset,
                                  std::string& probe);
    std::vector<ContentItem> readContents(SDK::ItemStackBase* stack, std::wstring& emptyReason);
    bool iconTexture(SDK::MinecraftUIRenderContext& ctx, std::string const& name, SDK::TexturePtr& out);
    void drawPreview(SDK::MinecraftUIRenderContext& ctx, std::vector<ContentItem> const& items, float panelX,
                     float panelY);

    void* lastController = nullptr;
    void* offsetController = nullptr;
    std::size_t hoveredRecord = std::string::npos;

    SDK::ItemStackBase* cachedStack = nullptr;
    std::chrono::steady_clock::time_point cachedAt {};
    std::vector<ContentItem> cachedContents;
    std::wstring cachedEmptyReason;
    std::size_t lastNbtLength = 0;
    std::string lastNbt;
    int lastTagIdSlot = -1;
    int lastTagStringSlot = -1;
    int lastTagOffset = -1;
    std::string lastTagProbe;

    std::string lastScreenName;
    // Short id of the hovered shulker ("white_shulker_box"), used to tint the
    // panel with the box's own colour.
    std::string panelColour;
    std::vector<std::wstring> debugLines;
    std::chrono::steady_clock::time_point debugAt {};

    std::map<std::string, IconEntry> iconCache;
    // Ids that had no texture this frame, so the debug panel can name them.
    std::vector<std::string> missingIcons;

    ValueType showCounts = BoolValue(true);
    ValueType showDebug = BoolValue(false);
    ValueType panelScale = FloatValue(1.5f);
    ValueType panelOffsetX = FloatValue(16.f);
    ValueType panelOffsetY = FloatValue(16.f);
    ValueType background = BoolValue(true);
    ValueType bgOpacity = FloatValue(0.9f);
};
