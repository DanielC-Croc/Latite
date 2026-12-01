#include "pch.h"
#include "PlayerNotifier.h"
#include "client/Latite.h"
#include "client/event/events/LeaveGameEvent.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "client/event/events/TickEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/game/MinecraftGame.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/actor/Actor.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/level/Dimension.h"
#include "mc/common/world/level/Level.h"
#include "util/DrawContext.h"
#include "util/Util.h"
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace {
    // Minecraft titles fade in and out; the same short ramps keep this from
    // popping on screen.
    constexpr float fadeInSeconds = 0.25f;
    constexpr float fadeOutSeconds = 0.5f;

    // Beyond three names the line stops being readable at a glance.
    constexpr size_t maxNames = 3;

    std::wstring buildTitle(std::vector<std::string> const& names) {
        std::wstring text = L"An operator is nearby: ";

        const size_t shown = (std::min)(names.size(), maxNames);
        for (size_t i = 0; i < shown; ++i) {
            if (i != 0) text += L", ";
            text += util::StrToWStr(names[i]);
        }

        if (names.size() > shown) {
            text += L" +";
            text += std::to_wstring(names.size() - shown);
        }

        return text;
    }
}

PlayerNotifier::PlayerNotifier()
    : Module("playernotifier", L"Player Notifier",
             L"Shows a title reading \"An operator is nearby: <name>\" while an operator is close, so staff "
             L"entering the area is noticed without watching the player list.",
             Module::DEVELOPMENT) {
    addSliderSetting("range", L"Range", L"How close an operator has to be for the alert, in blocks.", range,
                     FloatValue(8.f), FloatValue(128.f), FloatValue(4.f));
    addSliderSetting("alertTime", L"Alert time", L"How long the title stays after the operator leaves range.",
                     alertTime, FloatValue(1.f), FloatValue(10.f), FloatValue(1.f));

    listen<TickEvent>(static_cast<EventListenerFunc>(&PlayerNotifier::onTick));
    listen<RenderOverlayEvent>(static_cast<EventListenerFunc>(&PlayerNotifier::onRender));
    listen<LeaveGameEvent>(static_cast<EventListenerFunc>(&PlayerNotifier::onLeaveGame));

    // Parked 2026-12-01: the alert depends on Actor::getCommandPermissionLevel()
    // for remote players, which never got a passing in-game check next to a real
    // operator. Keep the code for a rework, but file it with the other broken
    // modules instead of leaving it in Testing.
    markNotWorking();
}

void PlayerNotifier::onEnable() {
    std::lock_guard lock(stateMutex);
    resetLocked();
}

void PlayerNotifier::onDisable() {
    std::lock_guard lock(stateMutex);
    resetLocked();
}

void PlayerNotifier::resetLocked() {
    nearby.clear();
    title.clear();
    shownSince = {};
    shownUntil = {};
}

void PlayerNotifier::onLeaveGame(Event&) {
    std::lock_guard lock(stateMutex);
    resetLocked();
}

void PlayerNotifier::onTick(Event& evGeneric) {
    if (Latite::get().isEjectQueued()) {
        std::lock_guard lock(stateMutex);
        resetLocked();
        return;
    }

    auto& ev = reinterpret_cast<TickEvent&>(evGeneric);
    SDK::Level* level = ev.getLevel();
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    // A queued tick can carry a level the client has already left; iterating its
    // actor list there walks memory the game is tearing down.
    if (!level || !client || !client->minecraft || client->minecraft->getLevel() != level) {
        std::lock_guard lock(stateMutex);
        resetLocked();
        return;
    }

    SDK::LocalPlayer* self = client->getLocalPlayer();
    if (!self || !self->stateVector) {
        std::lock_guard lock(stateMutex);
        resetLocked();
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    const float maxRange = std::get<FloatValue>(range);
    const Vec3 selfPos = self->getPos();

    std::vector<Alert> found;
    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || actor == self || !actor->isPlayer()) continue;

        // Player's fields and Actor::getPos() are dereferenced unguarded.
        if (IsBadReadPtr(actor, sizeof(SDK::Player)) || !actor->stateVector) continue;

        // Permission level 0 is a normal player; anything above is an operator
        // or a higher staff tier, which is what this alert is for.
        if (actor->getCommandPermissionLevel() <= 0) continue;

        // Operators in another dimension are not nearby, even when the
        // coordinates happen to line up. Compare names, not pointers: the
        // client does not guarantee one Dimension object per dimension.
        SDK::Dimension* mine = self->dimension.get();
        SDK::Dimension* theirs = actor->dimension.get();
        if (!mine || !theirs) continue;
        if (mine != theirs && mine->dimensionName != theirs->dimensionName) continue;

        auto* player = reinterpret_cast<SDK::Player*>(actor);
        if (player->playerName.empty()) continue;

        const float distance = selfPos.distance(player->getPos());
        if (distance > maxRange) continue;

        found.push_back({ player->playerName, distance });
    }

    std::sort(found.begin(), found.end(), [](Alert const& left, Alert const& right) {
        return left.distance < right.distance;
    });

    std::lock_guard lock(stateMutex);

    if (found.empty()) {
        nearby.clear();
        return;
    }

    // A fresh alert fades in; one that was already showing keeps its start time
    // so the title does not blink while more operators walk into range.
    if (nearby.empty()) shownSince = now;

    const float hold = std::get<FloatValue>(alertTime);
    shownUntil = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                          std::chrono::duration<float>(hold));

    std::vector<std::string> names;
    names.reserve(found.size());
    for (auto const& alert : found) names.push_back(alert.name);
    title = buildTitle(names);

    nearby = std::move(found);
}

void PlayerNotifier::onRender(Event& evGeneric) {
    if (Latite::get().isEjectQueued()) return;

    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    if (!ev.getDeviceContext()) return;

    // Titles are part of the in-game HUD; an open menu or inventory draws over
    // them, so stay out of the way until the cursor is grabbed again.
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || !client->minecraftGame->isCursorGrabbed()) return;

    std::wstring text;
    float alpha = 1.f;
    {
        std::lock_guard lock(stateMutex);
        if (title.empty()) return;

        const auto now = std::chrono::steady_clock::now();

        // Nothing in range any more: stay for Alert time, then fade over the
        // final half second.
        if (nearby.empty() && now >= shownUntil) {
            title.clear();
            return;
        }

        if (nearby.empty()) {
            const float remaining = std::chrono::duration<float>(shownUntil - now).count();
            alpha = std::clamp(remaining / fadeOutSeconds, 0.f, 1.f);
        } else {
            const float elapsed = std::chrono::duration<float>(now - shownSince).count();
            alpha = std::clamp(elapsed / fadeInSeconds, 0.f, 1.f);
        }

        if (alpha <= 0.01f) return;
        text = title;
    }

    const D2D1_SIZE_F screen = Latite::getRenderer().getScreenSize();
    if (screen.width <= 0.f || screen.height <= 0.f || text.empty()) return;

    // Sized from the window height so it reads the same at 1080p and 4K, and
    // placed in the upper fifth of the screen like the game's own /title text.
    const float size = std::clamp(screen.height * 0.045f, 26.f, 64.f);
    const float top = screen.height * 0.16f;
    d2d::Rect box { 0.f, top, screen.width, top + size * 1.5f };

    const float offset = (std::max)(1.f, size * 0.055f);
    d2d::Rect shadowBox { box.left + offset, box.top + offset, box.right + offset, box.bottom + offset };

    D2DUtil dc;
    dc.drawText(shadowBox, text, d2d::Color { 0.f, 0.f, 0.f, 0.75f * alpha }, Renderer::FontSelection::PrimaryBold,
                size, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    dc.drawText(box, text, d2d::Color { 1.f, 1.f, 1.f, alpha }, Renderer::FontSelection::PrimaryBold, size,
                DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
}
