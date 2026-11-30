#pragma once
#include "client/feature/module/Module.h"

// Appends chat lines to a text file under Latite/ChatLogs.
class MessageLogger : public Module {
public:
    MessageLogger();

    void onChatMessage(Event& ev);

private:
    ValueType timestamps = BoolValue(true);
    ValueType stripCodes = BoolValue(true);
};
