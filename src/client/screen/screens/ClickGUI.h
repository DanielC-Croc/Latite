#pragma once
#include "../Screen.h"
#include "../../render/asset/Asset.h"
#include "client/screen/TextBox.h"
#include "GuiTheme.h"
#include "client/localization/LocalizeString.h"
#include "client/feature/module/Module.h"
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

class CommandShortcuts;

class ClickGUI : public Screen {
public:
    ClickGUI();

    void onRender(class Event& ev);
    void onCleanup(Event& ev);
    void onInit(Event& ev);
    void onKey(Event& ev);
    void onClick(Event& ev);

    std::string getName() override { return "ClickGUI"; }
    float drawSetting(class Setting* set, class SettingGroup* group, struct Vec2 const& pos, class D2DUtil& dc,
                      float size = 150.f, float fTextWidth = 0.21f, bool bypassClickThrough = false);

    bool shouldSelect(d2d::Rect rc, Vec2 const& pt) override;

    void drawColorPicker();

    void jumpToModule(std::string const& name) { jumpModule = name; }

    // Items are rebuilt from the registries every frame, so nothing needs rebuilding.
    void requestModuleListRebuild() {}

    void refreshLocalization() {}

protected:
    void onEnable(bool ignoreAnims) override;
    void onDisable() override;

private:
    // How the items of a single category are arranged.
    enum class GuiLayout {
        List, // one full-width row per item
        Grid, // three per row
    };

    // What a tree node shows when it is selected.
    enum class NodeKind {
        Folder,      // pure hierarchy node, holds children only
        ModuleGroup, // every module owned by one Module::Category
        ConfigGroup, // the global client settings
        HudGroup,    // HUD modules plus a shortcut to the HUD editor
        SettingGroup, // one MenuOptions page (brand, plate, colours, ...)
        Profiles,     // saved config snapshots
        Plugins,      // community plugin market
        LogFileList,  // one folder of Latite log files
    };

    struct GuiNode {
        std::string id;
        std::wstring label;
        NodeKind kind = NodeKind::Folder;
        Module::Category category = Module::GAME;
        std::string settingGroup; // used by NodeKind::SettingGroup
        std::string logFolder;    // used by NodeKind::LogFileList
        std::vector<GuiNode> children;
        bool expanded = true;
        // Sidebar row only appears while the client setting allows it.
        bool requiresNotWorkingTab = false;
    };

    struct GuiItem {
        class Module* mod = nullptr;
        class Setting* setting = nullptr;
        std::function<void()> action = nullptr;
        std::wstring label;
    };

    struct ColorPicker {
        Setting* setting = nullptr;
        StoredColor* selectedColor = nullptr;
        HSV pickerColor = {};
        float svModX = 1.f;
        float svModY = 0.f;
        float hueMod = 0.f;
        float opacityMod = 1.f;

        bool isEditingHue = false;
        bool isEditingOpacity = false;
        bool isEditingSV = false;

        bool queueClose = false;
        bool dragging = false;
        Vec2 dragOffs = {};
    } colorPicker {};

    TextBox searchTextBox {};
    TextBox profileNameBox {};
    std::vector<TextBox> pickerTextBoxes {};

    struct ProfileDialog {
        bool open = false;
        std::wstring error;
        std::wstring errorFor;
    } profileDialog;

    // Screen-space layout of the modal, cached from the last draw so the click
    // handler tests exactly the rects that were painted.
    d2d::Rect profileDialogRect {};
    d2d::Rect profileNameRect {};
    d2d::Rect profileCancelRect {};
    d2d::Rect profileCreateRect {};
    bool profileCaretFromClick = false;
    float profileCaretClickX = 0.f;
    // Saving happens on the render thread; clicks only record the request.
    bool profileCreateRequested = false;

    enum class ProfilePendingAction {
        None,
        Load,
        Delete,
    };

    struct ProfilePending {
        ProfilePendingAction action = ProfilePendingAction::None;
        std::wstring name;
        std::chrono::steady_clock::time_point at {};
    } profilePending;

    ComPtr<ID2D1Bitmap1> shadowBitmap;
    ComPtr<ID2D1Bitmap1> auxiliaryBitmap;
    ComPtr<ID2D1Effect> compositeEffect;

    d2d::Rect rect = {};
    d2d::Rect cPickerRect = {};
    d2d::Rect scrollbarTrackRect = {};
    d2d::Rect scrollbarThumbRect = {};
    std::optional<d2d::Rect> modClip = {};

    std::map<Setting*, std::shared_ptr<TextBox>> settingBoxes = {};
    std::map<Setting*, float> dropdownAnimations = {};
    // After the plus button adds a row, the next draw focuses its text box.
    Setting* shortcutCommandFocus = nullptr;

    Setting* activeSetting = nullptr;
    Setting* dropdownSetting = nullptr;
    int capturedKey = 0;
    float adaptedScale = 0.f;

    float scrollMax = 0.f;
    float scroll = 0.f;
    float lerpScroll = 0.f;
    float scrollbarDragOffset = 0.f;
    bool draggingScrollbar = false;
    std::wstring lastModuleSearch;

    // Set while drawing a setting whose condition is unmet; makes it inert.
    bool disableSettingInteraction = false;

    // Per-frame hover/description state used by drawSetting.
    float contentBottom = 0.f;
    bool rowHovered = false;
    // Per-setting 0..1 progress for the inline description reveal.
    std::map<class Setting*, float> descAnim;

    // Snapshot of the Config -> Menu settings, read once per frame so the draw
    // code does not chase ValueType variants on every line.
    struct MenuStyle {
        // Brand
        bool brandVisible = true;
        bool brandIcon = true;
        bool brandCustomFont = true;
        float brandScale = 1.f;
        float brandLetterSpacing = 4.f;
        float brandIconGap = 11.f;
        float brandOffsetX = 0.f;
        float brandOffsetY = 0.f;
        float brandTextAlpha = 0.94f;
        // Plate
        bool plateVisible = true;
        d2d::Color plateColor { 0.02f, 0.02f, 0.04f, 0.64f };
        float plateWidthScale = 1.f;
        float plateHeightScale = 1.f;
        float plateRadius = 10.f;
        float plateFeather = 3.f;
        // Colours
        d2d::Color panel;
        d2d::Color sidebar;
        d2d::Color card;
        d2d::Color outline;
        d2d::Color text;
        d2d::Color textMuted;
        // Shapes
        float panelRadius = 16.f;
        float cardRadius = 10.f;
        float controlRadius = 6.f;
        // Typography
        float typeScale = 1.f;
        bool uppercaseTitles = false;
        bool showDescriptions = true;
        // Motion
        float motionSpeed = 1.f;
        bool animatePanel = true;
        // Layout
        float sidebarWidth = 100.f;
        float density = 1.f;
    } style;

    void refreshStyle();
    [[nodiscard]] std::wstring titleCase(std::wstring const& text) const;

    // Eased control animations, keyed by the control's address.
    std::map<uintptr_t, float> toggleHoverAnim;
    std::map<uintptr_t, float> toggleKnobAnim;

    std::optional<std::string> jumpModule;

    // Market data is copied out of PluginManager::PluginInfo so this header
    // does not have to pull in the scripting headers.
    struct MarketPlugin {
        std::string id;
        std::wstring name;
        std::wstring author;
        std::wstring version;
        std::wstring desc;
        bool installed = false;
    };
    std::vector<MarketPlugin> marketPlugins;
    bool marketLoaded = false;
    // First click arms Uninstall, the second one removes the plugin.
    std::string pendingUninstallPlugin;

    // The market fetch runs on a background thread so opening the page does
    // not freeze on the network. Local installed plugins are listed first and
    // immediately; market results are merged in when they arrive.
    struct MarketFetchState {
        std::mutex mutex;
        std::vector<MarketPlugin> plugins;
        std::atomic<bool> done { false };
        std::atomic<bool> running { false };
    };
    std::shared_ptr<MarketFetchState> marketFetch;

    // Sidebar hierarchy and its persisted state.
    std::vector<GuiNode> tree;
    std::string selectedNodeId;
    std::set<std::string> expandedModules;
    std::set<std::string> expandedVisuals;
    std::set<std::string> expandedAdvanced;
    // One layout for every page: changing it anywhere changes it everywhere.
    GuiLayout globalLayout = GuiLayout::Grid;

    GuiTheme theme {};

    // Motion: hover/press interpolation per control kind, collapse animation.
    float sidebarAnim = 1.f;
    // Vertical scroll of the sidebar tree when it is taller than the panel.
    float sidebarScroll = 0.f;
    float sidebarScrollMax = 0.f;
    float panelAnim = 0.f;
    float hoverAnim = 0.f;

    // Hierarchy motion: per-node expand/collapse progress and one shared
    // selection pill that glides between sidebar rows.
    std::map<std::string, float> nodeExpandAnim;
    d2d::Rect selectionTargetRect {};
    bool selectionTargetValid = false;
    float selectionX = 0.f;
    float selectionY = 0.f;
    float selectionW = 0.f;
    float selectionH = 0.f;
    bool selectionAnimInit = false;

    // Content transition when switching nodes.
    float contentAnim = 1.f;

    // Height of a node's children as currently laid out, i.e. honouring the
    // collapsed state of nested folders instead of their full static height.
    [[nodiscard]] float subtreeHeight(GuiNode& node, float rowHeight) const;
    [[nodiscard]] float treeContentHeight(GuiNode& node, float rowHeight) const;
    static bool nodeContains(GuiNode const& node, std::string const& id);
    std::string firstVisibleLeaf(std::vector<GuiNode>& nodes);
    void redirectAfterCollapse(GuiNode const& collapsed);
    void updateSelectionAnim(float motionDt);
    void drawSelectionIndicator(D2DUtil& dc);

    // Sticky sub-group header for the grid layout.
    std::wstring stickyHeader;

    // Keyboard navigation over the sidebar leaves.
    std::vector<std::string> flatNodeIds;
    d2d::Rect sidebarPanelRect {};
    d2d::Rect sidebarToggleRect {};
    d2d::Rect contentAreaRect {};
    d2d::Rect itemsRegionRect {};

    // Layout helper: fixed reference-pixel sizes scaled once per frame.
    [[nodiscard]] float px(float reference) const { return reference * adaptedScale; }


    void updateScrollbarDrag(Vec2 const& mouse);

    void buildTree();
    GuiNode* findNode(std::vector<GuiNode>& nodes, std::string const& id);
    GuiNode* selectedNode();
    void selectNode(std::string const& id);
    bool isNodeHidden(GuiNode const& node) const;
    std::string nodeIdForCategory(Module::Category category) const;
    void rebuildFlatNodes();

    std::vector<GuiItem> itemsFor(GuiNode& node);

    void loadLayouts();
    void saveLayouts();
    GuiLayout layoutFor(std::string const& nodeId);
    void setLayout(std::string const& nodeId, GuiLayout layout);

    void renderTreeNode(D2DUtil& dc, GuiNode& node, int depth, float& y, d2d::Rect const& sidebar, float rowHeight,
                        float indent, Vec2 const& cursorPos,
                        std::optional<d2d::Rect> hitClip = std::nullopt);
    void renderLayoutSelector(D2DUtil& dc, d2d::Rect const& bounds, GuiNode& node, Vec2 const& cursorPos);
    void renderItems(D2DUtil& dc, GuiNode& node, d2d::Rect const& region, Vec2 const& cursorPos);
    void renderProfiles(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos);
    void renderLogs(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos, std::string const& folderName);
    void loadMarketPlugins();
    void startMarketFetch();
    void pollMarketFetch();
    void sortMarketPlugins();
    void renderPlugins(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos);
    void drawProfileDialog(D2DUtil& dc);
    void openProfileDialog();
    void closeProfileDialog();
    void createProfileFromDialog();
    void loadProfile(std::wstring const& name);
    void deleteProfile(std::wstring const& name);
    void clearProfilePending();
    void renderConfigItems(D2DUtil& dc, std::vector<GuiItem>& items, d2d::Rect const& region, Vec2 const& cursorPos,
                           SettingGroup& group);
    void renderEmptyState(D2DUtil& dc, d2d::Rect const& region, GuiNode& node, Vec2 const& cursorPos);
    void drawScrollbar(D2DUtil& dc, d2d::Rect const& region, Vec2 const& cursorPos);

    // Reverts one setting to its recorded default. Returns false when there is
    // nothing to restore.
    bool resetSettingToDefault(class Setting& set);

    void drawToggle(D2DUtil& dc, d2d::Rect const& rc, bool enabled, float hoverT, void const* owner);
    float drawCommandShortcutRows(D2DUtil& dc, CommandShortcuts* mod, float left, float right, float y,
                                  Vec2 const& cursorPos);
    float drawModuleCard(D2DUtil& dc, Module* mod, d2d::Rect const& tile, Vec2 const& cursorPos);
};
