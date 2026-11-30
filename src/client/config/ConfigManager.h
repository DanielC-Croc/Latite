#pragma once
#include "client/config/Config.h"
#include <string>
#include <vector>

class ConfigManager final : public Manager<Config> {
public:
    ConfigManager();
    ~ConfigManager() = default;

    bool loadMaster();

    void applyLanguageConfig(std::string_view languageSettingName);
    void applyGlobalConfig();
    void applyModuleConfig();

    bool saveCurrentConfig();
    bool saveTo(std::wstring const& name);
    bool loadUserConfig(std::wstring const& name);

    // User profiles are every JSON config in the Configs folder, including
    // "default", which is a normal, editable profile and the fallback config.
    // The name is the file stem, so profiles keep their display name on disk.
    [[nodiscard]] std::vector<std::wstring> getProfiles() const;
    [[nodiscard]] std::wstring profileNameError(std::wstring const& name) const;
    [[nodiscard]] bool isProfileLoaded(std::wstring const& name) const;
    bool deleteProfile(std::wstring const& name);

    static std::wstring normalizeProfileName(std::wstring name);

    std::filesystem::path getUserPath() const;

private:
    std::shared_ptr<Config> masterConfig;
    std::shared_ptr<Config> loadedConfig;

    bool load(std::shared_ptr<Config> cfg);
    bool save(std::shared_ptr<Config> cfg);

    [[nodiscard]] std::filesystem::path profilePath(std::wstring const& name) const;
    [[nodiscard]] bool profileExists(std::wstring const& name) const;

    // A small marker next to the configs remembers the active profile so the
    // next injection can reopen it instead of silently falling back to default.
    [[nodiscard]] std::filesystem::path activeProfileMarkerPath() const;
    [[nodiscard]] std::wstring readActiveProfileMarker() const;
    void writeActiveProfileMarker(std::wstring const& name) const;
    void clearActiveProfileMarker() const;
};
