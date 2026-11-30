#pragma once
#include "client/feature/module/Module.h"
#include <chrono>
#include <cstdint>
#include <deque>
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

    void updatePlayer(SDK::Player* player, SDK::ClientInstance* client);
    void restoreNameTag(SDK::Player* player);
    std::string buildExtra(SDK::Player* target, SDK::ClientInstance* client, float distance);
    int targetCps(uint64_t runtimeId);

    std::unordered_map<uint64_t, std::string> baseTags;
    std::unordered_map<uint64_t, std::deque<std::chrono::steady_clock::time_point>> swings;

    ValueType format = TextValue(L" §8[§f{hp} HP§8] §7{dist}m");
    ValueType range = FloatValue(48.f);
    ValueType onlyVisible = BoolValue(true);
};
