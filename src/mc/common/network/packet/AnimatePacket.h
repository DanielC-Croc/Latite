#pragma once
#include "mc/common/network/Packet.h"

namespace SDK {

    // In-memory view of the 1.26.6x AnimatePacket. The packet base ends at
    // 0x30; the runtime id comes before the action byte even though the wire
    // order is action first.
    class AnimatePacket : public Packet {
    public:
        enum class Action : uint8_t {
            NoAction = 0,
            Swing = 1,
            WakeUp = 3,
            CriticalHit = 4,
            MagicCriticalHit = 5,
        };

        uint64_t runtimeId;
        Action action;
    };

}
