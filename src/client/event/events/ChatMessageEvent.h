#pragma once
#include "mc/Util.h"
#include "mc/common/client/gui/GuiMessage.h"

class ChatMessageEvent : public Cancellable {
public:
    static const uint32_t hash = TOHASH(ChatMessageEvent);

    // guiMessage is the line about to enter the chat history. It is null only
    // for callers that do not go through that list.
    ChatMessageEvent(std::string const& msg, SDK::GuiMessage* guiMessage = nullptr)
        : message(msg)
        , guiMessage(guiMessage) {}

    [[nodiscard]] std::string getMessage() { return message; }
    [[nodiscard]] SDK::GuiMessage* getGuiMessage() const { return guiMessage; }

private:
    std::string message;
    SDK::GuiMessage* guiMessage = nullptr;
};
