#pragma once
#include <cstdint>
#include <vector>
#include "Tag.h"

namespace SDK {
    class ByteArrayTag : public Tag, public std::vector<uint8_t> {
    public:
        using Array = std::vector<uint8_t>;
    };

    static_assert(sizeof(ByteArrayTag) == 0x20, "vtable pointer + MSVC std::vector");
}
