#pragma once
#include "Tag.h"

namespace SDK {
    class EndTag : public Tag {};

    static_assert(sizeof(EndTag) == 0x08);
}
