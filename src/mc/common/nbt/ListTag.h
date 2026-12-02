#pragma once
#include <vector>
#include "UniqueTagPtr.h"

namespace SDK {
    // A list is a std::vector<UniqueTagPtr> laid over the game's own vector, plus
    // the element type at +0x20. Range-for over a ListTag* reads live game
    // pointers; it never builds or frees anything.
    class ListTag : public Tag, public std::vector<UniqueTagPtr> {
    public:
        using List = std::vector<UniqueTagPtr>;

        Tag::Type mType = Tag::Type::End; // +0x20

        Tag::Type listType() const { return mType; }

        Tag* at(std::size_t index) const {
            return index < size() ? (*this)[index].get() : nullptr;
        }
    };

    static_assert(sizeof(ListTag) == 0x28, "vtable pointer + MSVC std::vector + element type");
}
