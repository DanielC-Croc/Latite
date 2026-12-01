#pragma once
#include <map>
#include <memory>

#include "mc/common/client/renderer/TexturePtr.h"
#include "mc/deps/core/resource/ResourceLocation.h"

namespace SDK {
    // The game's BedrockTexture holds three shared_ptrs: albedo, MERS and
    // normal. The map itself is the only part we need for Low Fire: we replace
    // the albedo data stored under the fire overlay keys with generated
    // lowered copies. Declaring only the first shared_ptr gave the type the
    // wrong size (0x10 instead of 0x30), which made any pointer arithmetic on
    // map values unreliable.
    struct BedrockTexture {
        std::shared_ptr<BedrockTextureData> textureData;
        std::shared_ptr<BedrockTextureData> mersTextureData;
        std::shared_ptr<BedrockTextureData> normalTextureData;
    };

    static_assert(sizeof(BedrockTexture) == 0x30);

    struct ResourceLocationLess {
        bool operator()(ResourceLocation const& lhs, ResourceLocation const& rhs) const {
            return lhs.mPath->value < rhs.mPath->value;
        }
    };

    using TextureMap = std::map<ResourceLocation, BedrockTexture, ResourceLocationLess>;

    // Minecraft's TextureGroup layout (1.21.130+):
    //   +0x18  TextureGroupBase vtable
    //   +0x1A8 std::map<ResourceLocation, BedrockTexture>
    class TextureGroup {
    public:
        TextureMap& getLoadedTextures() {
            return *reinterpret_cast<TextureMap*>(reinterpret_cast<char*>(this) + 0x1A8);
        }
    };
}
