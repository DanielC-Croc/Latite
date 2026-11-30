#include "pch.h"
#include "PlayerNotifier.h"
#include "client/Latite.h"
#include "client/misc/ClientMessageQueue.h"
#include "client/event/events/LeaveGameEvent.h"
#include "client/event/events/TickEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/world/Minecraft.h"
#include "util/Util.h"

#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
    std::string stamp(const char* format) {
        const std::time_t now = std::time(nullptr);
        std::tm local {};
        localtime_s(&local, &now);

        char buffer[64] {};
        std::strftime(buffer, sizeof(buffer), format, &local);
        return buffer;
    }
}

PlayerNotifier::PlayerNotifier()
    : Module("playernotifier", L"Player Notifier", L"Prints a chat line when a player joins or leaves.",
             Module::DEVELOPMENT) {
    listen<TickEvent>(static_cast<EventListenerFunc>(&PlayerNotifier::onTick));
    listen<LeaveGameEvent>(static_cast<EventListenerFunc>(&PlayerNotifier::onLeaveGame));

    addSetting("notifyJoin", L"Joins", L"Announce players that appear in the player list.", notifyJoin);
    addSetting("notifyLeave", L"Leaves", L"Announce players that disappear from the player list.", notifyLeave);
    addSetting("ignoreSelf", L"Ignore yourself", L"Do not announce your own name.", ignoreSelf);
    addSetting("log", L"Log to file", L"Also append joins and leaves to Latite/PlayerLogs.", log);
}

void PlayerNotifier::reset() {
    knownPlayers.clear();
    watchedLevel = nullptr;
    seeded = false;
}

void PlayerNotifier::onLeaveGame(Event&) {
    reset();
}

void PlayerNotifier::writeLog(char sign, std::string const& name) {
    std::error_code ec;
    const std::filesystem::path folder = util::GetLatitePath() / "PlayerLogs";
    std::filesystem::create_directories(folder, ec);

    const std::filesystem::path file = folder / ("players-" + stamp("%Y-%m-%d") + ".txt");
    std::ofstream out(file, std::ios::app | std::ios::binary);
    if (!out) return;

    out << "[" << stamp("%H:%M:%S") << "] " << sign << " " << name << "\n";
}

void PlayerNotifier::onTick(Event& evGeneric) {
    auto& ev = reinterpret_cast<TickEvent&>(evGeneric);
    SDK::Level* level = ev.getLevel();
    if (!level) {
        reset();
        return;
    }

    // A new level (world change, server switch) starts from a clean slate so the
    // first tick does not announce everyone already in it.
    if (level != watchedLevel) {
        knownPlayers.clear();
        watchedLevel = level;
        seeded = false;
    }

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft || client->minecraft->getLevel() != level) return;

    SDK::Level* playerListLevel = level;
    auto* list = playerListLevel->getPlayerList();
    if (!list) return;

    const bool announceJoins = std::get<BoolValue>(notifyJoin).value;
    const bool announceLeaves = std::get<BoolValue>(notifyLeave).value;
    const bool skipSelf = std::get<BoolValue>(ignoreSelf).value;
    const bool logToFile = std::get<BoolValue>(log).value;

    std::string self;
    if (SDK::LocalPlayer* player = client->getLocalPlayer()) self = player->playerName;

    std::set<std::string> current;
    for (auto& [uuid, entry] : *list) {
        if (!entry.name.empty()) current.insert(entry.name);
    }

    if (!seeded) {
        knownPlayers = std::move(current);
        seeded = true;
        return;
    }

    if (announceJoins) {
        for (const auto& name : current) {
            if (knownPlayers.contains(name)) continue;
            if (skipSelf && !self.empty() && name == self) continue;
            Latite::getClientMessageQueue().push("\xA7" "b[+] " + name);
            if (logToFile) writeLog('+', name);
        }
    }

    if (announceLeaves) {
        for (const auto& name : knownPlayers) {
            if (current.contains(name)) continue;
            if (skipSelf && !self.empty() && name == self) continue;
            Latite::getClientMessageQueue().push("\xA7" "c[-] " + name);
            if (logToFile) writeLog('-', name);
        }
    }

    knownPlayers = std::move(current);
}
