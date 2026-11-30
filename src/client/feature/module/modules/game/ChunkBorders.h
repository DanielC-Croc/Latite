#pragma once
#include "client/feature/module/Module.h"

// Draws the 16x16 chunk grid around the player, with an optional 2-block wall
// grid on the current chunk. Ported from Latite's visual/ChunkBorders.
class ChunkBorders final : public Module {
public:
    ChunkBorders();

private:
    void onRenderLevel(Event& ev);

    ValueType renderThrough = BoolValue(false);
    ValueType color = ColorValue(1.f, 0.f, 0.f, 1.f);
    ValueType showGrid = BoolValue(true);
};
