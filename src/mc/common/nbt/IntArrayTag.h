#pragma once
#include <vector>
#include "Tag.h"

namespace SDK {
    class IntArrayTag : public Tag, public std::vector<int32_t> {
    public:
        using Array = std::vector<int32_t>;
    };

    static_assert(sizeof(IntArrayTag) == 0x20, "vtable pointer + MSVC std::vector");
}
