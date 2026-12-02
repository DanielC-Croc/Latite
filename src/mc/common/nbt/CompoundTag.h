#pragma once
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include "Tag.h"

namespace SDK {
    class CompoundTagVariant;

    // A view of the game's CompoundTag. The children live in the game's own
    // std::map, which starts right after the vtable pointer, so tags() hands back
    // that map as-is: find()/size() walk live memory with no virtual call, no
    // signature, and nothing that can enter a foreign function.
    //
    // Only call tags() on a pointer that has already been shown to hold a real
    // map (see ShulkerPreview::compoundHasKey). Because this class models a
    // layout rather than owning storage, sizeof(CompoundTag) is 8 here and is not
    // the game's size: include CompoundTagVariant.h if you need the map's
    // definition.
    class CompoundTag : public Tag {
    public:
        using TagMap = std::map<std::string, CompoundTagVariant, std::less<void>>;

        // No instance can exist on our side: the only valid CompoundTag is the
        // game's. Deleting the constructor makes that a compile error instead of
        // a silent read past the end of a local object.
        CompoundTag() = delete;

        // const only: the map lives in game memory, so exposing a mutable view
        // would let a stray operator[]/erase corrupt or free the game's NBT.
        TagMap const& tags() const {
            return *reinterpret_cast<TagMap const*>(reinterpret_cast<char const*>(this) + 0x08);
        }
    };
}
