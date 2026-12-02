#pragma once
#include "Tag.h"

namespace SDK {
    class DoubleTag : public Tag {
    public:
        double data = 0.;
    };

    static_assert(sizeof(DoubleTag) == 0x10);
}
