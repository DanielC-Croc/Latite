#pragma once
#include <cstdint>
#include "Tag.h"

namespace SDK {
    class ByteTag : public Tag {
    public:
        int8_t data = 0;
    };

    static_assert(sizeof(ByteTag) == 0x10);
}
