#pragma once
#include "util/LMath.h"
#include "mc/Util.h"

namespace SDK {
    enum struct HitType : int {
        BLOCK = 0,
        ENTITY = 1,
        AIR = 3
    };

    class HitResult {
    public:
        Vec3 start;   // 0x00 mStartPos
        Vec3 rayDir;  // 0x0C mRayDir; this is a direction, not the hit point
        HitType hitType; // 0x18
        int8_t face;     // 0x1C
        BlockPos hitBlock; // 0x20
        Vec3 hitPos;       // 0x2C mPos; the world-space point that was hit
        // ...
        CLASS_FIELD(BlockPos, liquidBlock, 0x6C);
        CLASS_FIELD(Vec3, liquidPos, 0x6C);
    };
}
