#include "pch.h"
#include "Nametags.h"
#include "SightUtil.h"
#include "client/event/events/PacketReceiveEvent.h"
#include "client/event/events/RenderNameTagEvent.h"
#include "client/event/events/TickEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/network/NetworkSystem.h"
#include "mc/common/network/PacketSender.h"
#include "mc/common/network/packet/AnimatePacket.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/actor/Actor.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/level/Level.h"
#include <cmath>
#include <optional>
#include <string_view>

namespace {
    void replaceAll(std::string& text, std::string_view token, std::string const& value) {
        if (token.empty()) return;

        size_t pos = 0;
        while ((pos = text.find(token, pos)) != std::string::npos) {
            text.replace(pos, token.size(), value);
            pos += value.size();
        }
    }

    int localPing() {
        auto* client = SDK::ClientInstance::get();
        if (!client || !client->packetSender || !client->packetSender->networkSystem) return 0;

        for (auto& connection : client->packetSender->networkSystem->getConnections()) {
            if (!connection || connection->shouldSkip || !connection->networkPeer) continue;

            const SDK::NetworkStatus status = connection->networkPeer->getNetworkStatus();
            return static_cast<int>(status.currentPing > 0 ? status.currentPing : status.averagePing);
        }
        return 0;
    }

    std::string whole(std::optional<float> value, std::string const& fallback) {
        return value ? std::to_string(static_cast<int>(std::lround(*value))) : fallback;
    }
}

Nametags::Nametags()
    : Module("nametags", L"Nametags", L"Adds configurable info to other players' nametags.",
             Module::DEVELOPMENT) {
    listen<RenderNameTagEvent>((EventListenerFunc)&Nametags::onRenderNameTag);
    listen<PacketReceiveEvent>((EventListenerFunc)&Nametags::onPacketReceive);
    listen<TickEvent>((EventListenerFunc)&Nametags::onTick);

    addSetting("format", L"Format",
               L"Text added to each nametag. Variables: {name}, {hp}, {maxhp}, {dist}, {role}, {cps}, {ping}. "
               L"CPS is counted from the target's arm swings; Bedrock does not send their raw clicks. Ping is yours.",
               format);
    addSliderSetting("range", L"Range", L"How far away the extra info is shown.", range, FloatValue(4.f),
                     FloatValue(96.f), FloatValue(1.f));
    addSetting("onlyVisible", L"Only visible", L"Only add info to players you can actually see.", onlyVisible);
}

void Nametags::onEnable() {
    baseTags.clear();
    swings.clear();
}

void Nametags::onDisable() {
    // Ejecting disables modules while the game is tearing down actors and
    // hooks. Touching players or sending packets there is what crashed.
    if (Latite::get().isEjectQueued()) {
        baseTags.clear();
        swings.clear();
        return;
    }

    auto* client = SDK::ClientInstance::get();
    if (client && client->minecraft) {
        if (auto* level = client->minecraft->getLevel()) {
            for (SDK::Actor* actor : level->getRuntimeActorList()) {
                if (!actor || !actor->isPlayer()) continue;
                if (IsBadReadPtr(actor, sizeof(SDK::Player))) continue;
                restoreNameTag(reinterpret_cast<SDK::Player*>(actor));
            }
        }
    }

    baseTags.clear();
    swings.clear();
}

void Nametags::onPacketReceive(Event& evGeneric) {
    auto& ev = reinterpret_cast<PacketReceiveEvent&>(evGeneric);
    SDK::Packet* packet = ev.getPacket();
    if (!packet || packet->getID() != SDK::PacketID::ANIMATE) return;

    auto* animate = static_cast<SDK::AnimatePacket*>(packet);
    if (animate->action != SDK::AnimatePacket::Action::Swing || animate->runtimeId == 0) return;

    swings[animate->runtimeId].push_back(std::chrono::steady_clock::now());
}

int Nametags::targetCps(uint64_t runtimeId) {
    auto it = swings.find(runtimeId);
    if (it == swings.end()) return 0;

    auto& times = it->second;
    const auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    while (!times.empty() && times.front() < cutoff) {
        times.pop_front();
    }
    return static_cast<int>(times.size());
}

std::string Nametags::buildExtra(SDK::Player* target, SDK::ClientInstance* client, float distance) {
    (void)client;

    std::optional<float> health;
    std::optional<float> maxHealth;
    if (target->getAttributesComponent()) {
        health = target->getHealth();
        maxHealth = target->getMaxHealth();
        if (health && (!std::isfinite(*health) || *health < 0.f)) health.reset();
        if (maxHealth && (!std::isfinite(*maxHealth) || *maxHealth <= 0.f)) maxHealth.reset();
    }

    std::string extra = util::WStrToStr(std::get<TextValue>(format).str);
    replaceAll(extra, "{name}", target->playerName);
    replaceAll(extra, "{hp}", whole(health, "--"));
    replaceAll(extra, "{maxhp}", whole(maxHealth, "--"));
    replaceAll(extra, "{dist}", std::to_string(static_cast<int>(std::lround(distance))));
    replaceAll(extra, "{role}", target->getCommandPermissionLevel() > 0 ? "OP" : "");
    replaceAll(extra, "{cps}", std::to_string(targetCps(target->getRuntimeID())));

    const int ping = localPing();
    replaceAll(extra, "{ping}", ping > 0 ? std::to_string(ping) : "--");
    return extra;
}

void Nametags::updatePlayer(SDK::Player* player, SDK::ClientInstance* client) {
    if (!player || !client || !player->stateVector) return;

    const auto id = player->getRuntimeID();
    auto* self = client->getLocalPlayer();
    if (!self || !self->stateVector || player == self) return;

    const float distance = self->getPos().distance(player->getPos());
    if (distance > std::get<FloatValue>(range) || sight::isHiddenActor(player) ||
        (std::get<BoolValue>(onlyVisible) && !sight::canSee(client, player))) {
        restoreNameTag(player);
        return;
    }

    auto it = baseTags.find(id);
    if (it == baseTags.end()) {
        std::string base = player->getNameTag();
        if (base.empty()) return;
        it = baseTags.emplace(id, std::move(base)).first;
    }

    const std::string extra = buildExtra(player, client, distance);
    if (extra.empty()) {
        restoreNameTag(player);
        return;
    }

    std::string full = it->second + extra;
    player->setNameTag(&full);
}

void Nametags::restoreNameTag(SDK::Player* player) {
    if (!player || IsBadReadPtr(player, sizeof(SDK::Player))) return;

    const auto id = player->getRuntimeID();
    auto it = baseTags.find(id);
    if (it == baseTags.end()) return;

    std::string base = it->second;
    player->setNameTag(&base);
    baseTags.erase(it);
}

void Nametags::onTick(Event&) {
    if (Latite::get().isEjectQueued()) return;

    auto* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    auto* level = client->minecraft->getLevel();
    if (!level) return;

    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || !actor->isPlayer()) continue;
        if (IsBadReadPtr(actor, sizeof(SDK::Player))) continue;
        updatePlayer(reinterpret_cast<SDK::Player*>(actor), client);
    }
}

void Nametags::onRenderNameTag(Event& evGeneric) {
    if (Latite::get().isEjectQueued()) return;

    auto& ev = reinterpret_cast<RenderNameTagEvent&>(evGeneric);
    std::string* tag = ev.getNametag();
    if (!tag || tag->empty()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    SDK::LocalPlayer* self = client->getLocalPlayer();
    SDK::Level* level = client->minecraft->getLevel();
    if (!self || !level || !self->stateVector) return;

    // The render hook only receives the nametag string, so find the player it
    // belongs to by name. The longest matching name wins, keeping "Alex" from
    // claiming "Alex2"'s tag.
    SDK::Player* target = nullptr;
    size_t bestNameLength = 0;
    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || actor == self || !actor->isPlayer()) continue;
        if (IsBadReadPtr(actor, sizeof(SDK::Player))) continue;

        auto* player = reinterpret_cast<SDK::Player*>(actor);
        const std::string& name = player->playerName;
        if (name.empty() || tag->find(name) == std::string::npos) continue;

        if (name.size() > bestNameLength) {
            bestNameLength = name.size();
            target = player;
        }
    }
    if (!target || !target->stateVector) return;

    const float distance = self->getPos().distance(target->getPos());
    if (distance > std::get<FloatValue>(range) || sight::isHiddenActor(target) ||
        (std::get<BoolValue>(onlyVisible) && !sight::canSee(client, target))) {
        return;
    }

    const std::string extra = buildExtra(target, client, distance);
    if (extra.empty()) return;

    const auto id = target->getRuntimeID();
    auto it = baseTags.find(id);
    if (it == baseTags.end()) {
        baseTags.emplace(id, *tag);
        it = baseTags.find(id);
    }

    *tag = it->second + extra;
}
