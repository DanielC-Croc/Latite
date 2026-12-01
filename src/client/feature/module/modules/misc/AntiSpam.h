#pragma once
#include "client/feature/module/Module.h"
#include <chrono>
#include <mutex>
#include <string>

// Folds a burst of identical chat lines into the first one instead of stacking
// copies, and tags that kept line with a purple "(2x)" counter.
class AntiSpam : public Module {
public:
    AntiSpam();

    void onEnable() override;
    void onDisable() override;

    void onChatMessage(Event& ev);
    void onLeaveGame(Event& ev);

private:
    void resetLocked();

    std::mutex stateMutex;

    // Author + normalised text of the run being folded. The first line of the
    // run is found again in the chat history by that same key, so a marker
    // appended by an earlier repeat does not break the match.
    std::string runKey;
    int repeatCount = 0;
    std::chrono::steady_clock::time_point lastSeen {};
};
