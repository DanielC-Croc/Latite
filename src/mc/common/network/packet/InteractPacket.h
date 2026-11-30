#pragma once
#include "mc/common/network/Packet.h"

namespace SDK {

    class InteractPacket : public Packet {
    public:
        enum class Action : uint8_t {
            Invalid = 0x0,
            StopRiding = 0x3,
            InteractUpdate = 0x4,
            NpcOpen = 0x5,
            OpenInventory = 0x6,
        };

        Action action;
    };

}
