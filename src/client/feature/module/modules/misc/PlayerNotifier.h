#pragma once
#include "client/feature/module/Module.h"
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

// Shows a title on screen while an operator is nearby, so staff entering the
// area is noticed without watching the player list or chat.
class PlayerNotifier : public Module {
public:
    PlayerNotifier();

    void onEnable() override;
    void onDisable() override;
    void onTick(Event& ev);
    void onRender(Event& ev);
    void onLeaveGame(Event& ev);

private:
    struct Alert {
        std::string name;
        float distance = 0.f;
    };

    void resetLocked();

    ValueType range = FloatValue(32.f);
    ValueType alertTime = FloatValue(3.f);

    // Ticks arrive on the game thread while onRender runs on the render thread,
    // so all of the state below is read and written under this mutex.
    std::mutex stateMutex;
    // Operators in range this tick, nearest first.
    std::vector<Alert> nearby;
    // Last drawn line, kept while the title fades out after they leave. Built in
    // the tick so the render thread does not convert names per frame, and empty
    // when there is nothing to draw.
    std::wstring title;
    std::chrono::steady_clock::time_point shownSince {};
    std::chrono::steady_clock::time_point shownUntil {};
};
