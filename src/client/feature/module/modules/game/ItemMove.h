#pragma once
// Sends inventory moves to the server the same way the inventory screen does:
// as item stack request packets (packet id 0x93).
//
// EVERYTHING BELOW WAS READ FROM PACKETS DUMPED ON MINECRAFT 26.65 and is
// specific to that version. A game update can change any of it.
//
// Packet object (SDK::Packet is 0x30 bytes):
//   +0x30  std::vector<RequestData>   (begin, end, capacity pointers)
//
// RequestData (0x48 bytes):
//   +0x00  vtable pointer             (packet vtable + requestDataVtableDelta)
//   +0x08  int32  client request id   (negative and odd: -3, -5, -7, ...)
//   +0x10  std::vector<Action>        (begin, end, capacity pointers)
//   +0x28  std::vector<std::string>   (filter strings, left empty)
//   +0x40  int32  filter cause        (-1)
//
// Action (0x60 bytes, one per request in everything captured):
//   Take / Place:  +0x00 uint8 amount, +0x08 source SlotInfo, +0x30 destination SlotInfo
//   Swap:          +0x00 first SlotInfo, +0x28 second SlotInfo
//   +0x58 uint8 action type: 0 = Take, 1 = Place, 2 = Swap
//
// SlotInfo (0x28 bytes):
//   +0x00 uint8 container   (0x1D = player inventory, 0x3B = cursor)
//   +0x0C uint8 slot
//   +0x10 int32 stack network id, followed by int32 0 (the variant index)
//   everything else is zero
//
// The packet is deliberately never destroyed after it is sent. Its destructor
// would free the vector storage built here with the game's allocator, and the
// game may also serialize or read the packet after sendToServer returns.
// Keeping every sent packet alive (a few hundred bytes each) avoids both.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/network/MinecraftPackets.h"
#include "mc/common/network/PacketSender.h"
#include "mc/common/world/ItemStack.h"

namespace ItemMove {
    constexpr uint8_t itemStackRequestId = 0x93;
    constexpr uintptr_t requestDataVtableDelta = 0x1D60;

    // FullContainerName::ContainerEnumName values for the player's storage:
    // 28 = HotbarContainer (slots 0-8), 29 = InventoryContainer (slots 9-35),
    // 34 = OffhandContainer (slot 0), 59 = CursorContainer.
    constexpr uint8_t hotbarContainer = 0x1C;
    constexpr uint8_t inventoryContainer = 0x1D;  // main inventory, slots 9-35
    constexpr uint8_t offhandContainer = 0x22;
    constexpr uint8_t cursorContainer = 0x3B;

    constexpr size_t packetRequestsOffset = 0x30;
    constexpr size_t requestDataSize = 0x48;
    constexpr size_t actionSize = 0x60;
    constexpr size_t slotInfoSize = 0x28;
    constexpr size_t netIdBlobSize = 0x18;  // ItemStack::netIds, the last 0x18 bytes of an ItemStack

    enum class ActionType : uint8_t { Take = 0, Place = 1, Swap = 2 };

    struct Slot {
        uint8_t container;
        uint8_t slot;
        int32_t netId;
    };

    struct StackInfo {
        int count = 0;
        int32_t netId = 0;
    };

    // Request ids are negative and odd. This range stays well clear of the
    // ones the game hands out itself (-1, -3, -5, ...).
    inline int32_t nextRequestId = -100001;

    // Every packet that has been sent stays alive for the rest of the session.
    inline std::vector<std::shared_ptr<SDK::Packet>> sentPackets;

    template <class T>
    inline void put(uint8_t* base, size_t offset, T value) {
        std::memcpy(base + offset, &value, sizeof(T));
    }

    inline void writeSlot(uint8_t* base, Slot const& s) {
        base[0x00] = s.container;
        base[0x0C] = s.slot;
        put<int32_t>(base, 0x10, s.netId);
        // +0x14 (variant index 0) and everything else stays zero
    }

    // Which PacketSender virtual actually sends a packet to the server.
    // PacketHooks hooks slot 2 and calls it sendToServer, and in a dump taken
    // on 26.65 that is the slot every outgoing packet passed through, including
    // the inventory screen's own item stack requests. PacketSender.h lists
    // sendToServer at slot 4 instead, which does not match this version, so
    // calling the header's sendToServer() reaches some other function. This calls
    // slot 2 directly.
    constexpr size_t sendToServerSlot = 2;

    // No object with a destructor may live in a function that uses SEH.
    inline bool trySend(SDK::PacketSender* sender, SDK::Packet* packet) {
        using SendFn = void (*)(SDK::PacketSender*, SDK::Packet*);
        __try {
            SendFn* vtable = *reinterpret_cast<SendFn**>(sender);
            vtable[sendToServerSlot](sender, packet);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
        return true;
    }

    // Reads the stack network id and count of a non-empty stack.
    inline bool readStack(SDK::ItemStack* stack, StackInfo& out) {
        if (!stack || IsBadReadPtr(stack, sizeof(SDK::ItemStack))) return false;
        if (stack->itemCount <= 0) return false;

        int32_t netId = 0;
        std::memcpy(&netId, reinterpret_cast<const uint8_t*>(stack) + sizeof(SDK::ItemStack) - netIdBlobSize,
                    sizeof(netId));
        if (netId <= 0) return false;

        out.count = static_cast<int>(stack->itemCount);
        out.netId = netId;
        return true;
    }

    // Builds one request holding one action and sends it.
    inline bool sendRequest(ActionType type, int amount, Slot first, Slot second, std::string& error) {
        SDK::ClientInstance* client = SDK::ClientInstance::get();
        if (!client) {
            error = "no client instance";
            return false;
        }
        SDK::LocalPlayer* player = client->getLocalPlayer();
        if (!player || !player->packetSender) {
            error = "no local player or packet sender";
            return false;
        }

        std::shared_ptr<SDK::Packet> packet =
            SDK::MinecraftPackets::createPacket(static_cast<SDK::PacketID>(itemStackRequestId));
        if (!packet) {
            error = "createPacket returned nothing for 0x93";
            return false;
        }

        uint8_t* raw = reinterpret_cast<uint8_t*>(packet.get());
        uintptr_t* requests = reinterpret_cast<uintptr_t*>(raw + packetRequestsOffset);
        if (requests[0] != 0 || requests[1] != 0 || requests[2] != 0) {
            error = "the new packet's request list is not empty, so the layout does not match";
            return false;
        }

        const uintptr_t packetVtable = *reinterpret_cast<uintptr_t*>(raw);

        auto* action = static_cast<uint8_t*>(std::calloc(1, actionSize));
        auto* request = static_cast<uint8_t*>(std::calloc(1, requestDataSize));
        if (!action || !request) {
            std::free(action);
            std::free(request);
            error = "out of memory";
            return false;
        }

        if (type == ActionType::Swap) {
            writeSlot(action + 0x00, first);
            writeSlot(action + 0x28, second);
        } else {
            action[0x00] = static_cast<uint8_t>(amount);
            writeSlot(action + 0x08, first);
            writeSlot(action + 0x30, second);
        }
        action[0x58] = static_cast<uint8_t>(type);

        const int32_t requestId = nextRequestId;
        nextRequestId -= 2;

        put<uintptr_t>(request, 0x00, packetVtable + requestDataVtableDelta);
        put<int32_t>(request, 0x08, requestId);
        put<uintptr_t>(request, 0x10, reinterpret_cast<uintptr_t>(action));
        put<uintptr_t>(request, 0x18, reinterpret_cast<uintptr_t>(action) + actionSize);
        put<uintptr_t>(request, 0x20, reinterpret_cast<uintptr_t>(action) + actionSize);
        put<int32_t>(request, 0x40, -1);

        requests[0] = reinterpret_cast<uintptr_t>(request);
        requests[1] = reinterpret_cast<uintptr_t>(request) + requestDataSize;
        requests[2] = reinterpret_cast<uintptr_t>(request) + requestDataSize;

        const bool sent = trySend(player->packetSender, packet.get());
        sentPackets.push_back(packet);  // never destroyed, see the note at the top

        if (!sent) error = "sendToServer threw an exception";
        return sent;
    }

    // Swaps two inventory stacks the way the inventory screen does it with
    // clicks: pick up A, swap the cursor with B, put the cursor back in A.
    // Network ids stay with their stacks, so no response is needed in between.
    inline bool swapViaCursor(int slotA, StackInfo const& a, int slotB, StackInfo const& b, std::string& error) {
        const Slot invA { inventoryContainer, static_cast<uint8_t>(slotA), a.netId };
        const Slot invB { inventoryContainer, static_cast<uint8_t>(slotB), b.netId };

        // 1. take A onto the cursor
        if (!sendRequest(ActionType::Take, a.count, invA, Slot { cursorContainer, 0, 0 }, error)) return false;
        // 2. swap the cursor (holding A) with B
        if (!sendRequest(ActionType::Swap, 0, Slot { cursorContainer, 0, a.netId }, invB, error)) return false;
        // 3. place the cursor (now holding B) into A's old slot, which is empty
        if (!sendRequest(ActionType::Place, b.count, Slot { cursorContainer, 0, b.netId },
                         Slot { inventoryContainer, static_cast<uint8_t>(slotA), 0 }, error))
            return false;
        return true;
    }

    // One swap request between the two inventory slots.
    inline bool swapDirect(int slotA, StackInfo const& a, int slotB, StackInfo const& b, std::string& error) {
        return sendRequest(ActionType::Swap, 0, Slot { inventoryContainer, static_cast<uint8_t>(slotA), a.netId },
                           Slot { inventoryContainer, static_cast<uint8_t>(slotB), b.netId }, error);
    }

    // viaCursor false: the single swap request above.
    // viaCursor true:  the three requests the inventory screen sends for a click-swap.
    inline bool swapSlots(int slotA, StackInfo const& a, int slotB, StackInfo const& b, bool viaCursor,
                          std::string& error) {
        return viaCursor ? swapViaCursor(slotA, a, slotB, b, error) : swapDirect(slotA, a, slotB, b, error);
    }
}
