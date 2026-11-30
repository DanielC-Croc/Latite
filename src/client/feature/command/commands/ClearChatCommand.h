#pragma once
#include "../Command.h"

class ClearChatCommand final : public Command {
public:
    ClearChatCommand();
    ~ClearChatCommand() = default;

    bool execute(std::string const label, std::vector<std::string> args) override;
};
