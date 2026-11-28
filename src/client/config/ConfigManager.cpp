#include "pch.h"
#include <algorithm>
#include "ConfigManager.h"
#include "client/Latite.h"
#include "client/feature/module/ModuleManager.h"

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
    return load(masterConfig);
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

bool ConfigManager::saveTo(std::wstring const& name) {
    std::filesystem::path path = getUserPath() / (name + L".json");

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
    return load(std::move(config));
}

std::filesystem::path ConfigManager::getUserPath() {
    return util::GetLatitePath() / "Configs";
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
