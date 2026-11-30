#include "pch.h"
#include "BlockOutline.h"
#include "client/event/events/OutlineSelectionEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/renderer/MaterialPtr.h"
#include "mc/common/world/level/BlockSource.h"
#include "mc/common/world/level/block/Block.h"
#include "mc/common/client/renderer/game/LevelRenderer.h"
#include "mc/common/client/renderer/game/LevelRendererPlayer.h"
#include "mc/common/client/renderer/screen/ScreenContext.h"
#include "mc/common/world/level/HitResult.h"
#include "mc/common/world/level/Level.h"
#include "util/DrawUtil3D.h"
#include <cmath>

namespace {
// Draws one box edge as a camera-facing ribbon of the requested width. One
// quad per edge keeps the configured alpha exact; a 3D tube would blend
// several of its own faces over each other and darken the outline.
void addEdge(MCDrawUtil3D& dc, Vec3 const& a, Vec3 const& b, Vec3 const& camera, float half,
             StoredColor const& color) {
    const Vec3 dir { b.x - a.x, b.y - a.y, b.z - a.z };
    const Vec3 mid { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f };
    const Vec3 view { mid.x - camera.x, mid.y - camera.y, mid.z - camera.z };

    Vec3 side { dir.y * view.z - dir.z * view.y, dir.z * view.x - dir.x * view.z,
                dir.x * view.y - dir.y * view.x };

    float length = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
    if (length < 1e-4f) {
        // Looking straight down the edge; any perpendicular will do.
        side = std::abs(dir.y) < 0.9f ? Vec3 { dir.z, 0.f, -dir.x } : Vec3 { dir.y, -dir.x, 0.f };
        length = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
        if (length < 1e-4f) return;
    }

    const float scale = half / length;
    const Vec3 offset { side.x * scale, side.y * scale, side.z * scale };

    dc.fillQuadSingleSided({ a.x + offset.x, a.y + offset.y, a.z + offset.z },
                           { a.x - offset.x, a.y - offset.y, a.z - offset.z },
                           { b.x - offset.x, b.y - offset.y, b.z - offset.z },
                           { b.x + offset.x, b.y + offset.y, b.z + offset.z }, color);
}

void drawBox(MCDrawUtil3D& dc, AABB const& box, Vec3 const& camera, StoredColor const& color,
             float thickness) {
    const float half = thickness * 0.5f;
    const Vec3 lo = box.lower;
    const Vec3 hi = box.higher;

    // Edges along X.
    addEdge(dc, { lo.x, lo.y, lo.z }, { hi.x, lo.y, lo.z }, camera, half, color);
    addEdge(dc, { lo.x, lo.y, hi.z }, { hi.x, lo.y, hi.z }, camera, half, color);
    addEdge(dc, { lo.x, hi.y, lo.z }, { hi.x, hi.y, lo.z }, camera, half, color);
    addEdge(dc, { lo.x, hi.y, hi.z }, { hi.x, hi.y, hi.z }, camera, half, color);

    // Edges along Y.
    addEdge(dc, { lo.x, lo.y, lo.z }, { lo.x, hi.y, lo.z }, camera, half, color);
    addEdge(dc, { hi.x, lo.y, lo.z }, { hi.x, hi.y, lo.z }, camera, half, color);
    addEdge(dc, { lo.x, lo.y, hi.z }, { lo.x, hi.y, hi.z }, camera, half, color);
    addEdge(dc, { hi.x, lo.y, hi.z }, { hi.x, hi.y, hi.z }, camera, half, color);

    // Edges along Z.
    addEdge(dc, { lo.x, lo.y, lo.z }, { lo.x, lo.y, hi.z }, camera, half, color);
    addEdge(dc, { hi.x, lo.y, lo.z }, { hi.x, lo.y, hi.z }, camera, half, color);
    addEdge(dc, { lo.x, hi.y, lo.z }, { lo.x, hi.y, hi.z }, camera, half, color);
    addEdge(dc, { hi.x, hi.y, lo.z }, { hi.x, hi.y, hi.z }, camera, half, color);
}
// BlockType's virtual table puts getOutline after addAABBs. The class name is
// still BlockLegacy on this game build. The call is guarded so an unexpected
// build falls back to the full block instead of taking the renderer down.
using GetOutlineFn = AABB const&(__fastcall*)(void*, SDK::Block const&, SDK::BlockSource const&,
                                              BlockPos const&, AABB&);

struct BlockLegacyVTable {
    void* destructor;
    void* getNextBlockPermutation;
    void* hasTag;
    void* clip;
    void* getCollisionShape;
    void* getCollisionShapeForCamera;
    void* addCollisionShapes;
    void* addAABBs;
    GetOutlineFn getOutline;
};

static_assert(offsetof(BlockLegacyVTable, getOutline) == 8 * sizeof(void*));

bool callBlockOutline(void* legacy, SDK::Block const& block, SDK::BlockSource const& region, BlockPos const& pos,
                      AABB& out) {
    if (!legacy || IsBadReadPtr(legacy, sizeof(void*))) return false;

    auto* vtable = *reinterpret_cast<BlockLegacyVTable**>(legacy);
    if (!vtable || IsBadReadPtr(vtable, sizeof(BlockLegacyVTable))) return false;

    const auto getOutline = vtable->getOutline;
    if (!getOutline || IsBadCodePtr(reinterpret_cast<FARPROC>(getOutline))) return false;

    __try {
        AABB buffer { { 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f } };
        const AABB& result = getOutline(legacy, block, region, pos, buffer);
        out = result;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool validShape(AABB const& box) {
    const Vec3& lo = box.lower;
    const Vec3& hi = box.higher;
    if (!std::isfinite(lo.x) || !std::isfinite(lo.y) || !std::isfinite(lo.z) || !std::isfinite(hi.x) ||
        !std::isfinite(hi.y) || !std::isfinite(hi.z)) {
        return false;
    }

    return hi.x >= lo.x && hi.y >= lo.y && hi.z >= lo.z &&
           (hi.x - lo.x > 0.001f || hi.y - lo.y > 0.001f || hi.z - lo.z > 0.001f);
}

bool overlapsBlock(AABB const& shape, AABB const& block) {
    constexpr float margin = 0.01f;
    return shape.higher.x > block.lower.x - margin && shape.lower.x < block.higher.x + margin &&
           shape.higher.y > block.lower.y - margin && shape.lower.y < block.higher.y + margin &&
           shape.higher.z > block.lower.z - margin && shape.lower.z < block.higher.z + margin;
}

AABB blockShape(SDK::Block* block, SDK::BlockSource* region, BlockPos const& pos) {
    const AABB full { { static_cast<float>(pos.x), static_cast<float>(pos.y), static_cast<float>(pos.z) },
                      { static_cast<float>(pos.x) + 1.f, static_cast<float>(pos.y) + 1.f,
                        static_cast<float>(pos.z) + 1.f } };
    if (!block || !region) return full;

    AABB shape { { 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f } };
    if (!callBlockOutline(block->getBlockType(), *block, *region, pos, shape) || !validShape(shape)) return full;

    // Some builds return the shape in block-local space; others already add the
    // block position. Accept either by translating only when it misses the block.
    if (!overlapsBlock(shape, full)) {
        const float baseX = static_cast<float>(pos.x);
        const float baseY = static_cast<float>(pos.y);
        const float baseZ = static_cast<float>(pos.z);
        shape.lower.x += baseX;
        shape.lower.y += baseY;
        shape.lower.z += baseZ;
        shape.higher.x += baseX;
        shape.higher.y += baseY;
        shape.higher.z += baseZ;
    }

    return overlapsBlock(shape, full) ? shape : full;
}

AABB expandBox(AABB const& box, float amount) {
    return { { box.lower.x - amount, box.lower.y - amount, box.lower.z - amount },
             { box.higher.x + amount, box.higher.y + amount, box.higher.z + amount } };
}
} // namespace

BlockOutline::BlockOutline()
    : Module("blockOutline", LocalizeString::get("client.module.blockOutline.name"),
             LocalizeString::get("client.module.blockOutline.desc"), Module::GAME) {
    addSetting("renderThrough", LocalizeString::get("client.module.blockOutline.renderThrough.name"),
               LocalizeString::get("client.module.blockOutline.renderThrough.desc"), renderThrough);
    addSetting("conformToShape", L"Conform to block shape",
               L"Use the block's actual outline shape (signs, slabs, fences) instead of the full block.",
               conformToShape);

    addSetting("vanillaOutline", LocalizeString::get("client.module.blockOutline.vanillaOutline.name"),
               LocalizeString::get("client.module.blockOutline.vanillaOutline.desc"), vanillaOutline);
    addSetting("outline", LocalizeString::get("client.module.blockOutline.outline.name"),
               LocalizeString::get("client.module.blockOutline.outline.desc"), outline, "vanillaOutline"_isfalse);
    addSetting("outlineColor", LocalizeString::get("client.module.blockOutline.outlineColor.name"),
               LocalizeString::get("client.module.blockOutline.outlineColor.desc"), outlineColor, "outline");
    addSliderSetting("outlineThickness", L"Thickness", L"How thick the outline is, in blocks.", outlineThickness,
                     FloatValue(0.01f), FloatValue(0.2f), FloatValue(0.01f), "outline");

    addSetting("overlay", LocalizeString::get("client.module.blockOutline.overlay.name"),
               LocalizeString::get("client.module.blockOutline.overlay.desc"), overlay);
    addSetting("faceOverlay", LocalizeString::get("client.module.blockOutline.faceOverlay.name"),
               LocalizeString::get("client.module.blockOutline.faceOverlay.desc"), faceOverlay, "overlay");
    addSetting("overlayColor", LocalizeString::get("client.module.blockOutline.overlayColor.name"),
               LocalizeString::get("client.module.blockOutline.overlayColor.desc"), overlayColor, "overlay");

    listen<OutlineSelectionEvent>((EventListenerFunc)&BlockOutline::onOutlineSelection, false, 1);
}

void BlockOutline::onOutlineSelection(Event& evGeneric) {
    auto& ev = reinterpret_cast<OutlineSelectionEvent&>(evGeneric);
    if (!std::get<BoolValue>(vanillaOutline)) ev.setCancelled();

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft || !client->levelRenderer) return;

    SDK::Level* level = client->minecraft->getLevel();
    if (!level) return;

    SDK::HitResult* hitResult = level->getHitResult();
    if (!hitResult || hitResult->hitType != SDK::HitType::BLOCK) return;

    SDK::LevelRendererPlayer* player = client->levelRenderer->getLevelRendererPlayer();
    SDK::ScreenContext* screenContext = SDK::ScreenContext::instance3d;
    if (!player || !screenContext || !screenContext->tess) return;

    // The selection overlay material samples its own fixed-alpha texture and
    // ignores vertex colours, so use a current-colour material and drive the
    // final RGBA through shaderColor instead.
    SDK::MaterialPtr* material = std::get<BoolValue>(renderThrough)
                                     ? SDK::MaterialPtr::getUIColor()
                                     : SDK::MaterialPtr::getColoredDepthMaterial();
    if (!material || !material->self) return;

    MCDrawUtil3D dc { client->levelRenderer, screenContext, material };
    const AABB shape = std::get<BoolValue>(conformToShape)
                           ? blockShape(ev.getBlock(), ev.getRegion(), ev.getBlockPos())
                           : ev.getBoundingBox();
    const StoredColor outlineCol = std::get<ColorValue>(outlineColor).getMainColor();
    const StoredColor overlayCol = std::get<ColorValue>(overlayColor).getMainColor();

    // Nudge custom geometry just outside the block so it cannot z-fight with
    // the block surface it is outlining.
    constexpr float surfaceOffset = 0.001f;
    const AABB drawShape = expandBox(shape, surfaceOffset);

    if (std::get<BoolValue>(outline)) {
        drawBox(dc, drawShape, player->getOrigin(), outlineCol, std::get<FloatValue>(outlineThickness));
        *screenContext->shaderColor = { outlineCol.r, outlineCol.g, outlineCol.b, outlineCol.a };
        dc.flush();
    }

    if (std::get<BoolValue>(overlay)) {
        const float x0 = drawShape.lower.x;
        const float x1 = drawShape.higher.x;
        const float y0 = drawShape.lower.y;
        const float y1 = drawShape.higher.y;
        const float z0 = drawShape.lower.z;
        const float z1 = drawShape.higher.z;

        auto face = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) { dc.fillQuadSingleSided(a, b, c, d, overlayCol); };

        auto drawUp = [&]() { face({ x0, y1, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 }); };
        auto drawDown = [&]() { face({ x0, y0, z0 }, { x1, y0, z0 }, { x1, y0, z1 }, { x0, y0, z1 }); };
        auto drawEast = [&]() { face({ x1, y0, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x1, y0, z1 }); };
        auto drawWest = [&]() { face({ x0, y0, z0 }, { x0, y1, z0 }, { x0, y1, z1 }, { x0, y0, z1 }); };
        auto drawSouth = [&]() { face({ x0, y0, z1 }, { x0, y1, z1 }, { x1, y1, z1 }, { x1, y0, z1 }); };
        auto drawNorth = [&]() { face({ x0, y0, z0 }, { x0, y1, z0 }, { x1, y1, z0 }, { x1, y0, z0 }); };

        // HitResult face order: 0 down, 1 up, 2 north, 3 south, 4 west, 5 east.
        if (std::get<BoolValue>(faceOverlay)) {
            switch (hitResult->face) {
            case 0:
                drawDown();
                break;
            case 1:
                drawUp();
                break;
            case 2:
                drawNorth();
                break;
            case 3:
                drawSouth();
                break;
            case 4:
                drawWest();
                break;
            case 5:
                drawEast();
                break;
            default:
                break;
            }
        } else {
            drawNorth();
            drawEast();
            drawSouth();
            drawWest();
            drawUp();
            drawDown();
        }

        *screenContext->shaderColor = { overlayCol.r, overlayCol.g, overlayCol.b, overlayCol.a };
        dc.flush();
    }
}
