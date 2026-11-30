#include "pch.h"
#include "ChunkBorders.h"
#include "client/event/events/RenderLevelEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/client/renderer/MaterialPtr.h"
#include "mc/common/client/renderer/game/LevelRenderer.h"
#include "mc/common/client/renderer/game/LevelRendererPlayer.h"
#include "mc/common/client/renderer/screen/ScreenContext.h"
#include "util/DrawUtil3D.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace {
constexpr float chunkSize = 16.f;
constexpr float minY = -64.f;
constexpr float maxY = 320.f;
// The wall grid is drawn every two blocks, like Latite's original module.
constexpr float gridStep = 2.f;

using Line = std::pair<Vec3, Vec3>;

void addLine(std::vector<Line>& lines, Vec3 const& a, Vec3 const& b) {
    lines.push_back({ a, b });
}

// Horizontal lines up the face plus vertical subdivisions along it.
void addFaceGrid(std::vector<Line>& lines, float x1, float z1, float x2, float z2) {
    for (float y = minY + gridStep; y <= maxY; y += gridStep) {
        addLine(lines, { x1, y, z1 }, { x2, y, z2 });
    }

    if (std::abs(x2 - x1) > 0.001f) {
        const float from = (std::min)(x1, x2);
        const float to = (std::max)(x1, x2);
        for (float x = from + gridStep; x < to; x += gridStep) {
            addLine(lines, { x, minY, z1 }, { x, maxY, z1 });
        }
    } else {
        const float from = (std::min)(z1, z2);
        const float to = (std::max)(z1, z2);
        for (float z = from + gridStep; z < to; z += gridStep) {
            addLine(lines, { x1, minY, z }, { x1, maxY, z });
        }
    }
}

void drawLines(MCDrawUtil3D& dc, std::vector<Line> const& lines, d2d::Color const& color,
               SDK::ScreenContext* screenContext, StoredColor const& shaderColor) {
    if (lines.empty()) return;

    for (auto const& [a, b] : lines) {
        dc.drawLine(a, b, color);
    }

    // Every drawLine resets shaderColor to white; set the picked RGBA once the
    // whole mesh is built, then flush it as one draw.
    *screenContext->shaderColor = { shaderColor.r, shaderColor.g, shaderColor.b, shaderColor.a };
    dc.flush();
}
} // namespace

ChunkBorders::ChunkBorders()
    : Module("chunkBorders", LocalizeString::get("client.module.chunkBorders.name"),
             LocalizeString::get("client.module.chunkBorders.desc"), Module::GAME) {
    addSetting("renderThrough", L"Render Through", L"Draw the chunk borders through blocks.", renderThrough);
    addSetting("color", L"Color", L"Chunk border color.", color);
    addSetting("showGrid", L"Show grid", L"Draw the 2-block grid on the current chunk's walls.", showGrid);

    listen<RenderLevelEvent>((EventListenerFunc)&ChunkBorders::onRenderLevel);
}

void ChunkBorders::onRenderLevel(Event& evGeneric) {
    auto& ev = reinterpret_cast<RenderLevelEvent&>(evGeneric);

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->levelRenderer) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    if (!player) return;

    SDK::ScreenContext* screenContext = ev.getScreenContext();
    if (!screenContext || !screenContext->tess) return;

    if (!client->levelRenderer->getLevelRendererPlayer()) return;

    SDK::MaterialPtr* material = std::get<BoolValue>(renderThrough)
                                     ? SDK::MaterialPtr::getUIColor()
                                     : SDK::MaterialPtr::getColoredDepthMaterial();
    if (!material || !material->self) return;

    MCDrawUtil3D dc { client->levelRenderer, screenContext, material };

    const Vec3 pos = player->getPos();
    const float baseX = std::floor(pos.x / chunkSize) * chunkSize;
    const float baseZ = std::floor(pos.z / chunkSize) * chunkSize;

    const StoredColor picked = std::get<ColorValue>(color).getMainColor();
    const d2d::Color lineColor(picked.r, picked.g, picked.b, picked.a);

    std::vector<Line> lines;
    lines.reserve(1024);

    // Four boundary lines in each direction cover the 3x3 chunks around the
    // player (the shared corners overlap, so 16 vertical lines total).
    for (int x = -1; x <= 2; ++x) {
        for (int z = -1; z <= 2; ++z) {
            const float worldX = baseX + static_cast<float>(x) * chunkSize;
            const float worldZ = baseZ + static_cast<float>(z) * chunkSize;
            addLine(lines, { worldX, minY, worldZ }, { worldX, maxY, worldZ });
        }
    }

    if (std::get<BoolValue>(showGrid)) {
        addFaceGrid(lines, baseX, baseZ, baseX + chunkSize, baseZ);
        addFaceGrid(lines, baseX + chunkSize, baseZ, baseX + chunkSize, baseZ + chunkSize);
        addFaceGrid(lines, baseX + chunkSize, baseZ + chunkSize, baseX, baseZ + chunkSize);
        addFaceGrid(lines, baseX, baseZ + chunkSize, baseX, baseZ);
    }

    drawLines(dc, lines, lineColor, screenContext, picked);
}
