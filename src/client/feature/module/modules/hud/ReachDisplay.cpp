#include "pch.h"
#include "ReachDisplay.h"
#include "HudText.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/AttackEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/actor/Actor.h"
#include <algorithm>
#include <iomanip>
#include <sstream>

namespace {
constexpr auto showDuration = std::chrono::seconds(3);
}

ReachDisplay::ReachDisplay()
    : HUDModule("reachdisplay", L"Reach Display", L"Shows the reach of your last hit for a few seconds.",
                Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the counter.", plate);

    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the reach text.", textColor);
    addSetting("bold", L"Bold text", L"Draw the reach in a heavier weight.", bold);
    addSetting("includeMobs", L"Include mobs", L"Show reach for mobs as well as players.", includeMobs);
    addSetting("alwaysShow", L"Always show", L"Keep the counter visible even without a recent hit.", alwaysShow);
    addSetting("textOutput", L"Text Output", L"How the reach is written. Variables: {reach}", textOutput);

    Eventing::get().listen<AttackEvent, &ReachDisplay::onAttack>(this, 0, false);

    addSyncThemeSetting();
}

void ReachDisplay::onEnable() {
    lastReach = 0.f;
    hasHit = false;
    lastHit = {};
}

void ReachDisplay::onAttack(Event& evGeneric) {
    auto& ev = reinterpret_cast<AttackEvent&>(evGeneric);
    SDK::Actor* target = ev.getActor();
    if (!target) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::LocalPlayer* player = client ? client->getLocalPlayer() : nullptr;
    if (!player || target == player) return;

    if (!target->isPlayer() && !std::get<BoolValue>(includeMobs)) return;

    // Non-living actors (boats, item entities) have no attributes component,
    // and Actor::getHealth() dereferences it without a check.
    if (!target->getAttributesComponent()) return;

    const auto health = target->getHealth();
    if (!health || *health <= 0.f) return;

    // Only count hits the game accepts; attacks during the hurt cooldown deal
    // no damage and should not update the display.
    if (target->invulnerableTime > 0) return;

    const Vec3& pos = player->getPos();
    const Vec3 eye { pos.x, pos.y + 1.62f, pos.z };
    const AABB& box = target->getBoundingBox();

    // Distance to the closest point of the target's hitbox is what the game
    // actually checks for a hit, so it reads as the real reach.
    const Vec3 closest {
        std::clamp(eye.x, box.lower.x, box.higher.x),
        std::clamp(eye.y, box.lower.y, box.higher.y),
        std::clamp(eye.z, box.lower.z, box.higher.z),
    };

    lastReach = eye.distance(closest);
    hasHit = true;
    lastHit = std::chrono::steady_clock::now();
}

void ReachDisplay::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    (void)isDefault;

    const bool recent = hasHit && std::chrono::steady_clock::now() - lastHit < showDuration;

    // Stay collapsed outside the editor until there has been a recent hit.
    if (!recent && !inEditor && !std::get<BoolValue>(alwaysShow)) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    // Always show falls back to 0.00 once the last hit is stale, the same way
    // Combo Display shows 0 when there is no combo.
    const float shownReach = recent || inEditor ? lastReach : 0.f;

    std::wstringstream stream;
    stream << std::fixed << std::setprecision(2) << shownReach;
    const std::wstring text =
        hudtext::format(std::get<TextValue>(textOutput).str, { { L"reach", stream.str() } });
    if (text.empty()) {
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;

    constexpr float textSize = 22.f;
    const bool drawPlate = std::get<BoolValue>(plate);
    const float padX = drawPlate ? 7.f : 0.f;
    const float padY = drawPlate ? 3.f : 0.f;

    const Vec2 measured = ctx.getTextSize(text, font, textSize, false);
    d2d::Rect box { 0.f, 0.f, measured.x + padX * 2.f, measured.y + padY * 2.f };

    if (drawPlate) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    ctx.drawText(box, text, std::get<ColorValue>(textColor).getMainColor(), font, textSize,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;

    ctx.flush();
}
