#pragma once
#include <cstddef>
#include "Tag.h"

namespace SDK {
    // The game's UniqueTagPtr is one owning pointer, so its size and the size of
    // every std::vector that holds it depend only on the pointer. This version
    // deliberately does not delete on destruction: the pointee belongs to the
    // game, and these objects are never created or destroyed on our side, only
    // read out of live memory.
    class UniqueTagPtr {
    public:
        UniqueTagPtr() = default;
        explicit UniqueTagPtr(Tag* tag) : ptr(tag) {}

        Tag* get() const { return ptr; }
        Tag* operator->() const { return ptr; }
        Tag& operator*() const { return *ptr; }
        explicit operator bool() const { return ptr != nullptr; }

    private:
        Tag* ptr = nullptr;
    };

    static_assert(sizeof(UniqueTagPtr) == 0x08, "UniqueTagPtr is one pointer");
}
