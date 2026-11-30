#pragma once
#include "util/LMath.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/client/renderer/game/LevelRenderer.h"
#include "mc/common/client/renderer/game/LevelRendererPlayer.h"
#include "mc/common/world/actor/Actor.h"
#include "mc/common/world/level/BlockSource.h"
#include <algorithm>
#include <cmath>

// Shared checks for "can the local player actually see this actor". Used by the
// Health Indicator and Nametags modules so neither reveals players through
// walls or draws over spectators and invisible entities.
namespace sight {
    // The camera's eye position. In third person this is the camera, which is
    // what the player can actually see from.
    inline Vec3 eyePosition(SDK::ClientInstance* client) {
        if (!client) return {};

        if (client->levelRenderer) {
            if (auto* renderer = client->levelRenderer->getLevelRendererPlayer()) {
                const Vec3 origin = renderer->getOrigin();
                if (std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z)) {
                    return origin;
                }
            }
        }

        if (auto* local = client->getLocalPlayer(); local && local->stateVector) {
            const Vec3 pos = local->getPos();
            return { pos.x, pos.y + 1.62f, pos.z };
        }

        return {};
    }

    // Steps along the line at sub-block intervals so a one-block wall cannot be
    // skipped over. isSolidBlockingBlock covers the blocks that actually stop
    // sight (stone, wood, terrain, ...) without treating air or liquids as walls.
    inline bool hasClearLine(SDK::BlockSource* region, Vec3 const& from, Vec3 const& to) {
        if (!region) return true;

        const Vec3 delta = to - from;
        const float distance = delta.magnitude();
        if (distance < 0.75f) return true;

        const int steps = std::max(2, static_cast<int>(distance / 0.4f));
        // Ignore the first metre: a third-person camera backed into a wall can
        // start inside a block, and that should not hide every player.
        const float ignore = (std::min)(1.f, distance * 0.25f);
        int lastX = 0;
        int lastY = 0;
        int lastZ = 0;
        bool haveLast = false;

        for (int i = 1; i < steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            if (distance * t < ignore) continue;
            const int bx = static_cast<int>(std::floor(from.x + delta.x * t));
            const int by = static_cast<int>(std::floor(from.y + delta.y * t));
            const int bz = static_cast<int>(std::floor(from.z + delta.z * t));

            if (haveLast && bx == lastX && by == lastY && bz == lastZ) continue;
            haveLast = true;
            lastX = bx;
            lastY = by;
            lastZ = bz;

            if (region->isSolidBlockingBlock(bx, by, bz)) return false;
        }

        return true;
    }

    // Spectators and invisible entities are not rendered by the game, so no
    // overlay should be drawn for them either.
    inline bool isHiddenActor(SDK::Actor* actor) {
        return !actor || actor->isInvisible();
    }

    // True when at least one body point (head or chest) is in clear sight. A
    // player hidden completely behind a wall fails both tests.
    inline bool canSee(SDK::ClientInstance* client, SDK::Actor* actor) {
        if (!client || isHiddenActor(actor) || !actor->aabbShape) return false;

        SDK::BlockSource* region = client->getRegion();
        if (!region) return true; // no loaded world data: do not hide everything

        const Vec3 eye = eyePosition(client);
        const AABB& box = actor->getBoundingBox();
        const float centerX = (box.lower.x + box.higher.x) * 0.5f;
        const float centerZ = (box.lower.z + box.higher.z) * 0.5f;
        const float height = box.higher.y - box.lower.y;

        const Vec3 head { centerX, box.higher.y - 0.2f, centerZ };
        if (hasClearLine(region, eye, head)) return true;

        const Vec3 chest { centerX, box.lower.y + height * 0.55f, centerZ };
        return hasClearLine(region, eye, chest);
    }
} // namespace sight
