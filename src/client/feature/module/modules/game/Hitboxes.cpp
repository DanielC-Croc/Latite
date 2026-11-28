#include "pch.h"
#include "Hitboxes.h"
#include "client/event/events/RenderLevelEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/client/renderer/GameRenderer.h"
#include "mc/common/client/renderer/MeshUtils.h"
#include "mc/common/client/renderer/MaterialPtr.h"
#include "mc/common/client/renderer/Tessellator.h"
#include "mc/common/client/renderer/game/LevelRenderer.h"
#include "mc/common/client/renderer/screen/ScreenContext.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/actor/Actor.h"
#include "mc/common/world/level/HitResult.h"
#include "mc/common/world/level/Level.h"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <utility>
#include <vector>

namespace {
// How far the eye line sticks out past the box on each side.
constexpr float eyeLineOverhang = 0.05f;
// Length of the "looking at" line, in blocks.
constexpr float lookingAtLength = 3.f;
// Distance from the feet to the eyes of the local player.
constexpr float selfEyeHeight = 1.62f;
constexpr float degToRad = 3.14159265358979323846f / 180.f;
// How far the game's reported hit point may sit outside a box and still count
// as that box's surface.
constexpr float pickPointTolerance = 0.35f;

struct LineSegment {
    Vec3 a;
    Vec3 b;
};

struct BoxEntry {
    SDK::Actor* actor;
    AABB box;
};

// Draws every segment as one immediate line-list mesh. This is the same path
// the scripting Graphics3D object uses, so it matches the in-game render state.
void drawLines(SDK::ScreenContext* ctx, SDK::LevelRenderer* levelRenderer, const std::vector<LineSegment>& lines,
               const StoredColor& color) {
    if (lines.empty()) return;

    auto tess = ctx->tess;
    if (!tess) return;

    SDK::LevelRendererPlayer* player = levelRenderer->getLevelRendererPlayer();
    if (!player) return;

    *ctx->shaderColor = { 1.f, 1.f, 1.f, 1.f };
    const Vec3& origin = player->getOrigin();

    tess->begin(SDK::Primitive::LineList, static_cast<int>(lines.size() * 2));
    for (const auto& line : lines) {
        tess->color(color.r, color.g, color.b, color.a);
        tess->vertex(line.a.x - origin.x, line.a.y - origin.y, line.a.z - origin.z);
        tess->vertex(line.b.x - origin.x, line.b.y - origin.y, line.b.z - origin.z);
    }

    SDK::MeshHelpers::renderMeshImmediately(ctx, tess, SDK::MaterialPtr::getSelectionBoxMaterial());
}

void addBoxEdges(std::vector<LineSegment>& out, const AABB& box) {
    const Vec3& lo = box.lower;
    const Vec3& hi = box.higher;

    // Vertical edges.
    out.push_back({ lo, { lo.x, hi.y, lo.z } });
    out.push_back({ { hi.x, lo.y, lo.z }, { hi.x, hi.y, lo.z } });
    out.push_back({ { lo.x, lo.y, hi.z }, { lo.x, hi.y, hi.z } });
    out.push_back({ { hi.x, lo.y, hi.z }, { hi.x, hi.y, hi.z } });

    // Bottom face.
    out.push_back({ lo, { hi.x, lo.y, lo.z } });
    out.push_back({ { hi.x, lo.y, lo.z }, { hi.x, lo.y, hi.z } });
    out.push_back({ { hi.x, lo.y, hi.z }, { lo.x, lo.y, hi.z } });
    out.push_back({ { lo.x, lo.y, hi.z }, lo });

    // Top face.
    out.push_back({ { lo.x, hi.y, lo.z }, { hi.x, hi.y, lo.z } });
    out.push_back({ { hi.x, hi.y, lo.z }, { hi.x, hi.y, hi.z } });
    out.push_back({ { hi.x, hi.y, hi.z }, { lo.x, hi.y, hi.z } });
    out.push_back({ { lo.x, hi.y, hi.z }, { lo.x, hi.y, lo.z } });
}

// Direction the entity is looking in, from its yaw and pitch in degrees.
Vec3 lookingDirection(float yawDegrees, float pitchDegrees) {
    const float yaw = yawDegrees * degToRad;
    const float pitch = pitchDegrees * degToRad;
    const float cosPitch = std::cos(pitch);
    return { -std::sin(yaw) * cosPitch, -std::sin(pitch), std::cos(yaw) * cosPitch };
}

// The camera's forward direction, taken from the game's view matrix rather than
// from the player's rotation. The matrix is the one WorldToScreen uses, so the
// axes are known: its third row is the camera's backward axis.
Vec3 cameraForward(SDK::ClientInstance* client) {
    if (!client || !client->minecraftGame || !client->minecraftGame->gameRenderer) return {};

    const glm::mat4x4& view = client->minecraftGame->gameRenderer->lastViewMatrix._m;
    glm::vec3 forward { -view[0][2], -view[1][2], -view[2][2] };

    const float length = glm::length(forward);
    if (length < 0.001f) return {};

    forward /= length;
    return { forward.x, forward.y, forward.z };
}

bool boxContainsPoint(const AABB& box, const Vec3& point, float tolerance) {
    return point.x >= box.lower.x - tolerance && point.x <= box.higher.x + tolerance &&
           point.y >= box.lower.y - tolerance && point.y <= box.higher.y + tolerance &&
           point.z >= box.lower.z - tolerance && point.z <= box.higher.z + tolerance;
}

// Shortest distance from a point to the box, which is what the game checks for
// a hit: eye to the closest point of the target's hitbox.
float distanceToBox(const Vec3& point, const AABB& box) {
    const Vec3 closest {
        std::clamp(point.x, box.lower.x, box.higher.x),
        std::clamp(point.y, box.lower.y, box.higher.y),
        std::clamp(point.z, box.lower.z, box.higher.z),
    };
    return point.distance(closest);
}

// Slab test: does the ray from orig along dir (unit length) hit the box within
// maxDistance? On a hit, outDistance is where the ray enters the box.
bool rayHitsBox(const Vec3& orig, const Vec3& dir, const AABB& box, float maxDistance, float& outDistance) {
    float tMin = 0.f;
    float tMax = maxDistance;

    auto slab = [&](float o, float d, float lo, float hi) {
        if (std::fabs(d) < 1e-6f) return o >= lo && o <= hi;

        float t1 = (lo - o) / d;
        float t2 = (hi - o) / d;
        if (t1 > t2) std::swap(t1, t2);

        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        return tMin <= tMax;
    };

    if (!slab(orig.x, dir.x, box.lower.x, box.higher.x)) return false;
    if (!slab(orig.y, dir.y, box.lower.y, box.higher.y)) return false;
    if (!slab(orig.z, dir.z, box.lower.z, box.higher.z)) return false;

    outDistance = tMin;
    return true;
}
} // namespace

Hitboxes::Hitboxes()
    : Module("hitboxes", L"Hitboxes", L"Shows entity bounding boxes.", Module::GAME) {
    addSetting("boxColor", L"Box", L"The hitbox color.", boxColor);
    addSetting("onlyPlayers", L"Only players", L"Only draw hitboxes for players.", onlyPlayers);

    // The hit indicator settings are not registered any more: the feature is
    // vaulted (see "Vaulted Modules and Settings.txt" and hitIndicatorVaulted).

    addSetting("showEyeLine", L"Show Eye Line", L"Whether or not to show the eye line.", showEyeLine);
    Setting::Condition eyeCondition("showEyeLine");
    eyeCondition.hideWhenUnmet = false;
    addSetting("eyeLine", L"Eye Line", L"The eye line color.", eyeLineColor, eyeCondition);

    addSetting("showLookingAt", L"Show Looking At", L"Whether or not to show the looking at line.", showLookingAt);
    Setting::Condition lookCondition("showLookingAt");
    lookCondition.hideWhenUnmet = false;
    addSetting("lookingAt", L"Looking At", L"Looking At color", lookingAtColor, lookCondition);

    addSetting("items", L"Items", L"Whether or not to draw boxes for item entities.", items);

    listen<RenderLevelEvent>(static_cast<EventListenerFunc>(&Hitboxes::onRenderLevel));
}

void Hitboxes::onRenderLevel(Event& evGeneric) {
    auto& ev = reinterpret_cast<RenderLevelEvent&>(evGeneric);

    SDK::LevelRenderer* levelRenderer = ev.getLevelRenderer();
    SDK::ScreenContext* screenContext = ev.getScreenContext();
    if (!levelRenderer || !screenContext || !screenContext->tess) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    SDK::Level* level = client->minecraft->getLevel();
    if (!level) return;

    SDK::LocalPlayer* self = client->getLocalPlayer();
    const bool includeItems = std::get<BoolValue>(items);
    const bool playersOnly = std::get<BoolValue>(onlyPlayers);
    const bool drawEyeLine = std::get<BoolValue>(showEyeLine);
    const bool drawLookingAt = std::get<BoolValue>(showLookingAt);

    // Collect the boxes first: the hit indicator needs to know which one the
    // crosshair is on before anything is drawn.
    std::vector<BoxEntry> entries;
    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || actor == self) continue;

        // Both components are dereferenced unguarded by Actor::getPos() and
        // getBoundingBox(), so an actor without them has to be skipped.
        if (!actor->aabbShape || !actor->stateVector) continue;

        if (playersOnly && !actor->isPlayer()) continue;
        if (actor->isItem() && !includeItems) continue;

        const AABB& box = actor->getBoundingBox();
        if (box.higher.y - box.lower.y <= 0.01f || box.higher.x < box.lower.x ||
            box.higher.z < box.lower.z)
            continue;

        entries.push_back({ actor, box });
    }

    // Hit indicator is vaulted: it never lit up reliably in game, so nothing is
    // highlighted any more and targetIndex always stays -1. The implementation
    // below is kept for a later fix; the whole block is compiled out.
    int targetIndex = -1;
    if constexpr (!hitIndicatorVaulted) {
        Vec3 eye {};
        if (self) {
            const Vec3& selfPos = self->getPos();
            eye = Vec3 { selfPos.x, selfPos.y + selfEyeHeight, selfPos.z };
        }

        const Vec3 viewDir = cameraForward(client);
        const float reach = std::get<FloatValue>(hitDistance);

        SDK::HitResult* hitResult = level->getHitResult();
        const bool pickHitEntity = hitResult && hitResult->hitType == SDK::HitType::ENTITY;

        // True hit indicator: the box under the crosshair, inside the reach
        // distance, and not hidden behind a block. Only one entity can be the
        // crosshair target, so the nearest box that qualifies wins. Two
        // independent aim tests are used so a wrong yaw convention cannot break
        // this: the camera forward ray, and the entity hit point the game itself
        // reported.
        if (self) {
            float bestDistance = reach;

            for (size_t i = 0; i < entries.size(); ++i) {
                const AABB& box = entries[i].box;
                bool aimed = false;
                float distance = 0.f;

                if (pickHitEntity && boxContainsPoint(box, hitResult->end, pickPointTolerance)) {
                    aimed = true;
                    distance = distanceToBox(eye, box);
                } else if (rayHitsBox(eye, viewDir, box, bestDistance, distance)) {
                    aimed = true;
                }

                if (aimed && distance <= bestDistance) {
                    bestDistance = distance;
                    targetIndex = static_cast<int>(i);
                }
            }

            // A block reported by the game closer than the target means the
            // target is behind it, so it cannot actually be hit.
            if (targetIndex >= 0 && hitResult && hitResult->hitType == SDK::HitType::BLOCK) {
                const float wallDistance = eye.distance(hitResult->end);
                if (wallDistance > 0.5f && wallDistance < reach && bestDistance > wallDistance) {
                    targetIndex = -1;
                }
            }
        }
    }

    std::vector<LineSegment> boxLines;
    std::vector<LineSegment> indicatorLines;
    std::vector<LineSegment> eyeLines;
    std::vector<LineSegment> lookLines;

    for (size_t i = 0; i < entries.size(); ++i) {
        SDK::Actor* actor = entries[i].actor;
        const AABB& box = entries[i].box;

        addBoxEdges(static_cast<int>(i) == targetIndex ? indicatorLines : boxLines, box);

        const Vec3& pos = actor->getPos();
        const float height = box.higher.y - box.lower.y;
        const float centerX = (box.lower.x + box.higher.x) * 0.5f;
        const float centerZ = (box.lower.z + box.higher.z) * 0.5f;
        // Players are 1.8 tall with their eyes at 1.62, so 90% of the box
        // height puts the line at eye level for them and scales sensibly for
        // anything shorter or taller.
        const float eyeY = box.lower.y + height * 0.9f;

        if (drawEyeLine) {
            eyeLines.push_back({ { box.lower.x - eyeLineOverhang, eyeY, centerZ },
                                 { box.higher.x + eyeLineOverhang, eyeY, centerZ } });
            eyeLines.push_back({ { centerX, eyeY, box.lower.z - eyeLineOverhang },
                                 { centerX, eyeY, box.higher.z + eyeLineOverhang } });
        }

        if (drawLookingAt) {
            const Vec2 rot = actor->getRot();
            const Vec3 dir = lookingDirection(rot.x, rot.y);
            const Vec3 eyePoint { pos.x, eyeY, pos.z };
            lookLines.push_back({ eyePoint, { eyePoint.x + dir.x * lookingAtLength,
                                              eyePoint.y + dir.y * lookingAtLength,
                                              eyePoint.z + dir.z * lookingAtLength } });
        }
    }

    drawLines(screenContext, levelRenderer, boxLines, std::get<ColorValue>(boxColor).getMainColor());
    drawLines(screenContext, levelRenderer, indicatorLines,
              std::get<ColorValue>(hitIndicatorColor).getMainColor());
    drawLines(screenContext, levelRenderer, eyeLines, std::get<ColorValue>(eyeLineColor).getMainColor());
    drawLines(screenContext, levelRenderer, lookLines, std::get<ColorValue>(lookingAtColor).getMainColor());
}
