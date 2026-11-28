#pragma once
#include "client/event/Listener.h"

// Lists the client commands above the chat bar while the player types a "."
// command, the same way the game lists its own commands after "/".
class ChatSuggestions final : public Listener {
public:
    ChatSuggestions();

private:
    void onRenderLayer(Event& ev);
};
