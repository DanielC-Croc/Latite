#pragma once
#include "client/feature/module/Module.h"

// Replaces the vanilla block selection with a custom outline and/or face
// overlay. The outline is drawn as a 3D box with real thickness, so it can be
// made thicker without relying on line width; the overlay can cover every face
// or only the face being looked at.
class BlockOutline final : public Module {
public:
    BlockOutline();

private:
    void onOutlineSelection(Event& ev);

    ValueType renderThrough = BoolValue(false);
    ValueType conformToShape = BoolValue(true);
    ValueType vanillaOutline = BoolValue(false);

    ValueType outline = BoolValue(true);
    ValueType outlineColor = ColorValue(0.f, 0.f, 0.f);
    ValueType outlineThickness = FloatValue(0.03f);

    ValueType overlay = BoolValue(false);
    ValueType faceOverlay = BoolValue(false);
    ValueType overlayColor = ColorValue(1.f, 1.f, 1.f, 0.5f);
};
