#pragma once
#include <util/LMath.h>
#include <client/event/Event.h>

namespace SDK {
    class Block;
    class BlockSource;
}

class OutlineSelectionEvent : public Cancellable {
private:
    BlockPos blockPos;
    SDK::Block* block;
    SDK::BlockSource* region;

public:
    static const uint32_t hash = TOHASH(OutlineSelectionEvent);

    OutlineSelectionEvent(const BlockPos& blockPos, SDK::Block* block = nullptr, SDK::BlockSource* region = nullptr)
        : blockPos(blockPos)
        , block(block)
        , region(region) {}

    BlockPos getBlockPos() { return blockPos; }

    [[nodiscard]] SDK::Block* getBlock() { return block; }
    [[nodiscard]] SDK::BlockSource* getRegion() { return region; }

    AABB getBoundingBox() {
        return { { (float)blockPos.x, (float)blockPos.y, (float)blockPos.z },
                 { (float)blockPos.x + 1.f, (float)blockPos.y + 1.f, (float)blockPos.z + 1.f } };
    }
};
