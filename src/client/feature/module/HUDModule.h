#pragma once
#include "Module.h"
#include "util/DrawContext.h"
#include <chrono>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

class HUDModule : public Module {
public:
    static constexpr float min_scale = 0.f;
    static constexpr float max_scale = 4.f;

    HUDModule(std::string const& name, std::wstring const& displayName, std::wstring const& description,
              Category category, int keybind = 0, bool resizable = true)
        : Module(name, displayName, description, category, keybind, true)
        , resizable(resizable) {
        // Position and snapping are edited by dragging in the HUD editor, so they
        // are persisted but never listed in the settings panel.
        addSetting("pos", LocalizeString::get("client.hudmodule.props.pos.name"), L"<internal setting>", storedPos)
            ->visible = false;
        addSetting("snapX", LocalizeString::get("client.hudmodule.props.snapX.name"), L"<internal setting>", snappingX)
            ->visible = false;
        addSetting("snapY", LocalizeString::get("client.hudmodule.props.snapY.name"), L"<internal setting>", snappingY)
            ->visible = false;

        // Per-axis size multipliers set by dragging the HUD editor's resize
        // handle. The uniform scale is adjusted by the HUD editor's wheel, so
        // the setting stays persisted but is hidden from the settings panel.
        addSetting("sizeX", L"Size X", L"<internal setting>", sizeX)->visible = false;
        addSetting("sizeY", L"Size Y", L"<internal setting>", sizeY)->visible = false;

        if (resizable)
            addSliderSetting("scale", LocalizeString::get("client.hudmodule.props.size.name"), L"", scale,
                             FloatValue(min_scale), FloatValue(max_scale), FloatValue(0.05f))
                ->visible = false;
        addSetting("forceMinecraftRend", LocalizeString::get("client.hudmodule.props.forceMcRend.name"),
                   LocalizeString::get("client.hudmodule.props.forceMcRend.desc"), forceMCRend);
    }
    HUDModule(std::string const& name, LocalizedString const& displayName, LocalizedString const& description,
              Category category, int keybind = 0, bool resizable = true)
        : HUDModule(name, displayName.value(), description.value(), category, keybind, resizable) {
        setDisplayName(displayName);
        setDescription(description);
    }
    HUDModule(std::string const& name, LocalizedString const& displayName, std::wstring const& description,
              Category category, int keybind = 0, bool resizable = true)
        : HUDModule(name, displayName.value(), description, category, keybind, resizable) {
        setDisplayName(displayName);
    }
    HUDModule(std::string const& name, std::wstring const& displayName, LocalizedString const& description,
              Category category, int keybind = 0, bool resizable = true)
        : HUDModule(name, displayName, description.value(), category, keybind, resizable) {
        setDescription(description);
    }

    virtual ~HUDModule() = default;

    virtual void render(DrawUtil& ctx, bool isDefault, bool inEditor) = 0;
    virtual void preRender(bool mcRend, bool isDefault, bool inEditor) {};

    // Hybrid modules: the Minecraft pass draws their plate and any real game
    // textures (item icons, glint), then the D2D pass draws the text on top so
    // the custom font is preserved. Return true to opt in.
    virtual bool hasMcBackdrop() { return false; }
    virtual void renderMcBackdrop(MCDrawUtil& dc) {}

    virtual void renderSelected(DrawUtil& dc);
    virtual void renderFrame(DrawUtil& dc);
    virtual void renderPost(DrawUtil& dc);
    void afterLoadConfig() override;
    void loadStoredPosition();
    void storePos(Vec2 const& ss);
    // Fresh configs start at the default 0.5/0.5 position. Once the module has
    // rendered and its size is known, shift it so the module itself is centred
    // rather than its top-left corner.
    void applyPendingCenter();

    void setPos(Vec2 newPos) { rect.setPos(newPos); }

    [[nodiscard]] float getScale() { return std::get<FloatValue>(scale); }
    [[nodiscard]] float getScaleX() { return getScale() * std::get<FloatValue>(sizeX); }
    [[nodiscard]] float getScaleY() { return getScale() * std::get<FloatValue>(sizeY); }
    void setSizeX(float f) { std::get<FloatValue>(sizeX) = std::clamp(f, 0.1f, 8.f); }
    void setSizeY(float f) { std::get<FloatValue>(sizeY) = std::clamp(f, 0.1f, 8.f); }
    [[nodiscard]] d2d::Rect getRect();
    [[nodiscard]] d2d::Rect getRectNonScaled() { return rect; }
    [[nodiscard]] virtual bool forceMinecraftRenderer() override { return std::get<BoolValue>(forceMCRend); }
    [[nodiscard]] bool isResizable() { return resizable; }
    [[nodiscard]] bool isShowPreview() { return showPreview; }

    void setScale(float f) { std::get<FloatValue>(scale) = f; }
    void setRect(d2d::Rect const& rc) { this->rect = rc; }

protected:
    d2d::Rect rect = {};
    ValueType storedPos = Vec2Value(0.5f, 0.5f);
    bool centerPending = false;
    ValueType scale = FloatValue(1.f);
    ValueType sizeX = FloatValue(1.f);
    ValueType sizeY = FloatValue(1.f);
    ValueType forceMCRend = BoolValue(false);
    bool resizable;
    bool active = true;
    bool showPreview = true;

public:
    [[nodiscard]] virtual bool isActive() { return active; }
    virtual void loadConfig(SettingGroup& resolvedGroup) override;
    void addSyncThemeSetting();

    ValueType snappingX = SnapValue {};
    ValueType snappingY = SnapValue {};

private:
    void applyThemeToAll();
    void applyThemeTo(HUDModule& target);
    void applyThemeToTarget();
    void refreshSyncThemeTargets();
    [[nodiscard]] bool isSyncArmed();
    [[nodiscard]] bool isTargetSyncArmed();

    EnumData syncThemeTargets;
    std::vector<std::string> syncThemeTargetNames;

    bool syncArmed = false;
    std::chrono::steady_clock::time_point syncArmedAt {};
    bool targetSyncArmed = false;
    std::chrono::steady_clock::time_point targetSyncArmedAt {};
};
