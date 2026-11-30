#pragma once
#include "client/feature/module/Module.h"
#include <set>
#include <string>

namespace SDK {
    class Level;
}

// Prints a chat line when a player joins or leaves the level.
class PlayerNotifier : public Module {
public:
    PlayerNotifier();

    void onTick(Event& ev);
    void onLeaveGame(Event& ev);

private:
    void reset();
    void writeLog(char sign, std::string const& name);

    ValueType notifyJoin = BoolValue(true);
    ValueType notifyLeave = BoolValue(true);
    ValueType ignoreSelf = BoolValue(true);
    ValueType log = BoolValue(true);

    std::set<std::string> knownPlayers;
    SDK::Level* watchedLevel = nullptr;
    bool seeded = false;
};
