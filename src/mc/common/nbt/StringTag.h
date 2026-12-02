#pragma once
#include <string>
#include "Tag.h"

namespace SDK {
    // The game derives StringTag from std::string, so the text itself begins at
    // +0x08 right after the vtable pointer.
    class StringTag : public Tag, public std::string {
    public:
        std::string& text() { return *this; }
        std::string const& text() const { return *this; }
    };

    static_assert(sizeof(StringTag) == 0x28, "vtable pointer + MSVC std::string");
}
