#include "pch.h"
#include "LowFire.h"

#include "client/Latite.h"
#include "client/event/events/RenderLayerEvent.h"
#include "client/resource/InitResources.h"
#include "client/resource/Resource.h"
#include "mc/common/client/renderer/TextureGroup.h"
#include "mc/common/client/renderer/screen/MinecraftUIRenderContext.h"
#include "util/Logger.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>

namespace {
    // The module embeds the low fire pack's 16 subpacks (height_0..height_15).
    // Height 0 is a fully transparent strip (no flames at all) and height 15 is
    // the vanilla flame height, so the setting is a direct stand-in for the
    // pack's own subpack slider.
    constexpr int minFireHeight = 0;
    constexpr int maxFireHeight = 15;

    constexpr std::array<const char*, 2> fireTexturePaths = {
        "textures/blocks/fire_0",
        "textures/blocks/fire_1",
    };

    // fire_0 and fire_1 for one height stay together.
    using FireStripPair = std::pair<Resource, Resource>;

    std::array<FireStripPair, 16> const& fireResources() {
        static const std::array<FireStripPair, 16> resources {
            FireStripPair { GET_RESOURCE(fire_0_h0_png), GET_RESOURCE(fire_1_h0_png) },
            FireStripPair { GET_RESOURCE(fire_0_h1_png), GET_RESOURCE(fire_1_h1_png) },
            FireStripPair { GET_RESOURCE(fire_0_h2_png), GET_RESOURCE(fire_1_h2_png) },
            FireStripPair { GET_RESOURCE(fire_0_h3_png), GET_RESOURCE(fire_1_h3_png) },
            FireStripPair { GET_RESOURCE(fire_0_h4_png), GET_RESOURCE(fire_1_h4_png) },
            FireStripPair { GET_RESOURCE(fire_0_h5_png), GET_RESOURCE(fire_1_h5_png) },
            FireStripPair { GET_RESOURCE(fire_0_h6_png), GET_RESOURCE(fire_1_h6_png) },
            FireStripPair { GET_RESOURCE(fire_0_h7_png), GET_RESOURCE(fire_1_h7_png) },
            FireStripPair { GET_RESOURCE(fire_0_h8_png), GET_RESOURCE(fire_1_h8_png) },
            FireStripPair { GET_RESOURCE(fire_0_h9_png), GET_RESOURCE(fire_1_h9_png) },
            FireStripPair { GET_RESOURCE(fire_0_h10_png), GET_RESOURCE(fire_1_h10_png) },
            FireStripPair { GET_RESOURCE(fire_0_h11_png), GET_RESOURCE(fire_1_h11_png) },
            FireStripPair { GET_RESOURCE(fire_0_h12_png), GET_RESOURCE(fire_1_h12_png) },
            FireStripPair { GET_RESOURCE(fire_0_h13_png), GET_RESOURCE(fire_1_h13_png) },
            FireStripPair { GET_RESOURCE(fire_0_h14_png), GET_RESOURCE(fire_1_h14_png) },
            FireStripPair { GET_RESOURCE(fire_0_h15_png), GET_RESOURCE(fire_1_h15_png) },
        };
        return resources;
    }

    std::mutex textureMutex;
    int generatedHeight = -1;
    std::array<std::string, 2> generatedPaths;

    std::filesystem::path tempTextureFile(int index, int height) {
        std::error_code ec;
        const std::filesystem::path temp = std::filesystem::temp_directory_path(ec);
        if (ec) return {};
        return temp / std::format("latite_low_fire_{}_{}.png", index, height);
    }

    bool writeTexture(Resource const& resource, std::filesystem::path const& destination) {
        std::ofstream output(destination, std::ios::binary | std::ios::trunc);
        if (!output) return false;

        output.write(resource.begin(), static_cast<std::streamsize>(resource.size()));
        return output.good();
    }

    // The pack strips are used exactly as shipped, so the only work here is
    // writing the selected subpack to temp files the game can load.
    bool ensureTextures(int height, std::array<std::string, 2>& paths) {
        const int requested = std::clamp(height, minFireHeight, maxFireHeight);

        std::lock_guard lock(textureMutex);

        if (generatedHeight == requested) {
            bool present = true;
            for (auto const& path : generatedPaths) {
                std::error_code ec;
                if (!std::filesystem::exists(path, ec) || ec) {
                    present = false;
                    break;
                }
            }

            if (present) {
                paths = generatedPaths;
                return true;
            }
        }

        std::array<std::string, 2> written;
        for (std::size_t i = 0; i < written.size(); ++i) {
            const std::filesystem::path destination = tempTextureFile(static_cast<int>(i), requested);
            if (destination.empty()) return false;

            std::error_code ec;
            std::filesystem::remove(destination, ec);

            const FireStripPair& strips = fireResources()[static_cast<std::size_t>(requested)];
            if (!writeTexture(i == 0 ? strips.first : strips.second, destination)) return false;
            if (!std::filesystem::exists(destination, ec) || ec) return false;

            written[i] = destination.string();
        }

        generatedHeight = requested;
        generatedPaths = written;
        paths = generatedPaths;
        return true;
    }

    // The texture group keys fire by its resource path; the .png spelling is
    // included because some builds store the extension in the key.
    bool isFirePath(std::string const& path, std::size_t index) {
        const std::string expected = fireTexturePaths[index];
        return path == expected ||
               (path.size() == expected.size() + 4 && path.starts_with(expected) && path.ends_with(".png"));
    }

    // What the module has put into the texture group. The replaced pointers are
    // kept so disabling can tell its own texture from one the game reloaded in
    // the meantime, and the originals so it can give the game's texture back.
    struct AppliedState {
        int height = -1;
        std::array<SDK::TexturePtr, 2> textures;
        std::array<std::shared_ptr<SDK::BedrockTextureData>, 2> replaced;
        std::map<std::string, std::shared_ptr<SDK::BedrockTextureData>> originals;
    };

    AppliedState state;

    // Every texture the module has put into the group this session. A height
    // change leaves the previous strip in the entry, and recording that as the
    // game's original would make disable restore low fire for good.
    std::set<SDK::BedrockTextureData const*> installedTextures;

    std::string lastStatus;

    void logLine(bool warning, std::string status) {
        if (status == lastStatus) return;
        lastStatus = std::move(status);

        if (warning)
            Logger::Warn("Low Fire: {}", lastStatus);
        else
            Logger::Info("Low Fire: {}", lastStatus);
    }

    void logStatus(std::string status) {
        logLine(false, std::move(status));
    }

    void logWarning(std::string status) {
        logLine(true, std::move(status));
    }

    // Loading a texture makes the game decode and upload the PNG, so the result
    // is cached per height and reused while the module stays on that height.
    bool loadTextures(SDK::MinecraftUIRenderContext* ctx, int height, std::array<std::string, 2> const& paths) {
        if (state.height == height && state.textures[0].textureData && state.textures[1].textureData) return true;

        std::array<SDK::TexturePtr, 2> loaded;
        for (std::size_t i = 0; i < loaded.size(); ++i) {
            std::string forward = paths[i];
            std::replace(forward.begin(), forward.end(), '\\', '/');

            ctx->getTexture(&loaded[i], SDK::ResourceLocation(paths[i], SDK::ResourceFileSystem::Raw), true);
            if (!loaded[i].textureData)
                ctx->getTexture(&loaded[i], SDK::ResourceLocation(forward, SDK::ResourceFileSystem::Raw), true);

            if (!loaded[i].textureData) {
                logWarning(std::format("could not load the height {} texture from {}", height, paths[i]));
                return false;
            }
        }

        state.height = height;
        state.textures = loaded;
        return true;
    }

    // Replaces the group's own fire entries. Only existing keys are touched: a
    // made-up key would carry hashes the game never computed, so the map could
    // not find it again.
    std::size_t swapEntries(SDK::TextureMap& textures, std::size_t index,
                            std::shared_ptr<SDK::BedrockTextureData> const& replacement) {
        std::size_t swapped = 0;
        for (auto& [location, texture] : textures) {
            if (!isFirePath(location.mPath->value, index)) continue;

            const std::string path = location.mPath->value;

            // Record the game's own texture, never one of ours. After a height
            // change the entry still holds the previous height's strip, and
            // after a texture-group rebuild it holds a fresh game texture; both
            // cases are covered by looking at what is installed right now.
            if (!installedTextures.contains(texture.textureData.get()))
                state.originals.insert_or_assign(path, texture.textureData);

            installedTextures.insert(replacement.get());
            texture.textureData = replacement;
            ++swapped;
        }

        return swapped;
    }

    std::size_t restoreEntries(SDK::TextureMap& textures) {
        std::size_t restored = 0;

        for (auto& [location, texture] : textures) {
            const std::string path = location.mPath->value;

            for (std::size_t i = 0; i < fireTexturePaths.size(); ++i) {
                if (!isFirePath(path, i)) continue;

                // A texture group rebuilt at world load already holds the game's
                // own texture again; only entries that still point at ours are
                // put back, so a reload is never overwritten with stale data.
                if (!state.replaced[i] || texture.textureData != state.replaced[i]) break;

                // No recorded original: leave the game's entry untouched rather
                // than handing the renderer a null texture.
                if (auto original = state.originals.find(path); original != state.originals.end()) {
                    texture.textureData = original->second;
                    ++restored;
                }

                break;
            }
        }

        state = AppliedState {};
        installedTextures.clear();
        return restored;
    }

    // Names the fire-ish keys the texture group actually has. If nothing is
    // swapped, this line says whether the group uses different paths or whether
    // the wrong texture group was reached.
    std::string describeFireKeys(SDK::TextureMap const& textures) {
        std::string found;
        int count = 0;
        for (auto const& entry : textures) {
            const std::string& path = entry.first.mPath->value;
            if (path.find("fire") == std::string::npos) continue;
            if (++count > 6) break;
            if (!found.empty()) found += ", ";
            found += path;
        }

        return found.empty() ? std::string("the texture group has no fire entries")
                             : std::format("fire keys present: {}", found);
    }

    bool applyImpl(SDK::MinecraftUIRenderContext* ctx, bool active, int height) {
        if (!ctx) {
            logWarning("no UI render context");
            return false;
        }

        // MinecraftUIRenderContext::mTextureGroup is a shared_ptr at +0x58. Only
        // the raw TextureGroup pointer is needed; the context keeps it alive for
        // the duration of the UI frame.
        auto* textureGroup = *reinterpret_cast<SDK::TextureGroup**>(reinterpret_cast<char*>(ctx) + 0x58);
        if (!textureGroup) {
            logWarning("texture group is null");
            return false;
        }

        auto& textures = textureGroup->getLoadedTextures();
        if (textures.size() == 0 || textures.size() > 100000) {
            logWarning("loaded texture map has an unexpected size");
            return false;
        }

        if (textures.begin()->first.mPath->value.empty()) {
            logWarning("texture group layout does not match");
            return false;
        }

        if (!active) {
            const std::size_t restored = restoreEntries(textures);
            logStatus(std::format("disabled, restored {} texture map entries", restored));
            return true;
        }

        std::array<std::string, 2> paths;
        if (!ensureTextures(height, paths)) {
            logWarning("could not write the selected fire texture");
            return false;
        }

        if (!loadTextures(ctx, height, paths)) return false;

        std::size_t swapped = 0;
        for (std::size_t i = 0; i < fireTexturePaths.size(); ++i) {
            swapped += swapEntries(textures, i, state.textures[i].textureData);
        }

        bool forcedLoad = false;
        if (swapped == 0) {
            // The module can run before the game has ever asked for a fire
            // texture. Ask for it through the normal pack lookup, then look at
            // the group again; that adds the real entry, hashes and all.
            forcedLoad = true;
            for (auto const& path : fireTexturePaths) {
                SDK::TexturePtr unused;
                ctx->getTexture(&unused, SDK::ResourceLocation(path, SDK::ResourceFileSystem::UserPackage), false);
            }

            for (std::size_t i = 0; i < fireTexturePaths.size(); ++i) {
                swapped += swapEntries(textures, i, state.textures[i].textureData);
            }
        }

        if (swapped == 0) {
            logWarning(describeFireKeys(textures));
            return false;
        }

        for (std::size_t i = 0; i < state.replaced.size(); ++i) {
            state.replaced[i] = state.textures[i].textureData;
        }

        // Whether the game already had fire loaded is the one fact that says if
        // this swap happened before the world (and its texture atlas) was built.
        logStatus(std::format("height {} applied to {} texture map entries ({})", height, swapped,
                              forcedLoad ? "fire was not loaded yet, game asked to load it"
                                        : "fire entries were already loaded"));
        return true;
    }
}

LowFire::LowFire()
    : Module("lowfire", L"Low Fire",
             L"Shortens the first-person fire overlay. Fire height 0 removes the flames entirely and 15 is full "
             L"vanilla height.",
             Module::DEVELOPMENT) {
    // Parked 2026-12-01: three attempts at swapping the fire textures in the
    // texture group never changed the first-person overlay, and the module
    // needs manual intervention (the pack installed as a real resource pack, or
    // a hook on the screen effect renderer) before it can work. No listener is
    // registered while parked, so the module cannot touch textures at all.
    markNotWorking();

    addSliderSetting("height", L"Fire height",
                     L"Matches the low fire pack's 16 subpacks: 0 leaves no flames, 6 is about 30% of vanilla, 15 is "
                     L"the full vanilla height.",
                     height, FloatValue(static_cast<float>(minFireHeight)),
                     FloatValue(static_cast<float>(maxFireHeight)), FloatValue(1.f));
}

void LowFire::onEnable() {
    cooldown = 0;
}

void LowFire::onDisable() {
    // Restore the game's own fire textures; the module stays hooked for this
    // session so toggling it on again does not need a world reload.
    cooldown = 0;
}

int LowFire::selectedHeight() const {
    return std::clamp(static_cast<int>(std::lround(std::get<FloatValue>(height).value)), minFireHeight,
                      maxFireHeight);
}

void LowFire::onRenderLayer(Event& evGeneric) {
    const bool moduleEnabled = isEnabled();
    if (!moduleEnabled && !applied) return;

    if (cooldown > 0) {
        --cooldown;
        return;
    }

    const int desiredHeight = selectedHeight();
    const bool needApply = moduleEnabled && (!applied || appliedHeight != desiredHeight);
    const bool needRestore = !moduleEnabled && applied;

    if (!needApply && !needRestore) {
        // Texture groups can be rebuilt when a world loads. Re-applying on a
        // short cadence keeps the swap in place across that rebuild.
        if (++verifyFrames < 30) return;
        verifyFrames = 0;
    }

    auto& ev = reinterpret_cast<RenderLayerEvent&>(evGeneric);

    bool ok = false;
    __try {
        ok = applyImpl(ev.getUIRenderContext(), moduleEnabled, desiredHeight);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        cooldown = 300;
        return;
    }

    if (!ok) {
        cooldown = 30;
        return;
    }

    applied = moduleEnabled;
    appliedHeight = moduleEnabled ? desiredHeight : -1;
    verifyFrames = 0;
}
