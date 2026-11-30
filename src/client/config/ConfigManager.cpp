#include "pch.h"
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <iterator>
#include "ConfigManager.h"
#include "client/Latite.h"
#include "client/feature/module/ModuleManager.h"
#include "util/Util.h"

namespace {
    std::optional<bool> getLegacyDetectLanguageValue(SettingGroup& group) {
        std::optional<bool> legacyDetectLanguage;
        group.forEach([&](std::shared_ptr<Setting> set) {
            if (set->name() != "detectLanguage") return;

            if (auto* value = std::get_if<BoolValue>(&set->resolvedValue)) {
                legacyDetectLanguage = value->value;
            }
        });

        return legacyDetectLanguage;
    }

    void migrateLegacyLanguageValue(Setting& languageSetting, std::optional<bool> legacyDetectLanguage) {
        if (!legacyDetectLanguage) return;

        auto* languageValue = std::get_if<EnumValue>(&languageSetting.resolvedValue);
        if (!languageValue) return;

        const int legacyLanguageValue = std::max(languageValue->val, 0);
        languageValue->val = (*legacyDetectLanguage && legacyLanguageValue == 0) ? 0 : legacyLanguageValue + 1;
    }
}

ConfigManager::ConfigManager() {
    auto folder = util::GetLatitePath() / "Configs";
    std::filesystem::create_directory(folder);
    auto path = folder / "default.json";
    masterConfig = std::make_shared<Config>(path);
}

bool ConfigManager::loadMaster() {
    if (!load(masterConfig)) return false;

    // Reopen the profile that was active when the client last ran. Without
    // this every injection silently fell back to default.json, so the profile
    // the user picked appeared to reset every session.
    const std::wstring remembered = readActiveProfileMarker();
    if (remembered.empty() || _wcsicmp(remembered.c_str(), L"default") == 0) return true;

    // The marker is a plain text file; never let a hand-edited name escape the
    // Configs folder.
    if (remembered.find_first_of(L"\\/:") != std::wstring::npos) {
        clearActiveProfileMarker();
        return true;
    }

    std::error_code ec;
    const auto path = profilePath(remembered);
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        clearActiveProfileMarker();
        return true;
    }

    auto profile = std::make_shared<Config>(path);
    if (!load(profile)) {
        // A broken profile must not leave the client on partially applied
        // settings; the default config is already loaded.
        loadedConfig = masterConfig;
        Logger::Warn("Could not load active profile \"{}\", using the default config",
                     util::WStrToStr(remembered));
        return true;
    }

    Logger::Info("Loaded active profile \"{}\"", util::WStrToStr(remembered));
    return true;
}

void ConfigManager::applyLanguageConfig(std::string_view languageSettingName) {
    for (auto& item : loadedConfig->getOutput()) {
        // Might be a bit hacky
        if (Latite::getSettings().name() == item->name()) {
            std::shared_ptr<Setting> languageSetting;
            const auto legacyDetectLanguage = getLegacyDetectLanguageValue(*item);

            item->forEach([&](std::shared_ptr<Setting> set) {
                if (set->name() == languageSettingName) {
                    languageSetting = set;
                }
            });

            if (languageSetting) {
                migrateLegacyLanguageValue(*languageSetting, legacyDetectLanguage);
                Latite::get().loadLanguageConfig(languageSetting);
            }

            Latite::get().loadConfig(*item.get());
        }
    }
}

void ConfigManager::applyGlobalConfig() {
    for (auto& item : loadedConfig->getOutput()) {
        // Might be a bit hacky
        if (Latite::getSettings().name() == item->name()) {
            Latite::get().loadConfig(*item.get());
            continue;
        }

        // Menu appearance groups live on the same config, under Config -> Menu.
        if (auto* menuGroup = Latite::get().menu.groupByName(item->name())) {
            item->forEach([&](std::shared_ptr<Setting> loaded) {
                menuGroup->forEach([&](std::shared_ptr<Setting> target) {
                    if (target->name() != loaded->name()) return;
                    std::visit(
                        [&](auto&& obj) {
                            if (target->value->index() != loaded->resolvedValue.index()) return;
                            *target->value = obj;
                            target->update();
                        },
                        loaded->resolvedValue);
                });
            });
        }
    }
}

void ConfigManager::applyModuleConfig() {
    for (auto& item : loadedConfig->getOutput()) {
        auto mod = Latite::getModuleManager().find(item->name());
        if (!mod) {
            Logger::Warn("Could not find {} as module in config", item->name());
        } else {
            mod->loadConfig(*item.get());
        }
    }
}

bool ConfigManager::saveCurrentConfig() {
    return save(loadedConfig);
}

std::wstring ConfigManager::normalizeProfileName(std::wstring name) {
    auto isSpace = [](wchar_t c) { return std::iswspace(static_cast<wint_t>(c)) != 0; };
    while (!name.empty() && isSpace(name.front())) name.erase(name.begin());
    while (!name.empty() && isSpace(name.back())) name.pop_back();
    return name;
}

std::filesystem::path ConfigManager::profilePath(std::wstring const& name) const {
    return getUserPath() / (name + L".json");
}

bool ConfigManager::profileExists(std::wstring const& name) const {
    std::error_code ec;
    return std::filesystem::is_regular_file(profilePath(name), ec);
}

std::vector<std::wstring> ConfigManager::getProfiles() const {
    std::vector<std::wstring> names;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(getUserPath(), ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec) || ec) continue;
        if (entry.path().extension() != L".json") continue;

        auto name = entry.path().stem().wstring();
        names.push_back(std::move(name));
    }

    std::sort(names.begin(), names.end(), [](std::wstring const& left, std::wstring const& right) {
        return _wcsicmp(left.c_str(), right.c_str()) < 0;
    });

    // "default" is a real, editable profile now, so show it at the top of the
    // list instead of hiding it.
    auto const defaultIt = std::find_if(names.begin(), names.end(), [](std::wstring const& name) {
        return _wcsicmp(name.c_str(), L"default") == 0;
    });
    if (defaultIt != names.end()) std::rotate(names.begin(), defaultIt, defaultIt + 1);
    return names;
}

std::wstring ConfigManager::profileNameError(std::wstring const& rawName) const {
    const std::wstring name = normalizeProfileName(rawName);
    if (name.empty()) return L"Enter a profile name.";
    if (name.size() > 32) return L"Profile names can be at most 32 characters.";
    if (name == L"." || name == L"..") return L"That name cannot be used.";
    if (name.back() == L'.' || name.back() == L' ') return L"Profile names cannot end with a dot or space.";

    for (wchar_t c : name) {
        if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) return L"Profile names cannot contain < > : \" / \\ | ? *";
    }

    // Windows reserves these device names even with an extension.
    std::wstring stem = name.substr(0, name.find(L'.'));
    for (wchar_t& c : stem) c = static_cast<wchar_t>(std::towupper(c));
    const bool numberedDevice =
        stem.size() == 4 && (stem.rfind(L"COM", 0) == 0 || stem.rfind(L"LPT", 0) == 0) && stem[3] >= L'1' &&
        stem[3] <= L'9';
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" || numberedDevice) {
        return L"That name is reserved by Windows.";
    }
    if (_wcsicmp(name.c_str(), L"default") == 0) return L"\"default\" is already an existing profile.";
    if (profileExists(name)) return L"A profile with that name already exists.";

    return {};
}

bool ConfigManager::isProfileLoaded(std::wstring const& rawName) const {
    if (!loadedConfig) return false;

    const std::wstring name = normalizeProfileName(rawName);
    if (name.empty()) return false;

    std::error_code ec;
    const bool same = std::filesystem::equivalent(profilePath(name), loadedConfig->getPath(), ec);
    return same && !ec;
}

bool ConfigManager::deleteProfile(std::wstring const& rawName) {
    const std::wstring name = normalizeProfileName(rawName);
    if (name.empty() || _wcsicmp(name.c_str(), L"default") == 0) return false;

    const auto path = profilePath(name);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) return false;

    const bool wasLoaded = isProfileLoaded(name);
    auto previousConfig = loadedConfig;
    if (wasLoaded) loadedConfig = masterConfig;

    if (!std::filesystem::remove(path, ec) || ec) {
        loadedConfig = previousConfig;
        return false;
    }

    // Deleting the active profile must not leave later saves pointed at the
    // removed file, so forget it and fall back to the default config.
    if (wasLoaded) {
        clearActiveProfileMarker();
        auto defaultConfig = std::make_shared<Config>(getUserPath() / L"default.json");
        if (load(defaultConfig)) masterConfig = defaultConfig;
        applyGlobalConfig();
        applyModuleConfig();
    }
    return true;
}

bool ConfigManager::saveTo(std::wstring const& name) {
    const std::wstring normalized = normalizeProfileName(name);
    if (normalized.empty()) return false;

    std::filesystem::path path = profilePath(normalized);

    for (auto& cfg : items) {
        if (path == cfg->getPath()) {
            return save(cfg);
        }
    }

    auto cfg = std::make_shared<Config>(path);
    return save(cfg);
}

bool ConfigManager::loadUserConfig(std::wstring const& name) {
    auto path = getUserPath() / name;
    if (!std::filesystem::exists(path)) path += ".json";
    if (!std::filesystem::exists(path)) {
        return false;
    }
    auto config = std::make_shared<Config>(path);
    if (!load(std::move(config))) return false;
    // Remember the file that was actually opened, so a name given without the
    // ".json" suffix reopens the same profile on the next injection.
    writeActiveProfileMarker(loadedConfig->getPath().stem().wstring());
    return true;
}

std::filesystem::path ConfigManager::getUserPath() const {
    return util::GetLatitePath() / "Configs";
}

std::filesystem::path ConfigManager::activeProfileMarkerPath() const {
    return getUserPath() / L"last-profile.txt";
}

std::wstring ConfigManager::readActiveProfileMarker() const {
    std::ifstream ifs(activeProfileMarkerPath(), std::ios::binary);
    if (!ifs) return {};

    std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }
    return normalizeProfileName(util::StrToWStr(raw));
}

void ConfigManager::writeActiveProfileMarker(std::wstring const& name) const {
    std::ofstream ofs(activeProfileMarkerPath(), std::ios::trunc | std::ios::binary);
    if (ofs) ofs << util::WStrToStr(name);
}

void ConfigManager::clearActiveProfileMarker() const {
    std::error_code ec;
    std::filesystem::remove(activeProfileMarkerPath(), ec);
}

bool ConfigManager::load(std::shared_ptr<Config> cfg) {
    loadedConfig = cfg;
    auto res = cfg->load();
    if (res != std::nullopt) return false;
    return true;
}

bool ConfigManager::save(std::shared_ptr<Config> cfg) {
    std::vector<SettingGroup*> groups = {};
    groups.push_back(&Latite::getSettings());

    Latite::getModuleManager().forEach([&](std::shared_ptr<Module> mod) {
        groups.push_back(mod->settings.get());
    });

    for (auto& menuGroup : Latite::get().menu.allGroups()) {
        if (menuGroup) groups.push_back(menuGroup.get());
    }

    auto res = cfg->save(groups);
    return res == std::nullopt;
}
