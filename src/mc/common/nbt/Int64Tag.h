#pragma once
#include <cstdint>
#include "Tag.h"

namespace SDK {
    class Int64Tag : public Tag {
    public:
        int64_t data = 0;
    };

    static_assert(sizeof(Int64Tag) == 0x10);
}
