#include "pch.h"
#include "TntTimer.h"
#include "../hud/HudText.h"
#include "util/DrawContext.h"
#include "util/WorldToScreen.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/actor/Actor.h"
#include <string>

namespace {
    std::string lower(std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return text;
    }

    bool isTnt(SDK::Actor* actor) {
        if (!actor || IsBadReadPtr(actor, sizeof(SDK::Actor))) return false;

        const std::string name = lower(actor->getEntityTypeName());
        if (name.find("tnt") != std::string::npos) return true;

        const std::string key = lower(actor->getEntityLocalizationKey());
        return key.find("tnt") != std::string::npos;
    }
}

TntTimer::TntTimer()
    : Module("tnttimer", L"TNT Timer", L"Shows the fuse time above primed TNT.", Module::GAME) {
    Eventing::get().listen<RenderOverlayEvent, &TntTimer::onRenderOverlay>(this, 4, true);

    addSliderSetting("range", L"Range", L"How far away TNT is labelled.", range, FloatValue(4.f), FloatValue(96.f),
                     FloatValue(1.f));
    addSliderSetting("fuseTicks", L"Fuse ticks", L"How long primed TNT burns for, in ticks.", fuseTicks,
                     FloatValue(20.f), FloatValue(200.f), FloatValue(1.f));
    addSliderSetting("size", L"Text size", L"Size of the label.", size, FloatValue(8.f), FloatValue(32.f),
                     FloatValue(1.f));
    addSetting("textColor", L"Text colour", L"Colour of the timer.", textColor);
    addSetting("plate", L"Plate", L"Draw a small dark background behind the timer.", plate);
    addSetting("textOutput", L"Text Output", L"How the time is written. Variables: {time}", textOutput);
}

void TntTimer::onRenderOverlay(Event& evGeneric) {
    if (!isEnabled()) return;

    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    if (!ev.getDeviceContext()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    SDK::Level* level = client->minecraft->getLevel();
    if (!player || !level) return;

    const auto& pattern = std::get<TextValue>(textOutput).str;
    const float maxRange = std::get<FloatValue>(range);
    const int fuse = static_cast<int>(std::get<FloatValue>(fuseTicks));
    const float fontSize = std::get<FloatValue>(size);
    const bool drawPlate = std::get<BoolValue>(plate).value;
    const d2d::Color color = std::get<ColorValue>(textColor).getMainColor();
    const Vec3 playerPos = player->getPos();

    D2DUtil dc;

    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!isTnt(actor)) continue;

        // Primed TNT is spawned already ticking, so the fuse is the fuse length
        // minus the ticks the entity has existed for.
        const int remainingTicks = fuse - actor->ticksExisted;
        if (remainingTicks <= 0 || remainingTicks > fuse) continue;

        const Vec3 pos = actor->getPos();
        if (playerPos.distance(pos) > maxRange) continue;

        auto screen = WorldToScreen::convert(Vec3 { pos.x, pos.y + 1.2f, pos.z });
        if (!screen) continue;

        const float seconds = static_cast<float>(remainingTicks) / 20.f;
        const std::wstring text = hudtext::format(pattern, { { L"time", std::format(L"{:.1f}", seconds) } });
        if (text.empty()) continue;

        const Vec2 measured = dc.getTextSize(text, Renderer::FontSelection::PrimaryRegular, fontSize, false);
        const float left = screen->x - measured.x * 0.5f;
        const float top = screen->y - measured.y;
        d2d::Rect box { left, top, left + measured.x, top + measured.y };

        if (drawPlate) {
            d2d::Rect plateRect { box.left - 3.f, box.top - 1.f, box.right + 3.f, box.bottom + 1.f };
            dc.fillRoundedRectangle(plateRect, d2d::Color(0.f, 0.f, 0.f, 0.55f), 3.f);
        }

        dc.drawText(box, text, color, Renderer::FontSelection::PrimaryRegular, fontSize,
                    DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }
}
