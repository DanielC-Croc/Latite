#pragma once
#include <array>
#include <atomic>
#include <mutex>
#include <string_view>
#include "client/event/Listener.h"
#include "client/feature/setting/Setting.h"
#include <optional>
#include "misc/Timings.h"
#include "misc/Notifications.h"
#include "misc/NameTagCache.h"
#include "localization/LocalizeData.h"
#include "input/ControllerInput.h"
#include "screen/screens/MenuOptions.h"

namespace ui {
    class TextBox;
}

namespace sdk {
    class Font;
}

class Latite final : public Listener {
public:
    [[nodiscard]] static Latite& get() noexcept;

    [[nodiscard]] static class ModuleManager& getModuleManager() noexcept;
    [[nodiscard]] static class CommandManager& getCommandManager() noexcept;
    [[nodiscard]] static class ConfigManager& getConfigManager() noexcept;
    [[nodiscard]] static class ClientMessageQueue& getClientMessageQueue() noexcept;
    [[nodiscard]] static class SettingGroup& getSettings() noexcept;
    [[nodiscard]] static class LatiteHooks& getHooks() noexcept;
    [[nodiscard]] static class Eventing& getEventing() noexcept;
    [[nodiscard]] static class Renderer& getRenderer() noexcept;
    [[nodiscard]] static class ScreenManager& getScreenManager() noexcept;
    [[nodiscard]] static class Assets& getAssets() noexcept;
    [[nodiscard]] static class PluginManager& getPluginManager() noexcept;
    [[nodiscard]] static class Keyboard& getKeyboard() noexcept;
    [[nodiscard]] static class Notifications& getNotifications() noexcept;
    [[nodiscard]] ControllerInput& getControllerInput() noexcept { return controllerInput; }

    [[nodiscard]] LocalizeData& getL10nData() noexcept { return *l10nData; }
    [[nodiscard]] Timings& getTimings() noexcept { return timings; }
    [[nodiscard]] NameTagCache& getNameTagCache() noexcept { return nameTagCache; }
    [[nodiscard]] std::string getCommandPrefix() { return util::WStrToStr(std::get<TextValue>(commandPrefix).str); }
    [[nodiscard]] int getSelectedLanguage();

    void queueEject() noexcept;
    [[nodiscard]] bool isEjectQueued() const noexcept;
    [[nodiscard]] bool isEjectReadyForRenderThread() const noexcept;
    void completeEjectFromRenderThread() noexcept;
    void initialize(HINSTANCE hInst);

    void downloadChakraCore();
    void initLanguageSetting();
    void initSettings();
    void onLanguageChanged();

    void queueForUIRender(std::function<void(SDK::MinecraftUIRenderContext* ctx)> callback);
    void queueForClientThread(std::function<void()> callback);
    void queueForDXRender(std::function<void(ID2D1DeviceContext* ctx)> callback);
    void deferD2DResourceRelease(IUnknown* resource) noexcept;
    void releaseDeferredD2DResources() noexcept;

    Latite() = default;
    ~Latite() = default;

    static constexpr std::string_view version = "v2.9.1";
    static constexpr std::array<std::string_view, 1> supportedMinecraftVersions = {
        "1.26.6x",
    };

    [[nodiscard]] static constexpr bool supportsMinecraftVersion(std::string_view version) noexcept {
        for (const auto supportedVersion : supportedMinecraftVersions) {
            if (supportedVersion.size() != version.size()) {
                continue;
            }

            bool matches = true;
            for (std::size_t i = 0; i < supportedVersion.size(); ++i) {
                const auto patternCharacter = supportedVersion[i];
                const auto versionCharacter = version[i];

                if ((patternCharacter == 'x' || patternCharacter == 'X') && versionCharacter >= '0' &&
                    versionCharacter <= '9') {
                    continue;
                }

                if (patternCharacter != versionCharacter) {
                    matches = false;
                    break;
                }
            }

            if (matches) {
                return true;
            }
        }
        return false;
    }

    HINSTANCE dllInst = NULL;
    std::string gameVersion;

    [[nodiscard]] float getMenuBlur();

    void addTextBox(TextBox* box) { textBoxes.push_back(box); }

    void removeTextBox(TextBox* box) {
        for (auto it = textBoxes.begin(); it != textBoxes.end(); ++it) {
            if (*it == box) {
                textBoxes.erase(it);
                break;
            }
        }
    }

    std::vector<std::string> getLatiteUsers();

    [[nodiscard]] KeyValue getMenuKey() { return std::get<KeyValue>(menuKey); }

    [[nodiscard]] ColorValue getAccentColor() { return std::get<ColorValue>(accentColor); }

    [[nodiscard]] bool shouldForceDX11() { return std::get<BoolValue>(useDX11); }

    [[nodiscard]] bool shouldForceDisableVSync() { return std::get<BoolValue>(forceDisableVSync); }

    [[nodiscard]] bool shoulBlurHUD() { return std::get<BoolValue>(hudBlur); }

    [[nodiscard]] struct ID2D1BitmapBrush1* getHUDBlurBrush() { return hudBlurBrush.Get(); }

    [[nodiscard]] bool useMinecraftRenderer() { return std::get<BoolValue>(minecraftRenderer); }

    // Keeps enabled HUD modules on screen while the menu is open, so settings
    // and colours can be tuned with live feedback.
    [[nodiscard]] bool shouldSeeHudsInMenu() { return std::get<BoolValue>(seeHudsInMenu); }

    // Pixels added per step when resizing a HUD module in the editor.
    [[nodiscard]] float getHudResizeStep() { return std::get<FloatValue>(hudResizeStep); }

    [[nodiscard]] bool shouldRenderTextShadows() { return std::get<BoolValue>(textShadow); }

#ifdef LATITE_DEBUG
    [[nodiscard]] bool shouldRenderDebugTextRects() { return std::get<BoolValue>(debugTextRects); }
#endif

    [[nodiscard]] bool getDoSnapLines() { return std::get<BoolValue>(snapLines); }

    [[nodiscard]] SDK::Font* getFont();

    void fetchLatiteUsers();
    std::wstring GetCurrentModuleFilePath(HMODULE hModule);
    static std::string getBuildTimestamp();

    void writeServerIP();

    void initL10n();

    void loadLanguageConfig(std::shared_ptr<Setting> languageSetting);
    void loadConfig(class SettingGroup& resolvedGroup);
    [[nodiscard]] std::wstring getGuiLayouts() { return std::get<TextValue>(guiLayouts).str; }
    void setGuiLayouts(std::wstring const& value) { std::get<TextValue>(guiLayouts).str = value; }

    [[nodiscard]] bool getFuzzySearch() { return std::get<BoolValue>(fuzzySearch); }
    void setFuzzySearch(bool value) { std::get<BoolValue>(fuzzySearch) = value; }

    [[nodiscard]] bool getSidebarOpen() { return std::get<BoolValue>(sidebarOpen); }
    void setSidebarOpen(bool value) { std::get<BoolValue>(sidebarOpen) = value; }

    [[nodiscard]] std::wstring getLastNode() { return std::get<TextValue>(lastNode).str; }
    void setLastNode(std::wstring const& value) { std::get<TextValue>(lastNode).str = value; }

    [[nodiscard]] float getLastScroll() { return std::get<FloatValue>(lastScroll); }
    void setLastScroll(float value) { std::get<FloatValue>(lastScroll) = value; }

    // Menu stops movement: while a menu owns the cursor, clear all movement and
    // jump input so the player stands still.
    [[nodiscard]] bool shouldMenuStopMovement() { return std::get<BoolValue>(menuStopsMovement); }

    // Modules -> NOT WORKING is hidden until this is enabled; it is a
    // development-only view of modules that do not work.
    [[nodiscard]] bool isNotWorkingTabEnabled() { return std::get<BoolValue>(notWorkingTab); }

    static bool isMainThread() { return std::this_thread::get_id() == gameThreadId; }

private:
    std::optional<LocalizeData> l10nData;

    bool downloadingAssets = false;
    std::vector<std::string> latiteUsers;
    std::vector<std::string> latiteUsersDirty;

    std::queue<std::function<void(SDK::MinecraftUIRenderContext* ctx)>> uiRenderQueue;
    std::queue<std::function<void(ID2D1DeviceContext* ctx)>> dxRenderQueue;
    std::queue<std::function<void()>> clientThreadQueue;
    std::mutex deferredD2DReleaseMutex;
    std::vector<IUnknown*> deferredD2DReleases;

    Timings timings {};
    NameTagCache nameTagCache;
    ControllerInput controllerInput;
    inline static std::optional<std::thread::id> gameThreadId;

    ValueType commandPrefix = TextValue(L".");
    ValueType menuKey = KeyValue('M');
    ValueType ejectKey = KeyValue(VK_END);
    ValueType hudBlur = BoolValue(false);
    ValueType hudBlurIntensity = FloatValue(10.f);
    // TODO: add disabled settings, for people who already only support dx11, gray it out
    ValueType useDX11 = BoolValue(false);
    ValueType seeHudsInMenu = BoolValue(true);
    ValueType hudResizeStep = FloatValue(10.f);
    ValueType forceDisableVSync = BoolValue(false);
    ValueType menuBlur = FloatValue(20.f);
    ValueType accentColor = ColorValue(static_cast<float>(0x32) / 255.f, static_cast<float>(0x39) / 255.f,
                                       static_cast<float>(0x76) / 255.f);
    ValueType minecraftRenderer = BoolValue(false);
    ValueType textShadow = BoolValue(true);
#ifdef LATITE_DEBUG
    ValueType debugTextRects = BoolValue(false);
#endif
    ValueType centerCursorMenus = BoolValue(false);
    ValueType snapLines = BoolValue(true);
    ValueType secondaryFont = TextValue(L"Segoe UI");
    ValueType guiLayouts = TextValue(L"");
    ValueType fuzzySearch = BoolValue(false);
    ValueType sidebarOpen = BoolValue(true);
    ValueType menuStopsMovement = BoolValue(true);
    ValueType notWorkingTab = BoolValue(false);
    ValueType restoreDefaultsValue = ActionValue {};
    ValueType lastNode = TextValue(L"");
    ValueType lastScroll = FloatValue(0.f);
    std::shared_ptr<class Setting> restoreDefaultsSetting;

    // "Restore default" is a two-step action: the first click arms it, the
    // second within a few seconds performs the reset.
    bool restoreDefaultsArmed = false;
    std::chrono::steady_clock::time_point restoreDefaultsArmedAt;

public:
    // Appearance options for the menu itself, edited from Config -> Menu.
    MenuOptions menu;
    [[nodiscard]] bool isRestoreDefaultsArmed() {
        // The confirmation lapses, so a stray second click much later cannot
        // wipe the config.
        if (restoreDefaultsArmed && std::chrono::steady_clock::now() - restoreDefaultsArmedAt > std::chrono::seconds(6)) {
            restoreDefaultsArmed = false;
        }
        return restoreDefaultsArmed;
    }
    [[nodiscard]] bool isRestoreDefaultsSetting(class Setting* set) const {
        return restoreDefaultsSetting.get() == set;
    }
    void armRestoreDefaults();
    void cancelRestoreDefaults();

    // Resets every client setting and module setting to its default and saves.
    void restoreDefaults();

private:

    EnumData mcRendFont;
    EnumData clientLanguage;

    std::vector<TextBox*> textBoxes;
    ComPtr<struct ID2D1Bitmap1> hudBlurBitmap;
    ComPtr<struct ID2D1BitmapBrush1> hudBlurBrush;
    ComPtr<struct ID2D1Effect> gaussianBlurEffect;

    void threadsafeInit();
    void patchKey();

    void onUpdate(class Event& ev);
    void onKey(class Event& ev);
    void onClick(class Event& ev);
    void onChar(class Event& ev);
    void onRendererInit(class Event& ev);
    void onRendererCleanup(class Event& ev);
    void onFocusLost(class Event& ev);
    void onSuspended(class Event& ev);
    void onLeaveGame(class Event& ev);
    void onRenderLayer(class Event& ev);
    void onRenderOverlay(class Event& ev);
    void onPacketReceive(class Event& ev);
    void onMouseRelease(class Event& ev);

    std::atomic_bool shouldEject = false;
    std::atomic_bool mainThreadEjectCleanupComplete = false;
    std::atomic_bool unloadStarted = false;
    bool hasInit = false;
};
