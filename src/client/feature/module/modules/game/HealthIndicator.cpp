#include "pch.h"
#include "HealthIndicator.h"
#include "SightUtil.h"
#include "util/DrawContext.h"
#include "util/WorldToScreen.h"
#include "client/event/Eventing.h"
#include "client/event/events/LeaveGameEvent.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "client/event/events/TickEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/actor/Actor.h"
#include <algorithm>
#include <cmath>

namespace {
    // Red below half health, yellow around the middle, green when full.
    d2d::Color healthColor(float fraction) {
        const d2d::Color low { 0.92f, 0.16f, 0.16f, 1.f };
        const d2d::Color mid { 0.96f, 0.78f, 0.18f, 1.f };
        const d2d::Color high { 0.30f, 0.86f, 0.36f, 1.f };

        const d2d::Color& from = fraction <= 0.5f ? low : mid;
        const d2d::Color& to = fraction <= 0.5f ? mid : high;
        const float t = fraction <= 0.5f ? fraction * 2.f : (fraction - 0.5f) * 2.f;

        return d2d::Color { from.r + (to.r - from.r) * t, from.g + (to.g - from.g) * t,
                            from.b + (to.b - from.b) * t, 1.f };
    }
}

HealthIndicator::HealthIndicator()
    : Module("healthindicator", L"Health Indicator", L"Shows entity health above their heads.",
             Module::GAME) {
    Eventing::get().listen<RenderOverlayEvent, &HealthIndicator::onRenderOverlay>(this, 4, true);
    listen<LeaveGameEvent>(static_cast<EventListenerFunc>(&HealthIndicator::onLeaveGame));
    listen<TickEvent>(static_cast<EventListenerFunc>(&HealthIndicator::onTick));

    addSliderSetting("range", L"Range", L"How far away health is shown.", range, FloatValue(4.f),
                     FloatValue(96.f), FloatValue(1.f));
    addSetting("onlyPlayers", L"Only players", L"Only show health above players.", onlyPlayers);
    addSliderSetting("width", L"Bar width", L"Width of the health bar, in pixels.", width, FloatValue(16.f),
                     FloatValue(120.f), FloatValue(2.f));
    addSliderSetting("height", L"Bar height", L"Thickness of the health bar, in pixels.", height, FloatValue(2.f),
                     FloatValue(10.f), FloatValue(1.f));
    addSliderSetting("opacity", L"Opacity", L"How solid the health bar is.", opacity, FloatValue(0.05f),
                     FloatValue(1.f), FloatValue(0.05f));
}

void HealthIndicator::setEspOverride(EspOverride const& value) {
    esp = value;
}

void HealthIndicator::onLeaveGame(Event&) {
    worldGone = true;
}

void HealthIndicator::onTick(Event&) {
    worldGone = false;
}

void HealthIndicator::onRenderOverlay(Event& evGeneric) {
    if (!isEnabled()) return;
    if (worldGone) return;

    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    if (!ev.getDeviceContext()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    SDK::Level* level = client->minecraft->getLevel();
    if (!player || !level) return;

    const float maxRange = std::get<FloatValue>(range);
    const bool playersOnly = esp.active ? esp.playersOnly : std::get<BoolValue>(onlyPlayers).value;
    const float barWidth = std::get<FloatValue>(width);
    const float barHeight = std::get<FloatValue>(height);
    const float barOpacity = std::clamp(static_cast<float>(std::get<FloatValue>(opacity)), 0.f, 1.f);
    const Vec3 playerPos = player->getPos();

    D2DUtil dc;

    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || IsBadReadPtr(actor, sizeof(SDK::Actor)) || actor == player) continue;

        // getPos() and getBoundingBox() dereference these unguarded.
        if (!actor->stateVector || !actor->aabbShape) continue;

        // Spectators and invisible entities are not rendered by the game, so
        // their bars stay hidden unless ESP asks for them.
        if (!(esp.active && esp.showInvisible) && sight::isHiddenActor(actor)) continue;

        if (playersOnly && !actor->isPlayer()) continue;

        // Non-living actors (items, boats, ...) have no attributes component,
        // and Actor::getHealth() dereferences it without a check.
        if (!actor->getAttributesComponent()) continue;

        const auto health = actor->getHealth();
        const auto maxHealth = actor->getMaxHealth();
        if (!health || !maxHealth || !std::isfinite(*health) || !std::isfinite(*maxHealth) ||
            *maxHealth <= 0.f || *health <= 0.f)
            continue;

        const Vec3 pos = actor->getPos();
        if (!(esp.active && esp.throughWalls) && playerPos.distance(pos) > maxRange) continue;

        const AABB& box = actor->getBoundingBox();
        auto screen = WorldToScreen::convert(Vec3 { (box.lower.x + box.higher.x) * 0.5f, box.higher.y + 0.4f,
                                                    (box.lower.z + box.higher.z) * 0.5f });
        if (!screen) continue;

        const float fraction = std::clamp(*health / *maxHealth, 0.f, 1.f);
        const float left = screen->x - barWidth * 0.5f;
        const float top = screen->y - barHeight * 0.5f;

        // Dark backing makes the bar readable against the sky and bright blocks.
        const d2d::Rect background { left - 1.f, top - 1.f, left + barWidth + 1.f, top + barHeight + 1.f };
        dc.fillRoundedRectangle(background, d2d::Color { 0.f, 0.f, 0.f, 0.65f * barOpacity },
                                (barHeight + 2.f) * 0.5f);

        if (fraction <= 0.f) continue;

        const float fillWidth = barWidth * fraction;
        const float radius = (std::min)(barHeight * 0.5f, fillWidth * 0.5f);
        d2d::Color fill = healthColor(fraction);
        fill.a = barOpacity;
        dc.fillRoundedRectangle(d2d::Rect { left, top, left + fillWidth, top + barHeight }, fill, radius);
    }
}
