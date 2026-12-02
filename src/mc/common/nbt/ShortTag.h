#pragma once
#include <cstdint>
#include "Tag.h"

namespace SDK {
    class ShortTag : public Tag {
    public:
        int16_t data = 0;
    };

    static_assert(sizeof(ShortTag) == 0x10);
}
