#pragma once
#include "../Hook.h"
#include "mc/common/network/packet/SetTitlePacket.h"
#include "mc/common/network/packet/TextPacket.h"
#include "mc/common/network/packet/SetScorePacket.h"
#include "mc/common/network/packet/ModalFormRequestPacket.h"

class PacketHooks : public HookGroup {
    static void* SetTitlePacket_readExtended(SDK::SetTitlePacket* pkt, void* b, void* c);
    static void* TextPacket_read(SDK::TextPacket* pkt, void* b, void*);
    static void PacketSender_sendToServer(SDK::PacketSender* sender, SDK::Packet* packet);
    static std::shared_ptr<SDK::Packet> MinecraftPackets_createPacket(SDK::PacketID packetId);
    static void PacketHandlerDispatcherInstance_handle(void* instance, void* networkIdentifier, void* netEventCallback,
                                                       std::shared_ptr<SDK::Packet>& packet);

public:
    PacketHooks();

    // Feeds a fabricated inventory ContainerOpen through the client's own
    // packet handler, so the inventory screen opens without a server reply.
    static bool openInventoryLocally();

    // Sends through the original PacketSender slot without dispatching
    // SendPacketEvent. Used for packets a module creates itself, so other
    // modules do not react to them as if the player sent them.
    static bool sendPacketSilently(SDK::PacketSender* sender, SDK::Packet* packet);

    void initPacketSender(SDK::PacketSender* sender);
};
