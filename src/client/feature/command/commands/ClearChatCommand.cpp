#include "pch.h"
#include "ClearChatCommand.h"
#include "client/Latite.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/gui/GuiData.h"

ClearChatCommand::ClearChatCommand()
    : Command("clearchat", L"Clears your client-side chat history.", "$", { "cc" }) {
}

bool ClearChatCommand::execute(std::string const label, std::vector<std::string> args) {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::GuiData* gui = client ? client->getGuiData() : nullptr;
    if (!gui) {
        message(L"The chat is not available yet.", true);
        return true;
    }

    // GuiData::messages is the client's chat history; clearing it removes the
    // lines from the chat screen without touching the server.
    gui->messages.clear();
    message(L"Cleared the chat.");
    return true;
}
