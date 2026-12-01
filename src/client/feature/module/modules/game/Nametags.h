#pragma once
#include "client/feature/module/Module.h"
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>

namespace SDK {
    class ClientInstance;
    class Player;
}

// Appends configurable player info to other players' nametags. The full string
// is written back to the actor's nametag so Bedrock measures the background
// plate from the text we actually render, instead of from the vanilla name.
class Nametags : public Module {
public:
    Nametags();

    void onEnable() override;
    void onDisable() override;

private:
    void onRenderNameTag(Event& ev);
    void onPacketReceive(Event& ev);
    void onTick(Event& ev);

    struct TagInfo {
        std::string base;
        std::string extra;
    };

    // Applies the nametag and reports what was written, so the render hook can
    // reproduce the same line without holding an actor pointer.
    bool updatePlayer(SDK::Player* player, SDK::ClientInstance* client, TagInfo& out);
    void restoreNameTag(SDK::Player* player);
    std::string buildExtra(SDK::Player* target, SDK::ClientInstance* client, float distance);
    int targetCps(uint64_t runtimeId);

    // baseTags and swings are only touched by the tick, packet and disable paths,
    // so this protects them against a toggle landing on the render thread while
    // the tick is running.
    std::recursive_mutex stateMutex;
    std::unordered_map<uint64_t, std::string> baseTags;
    std::unordered_map<uint64_t, std::deque<std::chrono::steady_clock::time_point>> swings;

    // Rebuilt each tick, keyed by player name, so the render hook can append the
    // cached info instead of scanning every actor per nametag drawn. Holding
    // strings rather than actors keeps the render thread off pointers that may
    // have despawned since the last tick. tagInfoEpoch changes whenever the
    // cache is cleared, so a tick that started before a disable cannot publish
    // its map afterwards.
    std::mutex tagInfoMutex;
    uint64_t tagInfoEpoch = 0;
    std::unordered_map<std::string, TagInfo> tagInfoByName;

    ValueType format = TextValue(L" §8[§f{hp} HP§8] §7{dist}m");
    ValueType range = FloatValue(48.f);
    ValueType onlyVisible = BoolValue(true);
};
