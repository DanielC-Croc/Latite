#include "pch.h"
#include "DeathLogger.h"
#include "client/Latite.h"
#include "client/misc/ClientMessageQueue.h"
#include "client/event/events/TickEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/PlayerInventory.h"
#include "mc/common/world/level/Dimension.h"
#include "util/Util.h"

#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
    constexpr int inventorySlots = 36;

    std::string stamp(const char* format) {
        const std::time_t now = std::time(nullptr);
        std::tm local {};
        localtime_s(&local, &now);

        char buffer[64] {};
        std::strftime(buffer, sizeof(buffer), format, &local);
        return buffer;
    }
}

DeathLogger::DeathLogger()
    : Module("deathlogger", L"Death Logger", L"Logs where and when you died.", Module::GAME) {
    listen<TickEvent>(static_cast<EventListenerFunc>(&DeathLogger::onTick));

    addSetting("announce", L"Announce in chat", L"Print a short line with the time and position when you die.",
               announce);
    addSetting("logInventory", L"Log inventory", L"Write the items you were carrying to the log.", logInventory);
}

std::string DeathLogger::buildInventoryLine() const {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::LocalPlayer* player = client ? client->getLocalPlayer() : nullptr;
    if (!player || !player->supplies || !player->supplies->inventory) return {};

    std::string line;
    for (int slot = 0; slot < inventorySlots; ++slot) {
        SDK::ItemStack* stack = player->supplies->inventory->getItem(slot);
        if (!stack || !stack->item || stack->itemCount == 0) continue;

        SDK::Item* item = *stack->item;
        if (!item || IsBadReadPtr(item, sizeof(SDK::Item))) continue;

        if (!line.empty()) line += ", ";
        line += item->id.getString();
        line += " x";
        line += std::to_string(static_cast<int>(stack->itemCount));
    }
    return line;
}

void DeathLogger::logDeath(Vec3 const& pos, std::string const& dimension) {
    const int x = static_cast<int>(std::floor(pos.x));
    const int y = static_cast<int>(std::floor(pos.y));
    const int z = static_cast<int>(std::floor(pos.z));
    const std::string when = stamp("%Y-%m-%d %H:%M:%S");

    std::error_code ec;
    const std::filesystem::path folder = util::GetLatitePath() / "Deaths";
    std::filesystem::create_directories(folder, ec);

    std::ofstream out(folder / "deaths.txt", std::ios::app | std::ios::binary);
    if (out) {
        out << "[" << when << "] " << dimension << " at " << x << ", " << y << ", " << z;
        if (std::get<BoolValue>(logInventory).value) {
            const std::string items = buildInventoryLine();
            if (!items.empty()) out << " | " << items;
        }
        out << "\n";
    }

    if (std::get<BoolValue>(announce).value) {
        // Queued: display() runs on the tick thread and prints a blank line.
        Latite::getClientMessageQueue().push(
            std::format("[Death] {} at {}, {}, {} ({})", when, x, y, z, dimension));
    }
}

void DeathLogger::onTick(Event& evGeneric) {
    auto& ev = reinterpret_cast<TickEvent&>(evGeneric);
    SDK::Level* level = ev.getLevel();
    if (!level) {
        watchedLevel = nullptr;
        lastHealth.reset();
        haveSnapshot = false;
        loggedThisDeath = false;
        return;
    }

    if (level != watchedLevel) {
        watchedLevel = level;
        lastHealth.reset();
        haveSnapshot = false;
        loggedThisDeath = false;
    }

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    if (!player) {
        // The local player can be gone for a moment at the death screen. If the
        // last alive tick was recent, log the death from the stored snapshot.
        if (haveSnapshot && !loggedThisDeath && GetTickCount64() - lastAliveTick < 3000 &&
            lastHealth && *lastHealth > 0.f) {
            loggedThisDeath = true;
            logDeath(lastPos, lastDimension);
        }
        lastHealth.reset();
        haveSnapshot = false;
        return;
    }

    const std::optional<float> health = player->getHealth();
    if (!health) return;

    if (*health > 0.f) {
        loggedThisDeath = false;
        lastHealth = health;
        lastPos = player->getPos();
        lastDimension = "unknown";
        if (player->dimension && !player->dimension->dimensionName.empty()) {
            lastDimension = player->dimension->dimensionName;
        }
        lastAliveTick = GetTickCount64();
        haveSnapshot = true;
        return;
    }

    lastHealth = health;
    if (loggedThisDeath) return;
    loggedThisDeath = true;

    const Vec3 pos = player->getPos();
    std::string dimension = "unknown";
    if (player->dimension && !player->dimension->dimensionName.empty()) {
        dimension = player->dimension->dimensionName;
    }
    logDeath(pos, dimension);
}
