#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include "ByteArrayTag.h"
#include "ByteTag.h"
#include "CompoundTag.h"
#include "DoubleTag.h"
#include "EndTag.h"
#include "FloatTag.h"
#include "Int64Tag.h"
#include "IntArrayTag.h"
#include "IntTag.h"
#include "ListTag.h"
#include "ShortTag.h"
#include "StringTag.h"

namespace SDK {
    // One map value: a std::variant of the twelve tag types, in the game's own
    // order, which is the same order as Tag::Type. Keeping the alternatives and
    // their sizes identical is what makes get_if() work against live memory.
    class CompoundTagVariant {
    public:
        using Variant = std::variant<EndTag,
                                     ByteTag,
                                     ShortTag,
                                     IntTag,
                                     Int64Tag,
                                     FloatTag,
                                     DoubleTag,
                                     ByteArrayTag,
                                     StringTag,
                                     ListTag,
                                     CompoundTag,
                                     IntArrayTag>;

        Variant mTagStorage;

        // Which tag this holds, without calling the game.
        Tag::Type type() const {
            switch (mTagStorage.index()) {
            case 0: return Tag::Type::End;
            case 1: return Tag::Type::Byte;
            case 2: return Tag::Type::Short;
            case 3: return Tag::Type::Int;
            case 4: return Tag::Type::Int64;
            case 5: return Tag::Type::Float;
            case 6: return Tag::Type::Double;
            case 7: return Tag::Type::ByteArray;
            case 8: return Tag::Type::String;
            case 9: return Tag::Type::List;
            case 10: return Tag::Type::Compound;
            case 11: return Tag::Type::IntArray;
            default: return Tag::Type::End;
            }
        }

        ListTag* asList() { return std::get_if<ListTag>(&mTagStorage); }
        CompoundTag* asCompound() { return std::get_if<CompoundTag>(&mTagStorage); }
        StringTag* asString() { return std::get_if<StringTag>(&mTagStorage); }

        // ItemStack NBT writes Count and Slot as a byte, a short or an int
        // depending on the writer, so accept all three.
        bool asInt(int& out) const {
            if (auto const* v = std::get_if<ByteTag>(&mTagStorage)) { out = v->data; return true; }
            if (auto const* v = std::get_if<ShortTag>(&mTagStorage)) { out = v->data; return true; }
            if (auto const* v = std::get_if<IntTag>(&mTagStorage)) { out = v->data; return true; }
            if (auto const* v = std::get_if<Int64Tag>(&mTagStorage)) { out = static_cast<int>(v->data); return true; }
            return false;
        }
    };

    static_assert(sizeof(CompoundTagVariant) == 0x30, "MSVC variant: index + 0x28 of storage");
}
