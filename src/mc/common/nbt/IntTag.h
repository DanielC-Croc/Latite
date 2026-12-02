#pragma once
#include <cstdint>
#include "Tag.h"

namespace SDK {
    class IntTag : public Tag {
    public:
        int32_t data = 0;
    };

    static_assert(sizeof(IntTag) == 0x10);
}
