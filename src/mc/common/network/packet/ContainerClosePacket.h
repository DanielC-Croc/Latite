#pragma once
#include "mc/common/network/Packet.h"
#include "ContainerOpenPacket.h"

namespace SDK {

    class ContainerClosePacket : public Packet {
    public:
        ContainerID containerId;
        bool serverInitiatedClose;
    };

}
