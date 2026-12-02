#include "pch.h"
#include "Hitboxes.h"
#include "client/event/events/LeaveGameEvent.h"
#include "client/event/events/RenderLevelEvent.h"
#include "client/event/events/TickEvent.h"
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
#include <limits>
#include <utility>
#include <vector>

namespace {
// How far the eye line sticks out past the box on each side.
constexpr float eyeLineOverhang = 0.05f;
// Length of the "looking at" line, in blocks.
constexpr float lookingAtLength = 3.f;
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
               const StoredColor& color, SDK::MaterialPtr* material) {
    if (!material || !material->self) return;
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

    SDK::MeshHelpers::renderMeshImmediately(ctx, tess, material);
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

// Use the view-matrix ray when it agrees with the player's look direction, and
// fall back to the look direction if the matrix is stale or uses a different
// axis convention. This keeps third-person/freelook camera aim while making
// first-person aiming work on builds where the matrix cannot be trusted.
Vec3 aimDirection(SDK::ClientInstance* client, SDK::LocalPlayer* self) {
    const Vec3 viewDir = cameraForward(client);
    if (!self || !self->actorRotation) return viewDir;

    const Vec2 rot = self->getRot();
    const Vec3 lookDir = lookingDirection(rot.y, rot.x).normalized();
    if (viewDir.magnitude() < 0.001f) return lookDir;

    const float alignment = viewDir.x * lookDir.x + viewDir.y * lookDir.y + viewDir.z * lookDir.z;
    return alignment > 0.5f ? viewDir : lookDir;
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
    addSetting("hitIndicator", L"Hit indicator", L"Highlight the entity under the crosshair.", hitIndicator);
    addSetting("hitIndicatorColor", L"Hit indicator colour", L"Colour of the highlighted box.", hitIndicatorColor,
               "hitIndicator");
    addSliderSetting("hitDistance", L"Hit distance", L"Maximum distance for the hit indicator, in blocks.",
                     hitDistance, FloatValue(1.f), FloatValue(8.f), FloatValue(1.f), "hitIndicator");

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
    listen<LeaveGameEvent>(static_cast<EventListenerFunc>(&Hitboxes::onLeaveGame));
    listen<TickEvent>(static_cast<EventListenerFunc>(&Hitboxes::onTick));
}

void Hitboxes::setEspOverride(EspOverride const& value) {
    esp = value;
}

void Hitboxes::onLeaveGame(Event&) {
    worldGone = true;
}

void Hitboxes::onTick(Event&) {
    // Ticks only run while a level is up, so the first one after leaving means
    // a new world is ready and the lists can be read again.
    worldGone = false;
}

void Hitboxes::onRenderLevel(Event& evGeneric) {
    if (worldGone) return;

    auto& ev = reinterpret_cast<RenderLevelEvent&>(evGeneric);

    SDK::LevelRenderer* levelRenderer = ev.getLevelRenderer();
    SDK::ScreenContext* screenContext = ev.getScreenContext();
    if (!levelRenderer || !screenContext || !screenContext->tess) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    SDK::Level* level = client->minecraft->getLevel();
    if (!level) return;

    SDK::LevelRendererPlayer* renderPlayer = levelRenderer->getLevelRendererPlayer();
    if (!renderPlayer) return;

    SDK::LocalPlayer* self = client->getLocalPlayer();
    // Without a local player there is no live world to draw in; this is also
    // the state the client is in while a world is being unloaded.
    if (!self) return;

    const bool includeItems = std::get<BoolValue>(items);
    // ESP's own Only players replaces this module's setting while it is on.
    const bool playersOnly = esp.active ? esp.playersOnly : std::get<BoolValue>(onlyPlayers).value;
    const bool hideInvisible = !(esp.active && esp.showInvisible);
    const bool drawEyeLine = std::get<BoolValue>(showEyeLine);
    const bool drawLookingAt = std::get<BoolValue>(showLookingAt);

    // Collect the boxes first: the hit indicator needs to know which one the
    // crosshair is on before anything is drawn. Render-time interpolation keeps
    // the boxes on moving entities instead of stepping once per tick.
    const float tickAlpha = client->minecraft->timer ? std::clamp(client->minecraft->timer->alpha, 0.f, 1.f) : 1.f;
    std::vector<BoxEntry> entries;
    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || actor == self) continue;

        // The list can still hold an actor the game has already freed while the
        // world is closing, so this is checked before anything is read from it.
        if (IsBadReadPtr(actor, sizeof(SDK::Actor))) continue;

        // Both components are dereferenced unguarded by Actor::getPos() and
        // getBoundingBox(), so an actor without them has to be skipped.
        if (!actor->aabbShape || !actor->stateVector) continue;

        // Spectators and invisible players are not rendered by the game, so
        // their boxes must not be drawn either, unless ESP asks for them.
        if (hideInvisible && actor->isInvisible()) continue;

        if (playersOnly && !actor->isPlayer()) continue;
        if (actor->isItem() && !includeItems) continue;

        AABB box = actor->getBoundingBox();
        if (box.higher.y - box.lower.y <= 0.01f || box.higher.x < box.lower.x ||
            box.higher.z < box.lower.z)
            continue;

        const Vec3& pos = actor->getPos();
        const Vec3& oldPos = actor->getPosOld();
        const Vec3 delta {
            std::lerp(oldPos.x, pos.x, tickAlpha) - pos.x,
            std::lerp(oldPos.y, pos.y, tickAlpha) - pos.y,
            std::lerp(oldPos.z, pos.z, tickAlpha) - pos.z,
        };
        // A freshly spawned actor can have a zero/garbage old position; do not
        // teleport its box across the world for one frame.
        if (std::fabs(delta.x) < 8.f && std::fabs(delta.y) < 8.f && std::fabs(delta.z) < 8.f) {
            box.lower.x += delta.x;
            box.lower.y += delta.y;
            box.lower.z += delta.z;
            box.higher.x += delta.x;
            box.higher.y += delta.y;
            box.higher.z += delta.z;
        }

        entries.push_back({ actor, box });
    }

    // Pick the entity under the crosshair first, so it can be highlighted in
    // its own colour instead of the normal box colour.
    int targetIndex = -1;
    if (std::get<BoolValue>(hitIndicator) && self) {
        // getOrigin() is the interpolated render camera, which is the eye used
        // by the crosshair in first person and the camera in third person.
        const Vec3 eye = renderPlayer->getOrigin();
        const Vec3 viewDir = aimDirection(client, self);
        const float reach = std::get<FloatValue>(hitDistance);

        SDK::HitResult* hitResult = level->getHitResult();
        const bool pickHitEntity = hitResult && hitResult->hitType == SDK::HitType::ENTITY;

        // A block reported by the game closer than a candidate means that
        // candidate is behind the block, so it cannot actually be hit.
        float wallDistance = std::numeric_limits<float>::max();
        if (hitResult && hitResult->hitType == SDK::HitType::BLOCK) {
            wallDistance = eye.distance(hitResult->hitPos);
        }

        // True hit indicator: the box under the crosshair, inside the reach
        // distance, and not hidden behind a block. Only one entity can be the
        // crosshair target, so the nearest box that qualifies wins. Two
        // independent aim tests are used: the camera/player ray, and the entity
        // hit point the game itself reported (mPos, not mRayDir).
        float bestDistance = reach;
        for (size_t i = 0; i < entries.size(); ++i) {
            const AABB& box = entries[i].box;
            bool aimed = false;
            float distance = 0.f;

            if (pickHitEntity && boxContainsPoint(box, hitResult->hitPos, pickPointTolerance)) {
                aimed = true;
                distance = distanceToBox(eye, box);
            }

            if (!aimed && rayHitsBox(eye, viewDir, box, bestDistance, distance)) {
                aimed = true;
            }

            // ESP deliberately reads through walls, so it drops the block occluder.
            const bool wallBlocked = !(esp.active && esp.throughWalls) && distance > wallDistance + 0.05f;
            if (aimed && distance <= bestDistance && !wallBlocked) {
                bestDistance = distance;
                targetIndex = static_cast<int>(i);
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

    // ESP with See through walls uses the same depthless material the block
    // outline and chunk borders use for their render-through option, and falls
    // back to the normal material if this build does not provide it, so a
    // missing material cannot blank the boxes entirely.
    SDK::MaterialPtr* material = SDK::MaterialPtr::getSelectionBoxMaterial();
    if (esp.active && esp.throughWalls) {
        if (auto* through = SDK::MaterialPtr::getUIColor(); through && through->self) material = through;
    }

    drawLines(screenContext, levelRenderer, boxLines, std::get<ColorValue>(boxColor).getMainColor(), material);
    drawLines(screenContext, levelRenderer, indicatorLines,
              std::get<ColorValue>(hitIndicatorColor).getMainColor(), material);
    drawLines(screenContext, levelRenderer, eyeLines, std::get<ColorValue>(eyeLineColor).getMainColor(), material);
    drawLines(screenContext, levelRenderer, lookLines, std::get<ColorValue>(lookingAtColor).getMainColor(),
              material);
}
