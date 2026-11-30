#pragma once
#include "../Screen.h"
#include "util/LMath.h"
#include "util/DxUtil.h"
#include "client/feature/module/HUDModule.h"

class HUDEditor : public Screen {
public:
    HUDEditor();

    std::string getName() override { return "HUDEditor"; }
    void onEnable(bool ignoreAnims) override;
    void onDisable() override;

    // Draws the enabled HUD modules over the menu backdrop. ClickGUI calls this
    // after blurring the background, so the HUD stays sharp and its panel still
    // covers it.
    void renderInMenu();

private:
    void onRender(Event& ev);
    void onClick(Event& ev);
    void onRenderLayer(Event& ev);
    void onKey(Event& ev);
    void renderModules(SDK::MinecraftUIRenderContext* ctx, bool forceMinecraftOnly = false, bool forMenu = false);
    void renderModule(class HUDModule* mod, SDK::MinecraftUIRenderContext* ctx);
    void doDragging();
    void doResize(Vec2 const& cursorPos);
    d2d::Rect resizeHandleRect(class HUDModule* mod);
    void drawResizeHandle(DrawUtil& dc, class HUDModule* mod);
    void doSnapping(Vec2 const&);
    void keepModulesInBounds(Vec2 const&);

    class HUDModule* dragMod;
    class HUDModule* resizeMod;

    // Sizes captured when the resize handle was grabbed.
    Vec2 resizeStartMouse = {};
    float resizeStartWidth = 0.f;
    float resizeStartHeight = 0.f;
    float resizeNaturalWidth = 0.f;
    float resizeNaturalHeight = 0.f;
    float resizeStartSizeX = 1.f;
    float resizeStartSizeY = 1.f;

    float anim = 0.f;
    Vec2 dragOffset = {};
    std::vector<d2d::Rect> controls = {};
    // HUD rects live in GUI units (Minecraft-rendered) or raw pixels (D2D),
    // so each space remembers its own last size.
    std::optional<Vec2> lastGuiSize = std::nullopt;
    std::optional<Vec2> lastPixelSize = std::nullopt;

    struct SnapLine {
        float left, middle, right;
        d2d::Color color = d2d::Colors::WHITE;
        float thickness = 1.f;

        SnapLine(HUDModule* dragMod, float num, bool horizontal) {
            if (horizontal) {
                float height = dragMod->getRect().getHeight();
                right = num;
                left = num - height;
                middle = num - (height / 2.f);
                return;
            }
            float width = dragMod->getRect().getWidth();
            right = num;
            left = num - width;
            middle = num - (width / 2.f);
        }
    };
};
