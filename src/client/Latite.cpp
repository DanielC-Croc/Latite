#include "pch.h"
// LatiteRecode.cpp : Defines the entry point for the application.
//
#include <cstdint>

#include "Latite.h"
#include "BuildTimestamp.h"
#include "localization/LocalizeString.h"

#include "client/screen/TextBox.h"

#include "feature/module/ModuleManager.h"
#include "feature/command/CommandManager.h"
#include "feature/command/ChatSuggestions.h"
#include "script/PluginManager.h"

#include "config/ConfigManager.h"
#include "misc/ClientMessageQueue.h"
#include "misc/InFlight.h"
#include "misc/TempStorage.h"
#include "input/Keyboard.h"
#include "memory/hook/Hooks.h"
#include "event/Eventing.h"
#include "event/events/KeyUpdateEvent.h"
#include "event/events/RendererInitEvent.h"
#include "event/events/RendererCleanupEvent.h"
#include "event/events/FocusLostEvent.h"
#include "event/events/AppSuspendedEvent.h"
#include "event/events/UpdateEvent.h"
#include "event/events/CharEvent.h"
#include "event/events/ClickEvent.h"
#include "event/events/BobMovementEvent.h"
#include "event/events/LeaveGameEvent.h"

#include "mc/Addresses.h"

#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/game/MinecraftGame.h"
#include "mc/common/client/game/FontRepository.h"
#include "util/HttpClient.h"

#include <mc/common/client/gui/ScreenView.h>
#include <mc/common/client/gui/controls/VisualTree.h>
#include <mc/common/client/gui/controls/UIControl.h>

#include "event/events/MouseReleaseEvent.h"
#include "mc/common/client/game/GameCore.h"

#include "render/Renderer.h"
#include "screen/ScreenManager.h"
#include "screen/screens/GuiTheme.h"
#include "render/asset/Assets.h"
#include "resource/Resource.h"
#include "util/GameAllocator.h"

using namespace std;

namespace {
    alignas(Eventing) char eventing[sizeof(Eventing)] = {};
    alignas(Latite) char latiteBuf[sizeof(Latite)] = {};
    alignas(Renderer) char rendererBuf[sizeof(Renderer)] = {};
    alignas(ModuleManager) char mmgrBuf[sizeof(ModuleManager)] = {};
    alignas(ClientMessageQueue) char messageSinkBuf[sizeof(ClientMessageQueue)] = {};
    alignas(CommandManager) char commandMgrBuf[sizeof(CommandManager)] = {};
    alignas(ConfigManager) char configMgrBuf[sizeof(ConfigManager)] = {};
    alignas(SettingGroup) char mainSettingGroup[sizeof(SettingGroup)] = {};
    alignas(LatiteHooks) char hooks[sizeof(LatiteHooks)] = {};
    alignas(ScreenManager) char scnMgrBuf[sizeof(ScreenManager)] = {};
    alignas(ChatSuggestions) char chatSuggestionsBuf[sizeof(ChatSuggestions)] = {};
    alignas(Assets) char assetsBuf[sizeof(Assets)] = {};
    alignas(PluginManager) char scriptMgrBuf[sizeof(PluginManager)] = {};
    alignas(Keyboard) char keyboardBuf[sizeof(Keyboard)] = {};
    alignas(Notifications) char notificaitonsBuf[sizeof(Notifications)] = {};

    bool hasInjected = false;

    struct DllMainCall {
        HINSTANCE hinstDLL;
        DWORD fdwReason;
        LPVOID reserved;
    };

    DWORD WINAPI ejectThread(LPVOID module) {
        std::this_thread::sleep_for(250ms);

        // Detached plugin/market threads and in-flight events or frames run
        // code from this DLL. Unmapping it underneath them crashes the game,
        // so wait for everything to drain first. If something is stuck, keep
        // the DLL loaded: the client is already inert (hooks disabled and
        // renderer shut down), so this is a safe no-op rather than a crash.
        for (int i = 0; i < 100 && !inflight::idle(); ++i) {
            std::this_thread::sleep_for(50ms);
        }

        if (!inflight::idle()) {
            Logger::Warn("Not unloading Latite: background client work is still running.");
            return 0;
        }

        std::this_thread::sleep_for(100ms);
        FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
    }

    void centerCursorInGameWindow() {
        auto* gameCore = SDK::GameCore::get();
        if (!gameCore || !gameCore->hwnd) return;

        RECT clientRect {};
        if (!GetClientRect(gameCore->hwnd, &clientRect)) return;

        POINT center {
            (clientRect.left + clientRect.right) / 2,
            (clientRect.top + clientRect.bottom) / 2,
        };
        if (!ClientToScreen(gameCore->hwnd, &center)) return;

        SetCursorPos(center.x, center.y);
    }

}

#define MVSIG(...) \
    ([]() -> std::pair<SigImpl*, SigImpl*> {\
/*if (SDK::internalVers == SDK::VLATEST) */return {&Signatures::__VA_ARGS__, &Signatures::__VA_ARGS__}; }\
/*if (SDK::internalVers == SDK::V1_20_40) { return {&Signatures_1_20_40::__VA_ARGS__, &Signatures::__VA_ARGS__}; }*/ \
/*if (SDK::internalVers == SDK::V1_20_30) { return {&Signatures_1_20_30::__VA_ARGS__, &Signatures::__VA_ARGS__}; }*/ \
/*if (SDK::internalVers == SDK::V1_19_51) { return {&Signatures_1_19_51::__VA_ARGS__, &Signatures::__VA_ARGS__}; }*/ \
/*return {&Signatures_1_18_12::__VA_ARGS__, &Signatures::__VA_ARGS__}; }*/\
)()

#define LATITE_EXPORT extern "C" __declspec(dllexport)

LATITE_EXPORT const char* LatiteGetDllVersion() noexcept {
    return Latite::version.data();
}

LATITE_EXPORT uint32_t LatiteGetSupportedMinecraftVersionCount() noexcept {
    return Latite::supportedMinecraftVersions.size();
}

LATITE_EXPORT const char* LatiteGetSupportedMinecraftVersion(uint32_t index) noexcept {
    if (index >= Latite::supportedMinecraftVersions.size()) {
        return nullptr;
    }

    return Latite::supportedMinecraftVersions[index].data();
}

DWORD __stdcall startThreadImpl(HINSTANCE dll) {
    BEGIN_ERROR_HANDLER
    // Needed for Logger
    new (messageSinkBuf) ClientMessageQueue;
    new (eventing) Eventing();
    new (latiteBuf) Latite;
    new (notificaitonsBuf) Notifications;

    std::filesystem::create_directory(util::GetLatitePath());
    std::filesystem::create_directory(util::GetLatitePath() / "Assets");
    LatiteTemp::cleanup();
    Logger::Setup();

#ifdef LATITE_CRASH_REPORTING
    DebugExceptionHandler::Install();
#endif

#if defined(LATITE_NIGHTLY)
    Logger::Info("Latite Client [NIGHTLY] {}", Latite::version);
#elif defined(LATITE_DEBUG)
    Logger::Info("Latite Client [DEBUG] {}", Latite::version);
#else
    Logger::Info("Latite Client {}", Latite::version);
#endif

    char path[MAX_PATH] {};
    GetModuleFileNameA(nullptr, path, MAX_PATH);

    DWORD handle;
    DWORD size = GetFileVersionInfoSizeA(path, &handle);

    if (size == 0) {
        Logger::Fatal("Failed to get file version size");
    }

    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoA(path, handle, size, data.data())) {
        Logger::Fatal("Failed to get file version");
    }

    VS_FIXEDFILEINFO* fileInfo = nullptr;
    UINT len = 0;

    if (VerQueryValueA(data.data(), "\\", reinterpret_cast<LPVOID*>(&fileInfo), &len)) {
        const auto major = HIWORD(fileInfo->dwFileVersionMS);
        const auto minor = LOWORD(fileInfo->dwFileVersionMS);
        const auto build = HIWORD(fileInfo->dwFileVersionLS);

        Latite::get().gameVersion = std::format("{}.{}.{}", major, minor, build);
    }

    Logger::Info("Minecraft {}", Latite::get().gameVersion);
    Logger::Info("Using {} memory allocator", GameAllocator::backendName());
    if (util::IsRunningUnderWine()) Logger::Info("Running under Wine");

    Logger::Info("Loading assets");
    Latite::get().dllInst = dll;
    // ... init assets
    Latite::get().initL10n();

    Logger::Info("Resolving signatures..");

    int sigCount = 0;
    int deadCount = 0;

    if (Latite::supportsMinecraftVersion(Latite::get().gameVersion)) {
        // not needed as it will always just be latest
        // SDK::internalVers = vers;
    } else {
        std::stringstream ss;
        ss << "Latite Client does not support your version: " << Latite::get().gameVersion
           << ". Latite only supports the following versions:\n\n";

        for (const auto key : Latite::supportedMinecraftVersions) {
            ss << key << "\n";
        }

        Logger::Warn(ss.str());
    }

    std::vector<std::pair<SigImpl*, SigImpl*>> sigList = {
        MVSIG(MainWindow__windowProcCallback),
        MVSIG(LevelRenderer_renderLevel),
        MVSIG(Options_getGamma),
        MVSIG(Options_getPerspective),
        MVSIG(Options_setPerspective),
        MVSIG(Options_getHideHand),
        MVSIG(ClientInstance_grabCursor),
        MVSIG(ClientInstance_releaseCursor),
        MVSIG(MultiPlayerLevel__subTick),
        MVSIG(ChatScreenController_sendChatMessage),
        MVSIG(Mouse_processInputQueue),
        MVSIG(MinecraftGame_onDeviceLost),
        MVSIG(RenderController_getOverlayColor),
        MVSIG(ScreenView_setupAndRender),
        MVSIG(MinecraftGame__update),
        MVSIG(AppPlatform_GameCorePC_pickImage),
        MVSIG(GpuInfo),
        MVSIG(RakPeer_GetAveragePing),
        MVSIG(ClientInputUpdateSystemInternal_tickUpdateClientInput),
        MVSIG(LocalPlayer_applyTurnDelta),
        MVSIG(ItemStackBase_getHoverName),
        MVSIG(I18n_getI18n),
        MVSIG(ItemStackVtable),
        MVSIG(ItemStackBase_destructor),
        MVSIG(Vtable::Level),
        MVSIG(Tessellator_begin),
        MVSIG(Tessellator_vertex),
        MVSIG(MeshHelpers_renderMeshImmediately),
        MVSIG(BaseActorRenderContext_BaseActorRenderContext),
        MVSIG(ItemRenderer_renderGuiItemNew),
        MVSIG(ActorRenderDispatcher_render),
        MVSIG(MolangVariable__findOrAddVariableIndex),
        MVSIG(MolangVariableMap__getOrAddMolangVariable),
        MVSIG(LevelRendererPlayer_renderOutlineSelection),
        MVSIG(Dimension_getSkyColor),
        MVSIG(Dimension_getTimeOfDay),
        MVSIG(Dimension_tick),
        MVSIG(Misc::thirdPersonNametag),
        MVSIG(ItemStackBase_getDamageValue),
        MVSIG(MinecraftPackets_createPacket),
        MVSIG(Actor_attack),
        MVSIG(Actor_getNameTag),
        MVSIG(Actor_setNameTag),
        MVSIG(GuiMessageVector_emplaceBack),
        MVSIG(_updatePlayer),
        MVSIG(GameArguments__onUri),
        MVSIG(RenderMaterialGroup__common),
        MVSIG(GuiData_displayClientMessage),
        MVSIG(ClientInstanceScreenModel_forwardSoundSubtitle),
        MVSIG(BaseActorRenderer_renderText),
        MVSIG(AppPlatformGDK_releaseMouse),
        MVSIG(Misc::Platform_GameCore),
        MVSIG(Misc::mouseDevice),
    };

    new (configMgrBuf) ConfigManager();
    if (!Latite::getConfigManager().loadMaster()) {
        Logger::Fatal("Could not load master config!");
    } else {
        Logger::Info("Loaded master config");
    }
    new (mainSettingGroup) SettingGroup("global");

    // The Language setting is a special case because we need it to apply names to other global settings.
    Latite::get().initLanguageSetting();
    Latite::getConfigManager().applyLanguageConfig("language");

    Latite::get().initSettings();
    Latite::getConfigManager().applyGlobalConfig();

    new (mmgrBuf) ModuleManager;
    new (commandMgrBuf) CommandManager;
    new (scnMgrBuf) ScreenManager(); // needs to be initialized before renderer
    new (chatSuggestionsBuf) ChatSuggestions();

    new (scriptMgrBuf) PluginManager();
    new (rendererBuf) Renderer();
    new (assetsBuf) Assets();

    for (auto& entry : sigList) {
        if (!entry.first->mod) continue;
        auto res = entry.first->resolve();
        if (!res) {
#if LATITE_DEBUG
            Logger::Warn("Signature {} failed to resolve!", entry.first->name);
#endif
            deadCount++;
        } else {
            entry.second->result = entry.first->result;
            entry.second->scan_result = entry.first->scan_result;
            sigCount++;
        }
    }
#if LATITE_DEBUG
    Logger::Info("Resolved {} signatures ({} dead)", sigCount, deadCount);
#endif

    MH_Initialize();
    new (hooks) LatiteHooks();

    new (keyboardBuf) Keyboard();

    Logger::Info("Waiting for game to load..");

    while (!SDK::ClientInstance::get()) {
        std::this_thread::sleep_for(10ms);
    }

    Latite::get().initialize(dll);

    Logger::Info("Initialized Latite Client");
    return 0ul;
    END_ERROR_HANDLER
}

DWORD __stdcall startThread(LPVOID context) {
#ifdef LATITE_CRASH_REPORTING
    return static_cast<DWORD>(DebugExceptionHandler::RunWithSehGuard(
        [](void* param) -> std::uintptr_t {
            return startThreadImpl(static_cast<HINSTANCE>(param));
        },
        context, "Caught SEH exception in Latite startup thread"));
#else
    return startThreadImpl(static_cast<HINSTANCE>(context));
#endif
}

BOOL WINAPI DllMainImpl(HINSTANCE hinstDLL, // handle to DLL module
                        DWORD fdwReason,    // reason for calling function
                        LPVOID reserved)    // reserved
{
    BEGIN_ERROR_HANDLER
    if (GetModuleHandleA("Minecraft.Windows.exe") != GetModuleHandleA(NULL)) return TRUE;

    if (fdwReason == DLL_PROCESS_ATTACH) {
        hasInjected = true;

        DisableThreadLibraryCalls(hinstDLL);
        CloseHandle(CreateThread(nullptr, 0, startThread, hinstDLL, 0, nullptr));
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        // Do no teardown here. When the game exits, this runs under the loader
        // lock after the other threads have been terminated; disabling MinHook,
        // releasing D3D objects or destroying the client singletons can block
        // on a thread or lock that will never run again, which froze Minecraft
        // on quit. The OS reclaims the process memory anyway. Eject already
        // does the real cleanup and unmaps this DLL through
        // FreeLibraryAndExitThread, which arrives here with reserved != null.
        hasInjected = false;
        return TRUE;
    }
    return TRUE; // Successful DLL_PROCESS_ATTACH.
    END_ERROR_HANDLER
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, // handle to DLL module
                    DWORD fdwReason,    // reason for calling function
                    LPVOID reserved)    // reserved
{
#ifdef LATITE_CRASH_REPORTING
    DllMainCall call { hinstDLL, fdwReason, reserved };
    return static_cast<BOOL>(DebugExceptionHandler::RunWithSehGuard(
        [](void* context) -> std::uintptr_t {
            auto* call = static_cast<DllMainCall*>(context);
            return DllMainImpl(call->hinstDLL, call->fdwReason, call->reserved);
        },
        &call, "Caught SEH exception in Latite DllMain"));
#else
    return DllMainImpl(hinstDLL, fdwReason, reserved);
#endif
}

Latite& Latite::get() noexcept {
    return *std::launder(reinterpret_cast<Latite*>(latiteBuf));
}

ModuleManager& Latite::getModuleManager() noexcept {
    return *std::launder(reinterpret_cast<ModuleManager*>(mmgrBuf));
}

CommandManager& Latite::getCommandManager() noexcept {
    return *std::launder(reinterpret_cast<CommandManager*>(commandMgrBuf));
}

ConfigManager& Latite::getConfigManager() noexcept {
    return *std::launder(reinterpret_cast<ConfigManager*>(configMgrBuf));
}

ClientMessageQueue& Latite::getClientMessageQueue() noexcept {
    return *std::launder(reinterpret_cast<ClientMessageQueue*>(messageSinkBuf));
}

SettingGroup& Latite::getSettings() noexcept {
    return *std::launder(reinterpret_cast<SettingGroup*>(mainSettingGroup));
}

LatiteHooks& Latite::getHooks() noexcept {
    return *std::launder(reinterpret_cast<LatiteHooks*>(hooks));
}

Eventing& Latite::getEventing() noexcept {
    return *std::launder(reinterpret_cast<Eventing*>(eventing));
}

Renderer& Latite::getRenderer() noexcept {
    return *std::launder(reinterpret_cast<Renderer*>(rendererBuf));
}

ScreenManager& Latite::getScreenManager() noexcept {
    return *std::launder(reinterpret_cast<ScreenManager*>(scnMgrBuf));
}

Assets& Latite::getAssets() noexcept {
    return *std::launder(reinterpret_cast<Assets*>(assetsBuf));
}

PluginManager& Latite::getPluginManager() noexcept {
    return *std::launder(reinterpret_cast<PluginManager*>(scriptMgrBuf));
}

Keyboard& Latite::getKeyboard() noexcept {
    return *std::launder(reinterpret_cast<Keyboard*>(keyboardBuf));
}

Notifications& Latite::getNotifications() noexcept {
    return *std::launder(reinterpret_cast<Notifications*>(notificaitonsBuf));
}

float Latite::getMenuBlur() {
    return std::get<FloatValue>(this->menuBlur);
}

std::vector<std::string> Latite::getLatiteUsers() {
    return latiteUsers;
}

int Latite::getSelectedLanguage() {
    if (!l10nData) return 0;
    return l10nData->resolveLanguageSetting(clientLanguage.getSelectedKey());
}

void Latite::queueEject() noexcept {
    SetWindowTextW(SDK::GameCore::get()->hwnd, L"Minecraft");
    if (this->shouldEject.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
}

bool Latite::isEjectQueued() const noexcept {
    return this->shouldEject.load(std::memory_order_acquire);
}

bool Latite::isEjectReadyForRenderThread() const noexcept {
    return this->shouldEject.load(std::memory_order_acquire) &&
           this->mainThreadEjectCleanupComplete.load(std::memory_order_acquire);
}

void Latite::completeEjectFromRenderThread() noexcept {
    if (!this->isEjectReadyForRenderThread()) {
        return;
    }

    if (Latite::getRenderer().hasInitialized()) {
        this->releaseDeferredD2DResources();
        Latite::getAssets().unloadAll();
        Latite::getRenderer().shutdownForEject();
    }

    Latite::getHooks().disable();

    if (!this->unloadStarted.exchange(true, std::memory_order_acq_rel)) {
        CloseHandle(CreateThread(nullptr, 0, ejectThread, dllInst, 0, nullptr));
    }
}

SDK::Font* Latite::getFont() {
    switch (this->mcRendFont.getSelectedKey()) {
    case 0:
        return SDK::ClientInstance::get()->minecraftGame->getFontRepository()->getMinecraftFont();
    case 1:
        return SDK::ClientInstance::get()->minecraftGame->getFontRepository()->getSmoothFont();
    default:
        Logger::Fatal("Unknown font selected: {}", this->mcRendFont.getSelectedKey());
        throw std::runtime_error("Unknown font");
    }
}

void Latite::initialize(HINSTANCE hInst) {
    this->dllInst = hInst;

    if (!controllerInput.start()) {
        Logger::Warn("Controller keybind input could not be initialized.");
    }

    Latite::getPluginManager().init();
    Logger::Info("Script manager initialized.");

    Latite::getEventing().listen<UpdateEvent, &Latite::onUpdate>(this, 2);
    Latite::getEventing().listen<KeyUpdateEvent, &Latite::onKey>(this, 2);
    Latite::getEventing().listen<RendererInitEvent, &Latite::onRendererInit>(this, 2);
    Latite::getEventing().listen<RendererCleanupEvent, &Latite::onRendererCleanup>(this, 2);
    Latite::getEventing().listen<AppSuspendedEvent, &Latite::onSuspended>(this, 2);
    Latite::getEventing().listen<CharEvent, &Latite::onChar>(this, 2);
    Latite::getEventing().listen<ClickEvent, &Latite::onClick>(this, 2);
    Latite::getEventing().listen<LeaveGameEvent, &Latite::onLeaveGame>(this, 2);
    Latite::getEventing().listen<RenderLayerEvent, &Latite::onRenderLayer>(this, 2);
    Latite::getEventing().listen<RenderOverlayEvent, &Latite::onRenderOverlay>(this, 2);
    Latite::getEventing().listen<MouseReleaseEvent, &Latite::onMouseRelease>(this, 2);

    Logger::Info("Initialized Hooks");
    getHooks().enable();
    Logger::Info("Enabled Hooks");

    // doesn't work, maybe it's stored somewhere else too
    // if (SDK::internalVers < SDK::V1_20) {
    //    patchKey();
    //}
}

void Latite::threadsafeInit() {
    this->gameThreadId = std::this_thread::get_id();
    // TODO: latite beta only
    // if (SDK::ClientInstance::get()->minecraftGame->xuid.size() > 0) wnd->postXUID();

    std::string vstr(this->version);

#if defined(LATITE_NIGHTLY)
    auto ws = util::StrToWStr("Latite Client [NIGHTLY] " + gameVersion + " " + vstr + "/" + getBuildTimestamp());
#elif defined(LATITE_DEBUG)
    auto ws = util::StrToWStr("Latite Client [DEBUG] " + gameVersion + " " + vstr + "/" + getBuildTimestamp());
#else
    auto ws = util::StrToWStr("Latite Client " + vstr);
#endif

    SetWindowTextW(SDK::GameCore::get()->hwnd, ws.c_str());
    Latite::getPluginManager().loadPrerunScripts();
    Logger::Info("Loaded startup scripts");

    Latite::getConfigManager().applyModuleConfig();

    Latite::getRenderer().setShouldInit();

    Latite::getCommandManager().prefix = Latite::get().getCommandPrefix();
    Latite::getNotifications().push(LocalizeString::get("client.intro.welcome"));
    Latite::getNotifications().push(
        util::FormatWString(LocalizeString::get("client.intro.menubutton"),
                            { util::StrToWStr(util::KeyToString(Latite::get().getMenuKey().value)) }));
}

std::string Latite::getBuildTimestamp() {
#if defined(LATITE_BUILD_TIMESTAMP)
    return LATITE_BUILD_TIMESTAMP;
#else
    return LatiteBuild::getTimestamp();
#endif
}

std::wstring Latite::GetCurrentModuleFilePath(HMODULE hModule) {
    std::vector<wchar_t> buffer(MAX_PATH);

    DWORD result = GetModuleFileNameW(hModule, buffer.data(), static_cast<DWORD>(buffer.size()));

    if (result > 0 && result < buffer.size()) {
        return std::wstring(buffer.data());
    } else if (result >= buffer.size()) {
        buffer.resize(result + 1);
        result = GetModuleFileNameW(hModule, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (result > 0 && result < buffer.size()) {
            return std::wstring(buffer.data());
        }
    }

    return std::wstring(L"couldn't get file path");
}

void Latite::initSettings() {
    {
        auto set = std::make_shared<Setting>("menuKey", LocalizeString::get("client.settings.menuKey.name"),
                                             LocalizeString::get("client.settings.menuKey.desc"));
        set->value = &this->menuKey;
        set->callback = [this](Setting& set) {
            Latite::getScreenManager().get<ClickGUI>().key = this->getMenuKey();
        };
        this->getSettings().addSetting(set);
    }
    {
        auto set = std::make_shared<Setting>("ejectKey", LocalizeString::get("client.settings.ejectKey.name"),
                                             LocalizeString::get("client.settings.ejectKey.desc"));
        set->value = &this->ejectKey;
        this->getSettings().addSetting(set);
    }
    {
        auto set = std::make_shared<Setting>("useDX11", LocalizeString::get("client.settings.useDX11.name"),
                                             LocalizeString::get("client.settings.useDX11.desc"));
        set->value = &this->useDX11;
        this->getSettings().addSetting(set);
    }
    {
        auto set = std::make_shared<Setting>("forceDisableVSync",
                                             LocalizeString::get("client.settings.forceDisableVSync.name"),
                                             LocalizeString::get("client.settings.forceDisableVSync.desc"));
        set->value = &this->forceDisableVSync;
        this->getSettings().addSetting(set);
    }
    {
        auto set = std::make_shared<Setting>("commandPrefix", LocalizeString::get("client.settings.commandPrefix.name"),
                                             LocalizeString::get("client.settings.commandPrefix.desc"));
        set->value = &this->commandPrefix;
        set->visible = false;
        this->getSettings().addSetting(set);
    }
    {
        auto set = std::make_shared<Setting>("menuIntensity", LocalizeString::get("client.settings.menuIntensity.name"),
                                             LocalizeString::get("client.settings.menuIntensity.desc"));
        set->value = &this->menuBlur;
        set->min = FloatValue(0.f);
        set->max = FloatValue(30.f);
        set->interval = FloatValue(1.f);
        this->getSettings().addSetting(set);
    }
    {
        auto set = std::make_shared<Setting>("accentColor", LocalizeString::get("client.settings.accentColor.name"),
                                             LocalizeString::get("client.settings.accentColor.desc"));
        set->value = &this->accentColor;
        set->defaultValue = ColorValue(static_cast<float>(0x32) / 255.f, static_cast<float>(0x39) / 255.f,
                                       static_cast<float>(0x76) / 255.f);
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("seeHudsInMenu", L"See Huds in Menu",
                                             L"Keep enabled HUD modules visible while the menu is open.");
        set->value = &this->seeHudsInMenu;
        set->defaultValue = BoolValue(true);
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("hudResizeStep", L"HUD resize step",
                                             L"Pixels the HUD editor's resize handle adds per step.");
        set->value = &this->hudResizeStep;
        set->min = FloatValue(1.f);
        set->max = FloatValue(50.f);
        set->interval = FloatValue(1.f);
        set->defaultValue = FloatValue(10.f);
        this->getSettings().addSetting(set);
    }

    {
        // Internal: remembers the last selected sidebar node and its scroll.
        auto set = std::make_shared<Setting>("lastNode", L"Last Node", L"<internal setting>");
        set->value = &this->lastNode;
        set->visible = false;
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("lastScroll", L"Last Scroll", L"<internal setting>");
        set->value = &this->lastScroll;
        set->min = FloatValue(0.f);
        set->max = FloatValue(100000.f);
        set->visible = false;
        this->getSettings().addSetting(set);
    }

    // Grouped because Minecraft text shadows only take effect with the
    // Minecraft renderer, so the second toggle is disabled without it.
    {
        auto set = std::make_shared<Setting>("minecraftRenderer",
                                             LocalizeString::get("client.settings.minecraftRenderer.name"),
                                             LocalizeString::get("client.settings.minecraftRenderer.desc"));
        set->value = &this->minecraftRenderer;
        set->group = "renderer";
        this->getSettings().addSetting(set);
    }

    {
        Setting::Condition condition("minecraftRenderer");
        condition.hideWhenUnmet = false;

        auto set = std::make_shared<Setting>("textShadow", LocalizeString::get("client.settings.textShadow.name"),
                                             LocalizeString::get("client.settings.textShadow.desc"), condition);
        set->value = &this->textShadow;
        set->group = "renderer";
        this->getSettings().addSetting(set);
    }

#ifdef LATITE_DEBUG
    {
        auto set = std::make_shared<Setting>("debugTextRects", L"Debug Text Rects",
                                             L"Draw text bounds and highlight likely text overflow.");
        set->value = &this->debugTextRects;
        this->getSettings().addSetting(set);
    }
#endif

    {
        auto set =
            std::make_shared<Setting>("mcRendererFont", LocalizeString::get("client.settings.mcRendererFont.name"),
                                      LocalizeString::get("client.settings.mcRendererFont.desc"));
        set->enumData = &this->mcRendFont;
        set->value = set->enumData->getValue();
        set->enumData->addEntry({ 0, LocalizeString::get("client.settings.mcRendererFont.default.name"),
                                  LocalizeString::get("client.settings.mcRendererFont.default.desc") });
        set->enumData->addEntry({ 1, LocalizeString::get("client.settings.mcRendererFont.notoSans.name"),
                                  LocalizeString::get("client.settings.mcRendererFont.notoSans.desc") });
        this->getSettings().addSetting(set);
    }

    {
        // auto set = std::make_shared<Setting>("broadcastClientUsage", "Latite Client Presence", "If you leave this on,
        // others with Latite will see that you are using Latite and you will see other people who use Latite.");
        // set->value = &this->broadcastUsage;
        // this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>(""
                                             "centerCursor",
                                             LocalizeString::get("client.settings.centerCursor.name"),
                                             LocalizeString::get("client.settings.centerCursor.desc"));
        set->value = &this->centerCursorMenus;
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("snapLines", LocalizeString::get("client.settings.snapLines.name"),
                                             LocalizeString::get("client.settings.snapLines.desc"));
        set->value = &this->snapLines;
        set->defaultValue = BoolValue(true);
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("menuStopsMovement",
                                             LocalizeString::get("client.settings.menuStopsMovement.name"),
                                             LocalizeString::get("client.settings.menuStopsMovement.desc"));
        set->value = &this->menuStopsMovement;
        set->defaultValue = BoolValue(true);
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("notWorkingTab",
                                             LocalizeString::get("client.settings.notWorkingTab.name"),
                                             LocalizeString::get("client.settings.notWorkingTab.desc"));
        set->value = &this->notWorkingTab;
        set->defaultValue = BoolValue(false);
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("restoreDefaults", L"Restore Default",
                                             L"Resets every client setting and module setting to its default.");
        set->value = &this->restoreDefaultsValue;
        set->action = [this]() {
            if (restoreDefaultsArmed) {
                restoreDefaults();
            } else {
                armRestoreDefaults();
            }
        };
        this->restoreDefaultsSetting = set;
        this->getSettings().addSetting(set);
    }

    {
        // Internal: serialized per-category layout modes for the ClickGUI sidebar.
        auto set = std::make_shared<Setting>("guiLayouts", L"GUI Layouts", L"<internal setting>");
        set->value = &this->guiLayouts;
        set->visible = false;
        this->getSettings().addSetting(set);
    }

    {
        auto set = std::make_shared<Setting>("fuzzySearch", L"Fuzzy Search", L"<internal setting>");
        set->value = &this->fuzzySearch;
        set->visible = false;
        this->getSettings().addSetting(set);
    }

    {
        // Internal: remembers whether the sidebar is expanded in the ClickGUI.
        auto set = std::make_shared<Setting>("sidebarOpen", L"Sidebar Open", L"<internal setting>");
        set->value = &this->sidebarOpen;
        set->visible = false;
        this->getSettings().addSetting(set);
    }
}

void Latite::queueForUIRender(std::function<void(SDK::MinecraftUIRenderContext* ctx)> callback) {
    if (isEjectQueued()) return;
    this->uiRenderQueue.push(callback);
}

void Latite::queueForClientThread(std::function<void()> callback) {
    if (isEjectQueued()) return;
    this->clientThreadQueue.push(callback);
}

void Latite::queueForDXRender(std::function<void(ID2D1DeviceContext* ctx)> callback) {
    if (isEjectQueued()) return;
    this->dxRenderQueue.push(callback);
}

void Latite::deferD2DResourceRelease(IUnknown* resource) noexcept {
    if (!resource) {
        return;
    }

    std::lock_guard lock(this->deferredD2DReleaseMutex);
    this->deferredD2DReleases.push_back(resource);
}

void Latite::releaseDeferredD2DResources() noexcept {
    std::vector<IUnknown*> resources;
    {
        std::lock_guard lock(this->deferredD2DReleaseMutex);
        resources.swap(this->deferredD2DReleases);
    }

    for (auto* resource : resources) {
        resource->Release();
    }
}

void Latite::armRestoreDefaults() {
    restoreDefaultsArmed = true;
    restoreDefaultsArmedAt = std::chrono::steady_clock::now();
    getClientMessageQueue().push(
        util::Format("&eRestore default? Click again to confirm (this resets all client settings)."));
}

void Latite::cancelRestoreDefaults() {
    restoreDefaultsArmed = false;
}

void Latite::restoreDefaults() {
    restoreDefaultsArmed = false;

    int restored = 0;

    auto applyDefault = [&](Setting& set) {
        if (!set.value) return;
        if (std::holds_alternative<ActionValue>(*set.value)) return;
        // Settings without a recorded default (script-provided ones) are left
        // untouched rather than being zeroed.
        if (set.defaultValue.valueless_by_exception()) return;
        if (set.defaultValue.index() != set.value->index()) return;
        *set.value = set.defaultValue;
        set.visible = true;
        set.update();
        ++restored;
    };

    getSettings().forEach([&](std::shared_ptr<Setting> set) { applyDefault(*set); });

    getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        mod->settings->forEach([&](std::shared_ptr<Setting> set) { applyDefault(*set); });
    });

    getCommandManager().prefix = this->getCommandPrefix();
    getScreenManager().get<ClickGUI>().refreshLocalization();

    if (getConfigManager().saveCurrentConfig()) {
        getClientMessageQueue().push(util::Format("&aRestored " + std::to_string(restored) +
                                                   " settings to their defaults."));
    } else {
        getClientMessageQueue().push(util::Format("&cRestored defaults, but saving the config failed."));
    }
    Logger::Info("Restored {} settings to defaults", restored);
}

void Latite::initL10n() {
    l10nData = LocalizeData();
}

namespace {
    constexpr auto chakraCoreUrl = L"https://raw.githubusercontent.com/Imrglop/Latite-Releases/main/bin/ChakraCore.dll";
}

void Latite::downloadChakraCore() {
    if (downloadingAssets) return;
    downloadingAssets = true;

    auto download = http::request(L"GET", chakraCoreUrl);
    if (!download || download->status != 200) {
        Logger::Warn("Could not download ChakraCore: {}",
                     download ? std::format("HTTP {}", download->status) : download.error());
        downloadingAssets = false;
        return;
    }

    auto assetPath = util::GetLatitePath() / "Assets" / "ChakraCore.dll";
    std::filesystem::create_directories(assetPath.parent_path());
    std::ofstream output(assetPath, std::ios::binary);
    output.write(reinterpret_cast<char const*>(download->body.data()), download->body.size());
    if (!output) Logger::Warn("Could not write ChakraCore.dll to {}", assetPath.string());

    downloadingAssets = false;
}

void Latite::initLanguageSetting() {
    auto set = std::make_shared<Setting>("language", LocalizeString::get("client.settings.language.name"),
                                         LocalizeString::get("client.settings.language.desc"));
    set->enumData = &this->clientLanguage;
    set->value = set->enumData->getValue();
    set->userUpdateCallback = [](Setting&) {
        Latite::get().onLanguageChanged();
    };
    // Hidden until a proper language picker exists; the client stays on English.
    set->visible = false;

    set->enumData->addEntry({ LocalizeData::systemDefaultLanguageSettingValue,
                              LocalizeString::get("client.settings.language.systemDefault.name") });

    for (int i = 0; auto& lang : l10nData->getLanguages()) {
        set->enumData->addEntry({ i + 1, util::StrToWStr(lang->name) });
        i++;
    }
    this->getSettings().addSetting(set);
}

void Latite::onLanguageChanged() {
    Latite::getRenderer().refreshTextFormats();
    Latite::getSettings().refreshLocalization();

    Latite::getModuleManager().forEach([](std::shared_ptr<Module> mod) {
        mod->refreshLocalization();
    });

    Latite::getCommandManager().refreshLocalization();
    Latite::getScreenManager().get<ClickGUI>().requestModuleListRebuild();
    Latite::getScreenManager().get<ClickGUI>().refreshLocalization();
}

void Latite::onUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<UpdateEvent&>(evGeneric);
    timings.update();
    auto now = std::chrono::system_clock::now();
    static auto lastSend = now;

    if (this->shouldEject.load(std::memory_order_acquire)) {
        if (!this->mainThreadEjectCleanupComplete.load(std::memory_order_acquire)) {
            Latite::getScreenManager().shutdownForEject();
            Latite::getConfigManager().saveCurrentConfig();
            Latite::getModuleManager().shutdownForEject();
            Latite::getPluginManager().unloadAll();
            this->controllerInput.stop();
            this->mainThreadEjectCleanupComplete.store(true, std::memory_order_release);
        }

        if (!Latite::getRenderer().hasInitialized()) {
            this->completeEjectFromRenderThread();
        }
        return;
    }

    while (!this->clientThreadQueue.empty()) {
        auto& latest = this->clientThreadQueue.front();
        latest();
        this->clientThreadQueue.pop();
    }

    if (std::get<BoolValue>(centerCursorMenus) && SDK::ClientInstance::get()->minecraftGame->isCursorGrabbed()) {
        centerCursorInGameWindow();
    }

    latiteUsers = latiteUsersDirty;

    if (!hasInit) {
        threadsafeInit();
        hasInit = true;
    }
    controllerInput.update();
    getKeyboard().findTextInput();
    Latite::getPluginManager().runScriptingOperations();

    static bool lastDX11 = std::get<BoolValue>(this->useDX11);
    if (std::get<BoolValue>(useDX11) != lastDX11) {
        if (lastDX11) {
            Latite::getClientMessageQueue().display(
                util::WFormat(LocalizeString::get("client.settings.dx11EnabledMsg.name")));
        } else {
            Latite::getRenderer().setShouldReinit();
        }
        lastDX11 = std::get<BoolValue>(useDX11);
    }

}

void Latite::onKey(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    if (ev.getKey() == std::get<KeyValue>(ejectKey) && ev.isDown()) {
        this->queueEject();
        Logger::Info("Uninject key pressed");

        ev.setCancelled();
        return;
    }

    if (ev.isDown()) {
        for (auto& tb : textBoxes) {
            if (tb->isSelected()) {
                tb->onKeyDown(ev.getKey());
            }
        }
    }
}

void Latite::onClick(Event& evGeneric) {
    auto& ev = reinterpret_cast<ClickEvent&>(evGeneric);

    // Only combat clicks count: clicks on the menu, chat or an inventory move a
    // free cursor and must not inflate CPS.
    auto* client = SDK::ClientInstance::get();
    if (client && client->minecraftGame && client->minecraftGame->isCursorGrabbed()) {
        timings.onClick(ev.getMouseButton(), ev.isDown());
    }
}

void Latite::onChar(Event& evGeneric) {
    auto& ev = reinterpret_cast<CharEvent&>(evGeneric);
    for (auto tb : textBoxes) {
        if (tb->isSelected()) {
            if (ev.isChar()) {
                tb->onChar(ev.getChar());
            } else {
                auto ch = ev.getChar();
                switch (ch) {
                case 0x1:
                    util::SetClipboardText(tb->getText());
                    break;
                case 0x2:
                    tb->setSelected(false);
                    break;
                case 0x3:
                    tb->reset();
                    break;
                default:
                    break;
                }
            }
            ev.setCancelled(true);
        }
    }
}

void Latite::onRendererInit(Event&) {
    getAssets().unloadAll(); // should be safe even if we didn't load resources yet
    getAssets().loadAll();

    this->hudBlurBitmap = getRenderer().getCopiedBitmap();
    getRenderer().getDeviceContext()->CreateEffect(CLSID_D2D1GaussianBlur, gaussianBlurEffect.GetAddressOf());

    gaussianBlurEffect->SetInput(0, hudBlurBitmap.Get());
    gaussianBlurEffect->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION,
                                 std::get<FloatValue>(this->hudBlurIntensity));
    gaussianBlurEffect->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
    gaussianBlurEffect->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED);

    getRenderer().getDeviceContext()->CreateBitmapBrush(hudBlurBitmap.Get(), this->hudBlurBrush.GetAddressOf());
}

void Latite::onRendererCleanup(Event& ev) {
    this->hudBlurBitmap = nullptr;
    this->gaussianBlurEffect = nullptr;
    this->hudBlurBrush = nullptr;
}

void Latite::onSuspended(Event& ev) {
    Latite::getConfigManager().saveCurrentConfig();
    Logger::Info("Saved config");
}

void Latite::onLeaveGame(Event& ev) {
    getRenderer().clearTextCache();
}

void Latite::onRenderLayer(Event& evG) {
    if (isEjectQueued()) return;

    auto& ev = reinterpret_cast<RenderLayerEvent&>(evG);
    while (!this->uiRenderQueue.empty()) {
        auto& latest = this->uiRenderQueue.front();
        latest(ev.getUIRenderContext());
        this->uiRenderQueue.pop();
    }
}

void Latite::onRenderOverlay(Event& evG) {
    if (isEjectQueued()) return;

    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evG);

    this->releaseDeferredD2DResources();

    if (getRenderer().getFontFamily2() != std::get<TextValue>(secondaryFont).str) {
        getRenderer().updateSecondaryFont(std::get<TextValue>(secondaryFont).str);
    }

    while (!this->dxRenderQueue.empty()) {
        auto& latest = this->dxRenderQueue.front();
        latest(ev.getDeviceContext());
        this->dxRenderQueue.pop();
    }
}

void Latite::onPacketReceive(Event& evG) {
    // disabled
    auto& ev = reinterpret_cast<PacketReceiveEvent&>(evG);
}

void Latite::onMouseRelease(Event& ev) {
    if (std::get<BoolValue>(centerCursorMenus)) {
        centerCursorInGameWindow();
    }
}

void Latite::loadLanguageConfig(std::shared_ptr<Setting> languageSetting) {
    this->getSettings().forEach([&](std::shared_ptr<Setting> set) {
        if (set->name() == languageSetting->name()) {
            std::visit(
                [&](auto&& obj) {
                    *set->value = obj;
                    set->update();
                },
                languageSetting->resolvedValue);
        }
    });
}

void Latite::loadConfig(SettingGroup& gr) {
    gr.forEach([&](std::shared_ptr<Setting> set) {
        this->getSettings().forEach([&](std::shared_ptr<Setting> modSet) {
            if (modSet->name() == set->name()) {
                std::visit(
                    [&](auto&& obj) {
                        *modSet->value = obj;
                        modSet->update();
                    },
                    set->resolvedValue);
            }
        });
    });
}
