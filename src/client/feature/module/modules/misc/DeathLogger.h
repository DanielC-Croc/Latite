#pragma once
#include "client/feature/module/Module.h"
#include "util/LMath.h"
#include <optional>
#include <string>

namespace SDK {
    class Level;
}

// Writes the time, position, dimension and inventory of every death to a file.
class DeathLogger : public Module {
public:
    DeathLogger();

    void onTick(Event& ev);

private:
    void logDeath(Vec3 const& pos, std::string const& dimension);
    std::string buildInventoryLine() const;

    ValueType announce = BoolValue(true);
    ValueType logInventory = BoolValue(true);

    SDK::Level* watchedLevel = nullptr;
    std::optional<float> lastHealth;
    bool loggedThisDeath = false;

    // Last tick the player was alive, so a death can still be logged if the
    // local player is removed before health 0 is observed.
    bool haveSnapshot = false;
    Vec3 lastPos {};
    std::string lastDimension = "unknown";
    unsigned long long lastAliveTick = 0;
};
