#pragma once
#include "Tag.h"

namespace SDK {
    class FloatTag : public Tag {
    public:
        float data = 0.f;
    };

    static_assert(sizeof(FloatTag) == 0x10);
}
