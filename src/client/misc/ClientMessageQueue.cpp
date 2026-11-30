#include "pch.h"
#include "ClientMessageQueue.h"
#include "util/Logger.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/client/game/ClientInstance.h"

namespace {
    // Empty or formatting-only messages render as a blank chat row and can
    // make the chat panel pop up with nothing in it.
    bool isBlankMessage(std::string const& message) {
        for (std::size_t i = 0; i < message.size(); ++i) {
            const unsigned char ch = static_cast<unsigned char>(message[i]);
            if (ch == 0xA7) {
                ++i; // skip the colour code that follows
                continue;
            }
            if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') return false;
        }
        return true;
    }
}

void ClientMessageQueue::doPrint(int numMessages) {
    lock.lock();
    int msgs = 0;
    for (auto it = messages.begin(); it != messages.end();) {
        if (msgs >= numMessages) break;

        auto& msg = *it;
        auto cInst = SDK::ClientInstance::get();
        auto lp = cInst->getLocalPlayer();
        if (lp) {
            LatiteClientMessageEvent ev { msg };
            Eventing::get().dispatch(ev);

            cInst->getGuiData()->displayClientMessage(
                std::string(msg)); // new string has to be created as it crashes otherwise
            messages.erase(it);
            continue;
        }
        ++it;
        msgs++;
    }
    lock.unlock();
}

void ClientMessageQueue::push(std::string const& message) {
    if (isBlankMessage(message)) return;
    this->lock.lock();
    this->messages.push_back(message);
    this->lock.unlock();
}

void ClientMessageQueue::push(std::wstring const& message) {
    push(util::WStrToStr(message));
}

void ClientMessageQueue::display(std::string const& message) {
    if (isBlankMessage(message)) return;
    auto cInst = SDK::ClientInstance::get();
    auto lp = cInst->getLocalPlayer();
    if (lp) {
        LatiteClientMessageEvent ev { message };
        Eventing::get().dispatch(ev);
        cInst->getGuiData()->displayClientMessage(message);
    }
}

void ClientMessageQueue::display(std::wstring const& message) {
    display(util::WStrToStr(message));
}
