#include "pch.h"
#include "AntiSpam.h"
#include "client/event/events/ChatMessageEvent.h"
#include "client/event/events/LeaveGameEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/gui/GuiData.h"
#include "mc/common/client/gui/GuiMessage.h"

#include <cctype>
#include <chrono>
#include <string>

namespace {
    // Two identical lines further apart than this are separate messages; the
    // point is to fold a spam burst, not every "gg" of the session.
    constexpr auto repeatWindow = std::chrono::seconds(10);

    // Bedrock chat strings are UTF-8, so the section sign takes two bytes.
    // Code "d" is the light purple the counter uses.
    constexpr char purpleCode[] = "\xC2\xA7" "d";
    constexpr size_t purpleCodeLength = sizeof(purpleCode) - 1;

    bool isDigit(char c) {
        return c >= '0' && c <= '9';
    }

    // Removes a trailing " (Nx)" this module added, so later repeats replace
    // the counter instead of stacking " (2x) (3x) (4x)".
    std::string stripMarker(std::string text) {
        if (text.size() < 5 || text.back() != ')') return text;

        const size_t close = text.size() - 1;
        if (text[close - 1] != 'x') return text;

        const size_t open = text.rfind('(', close - 1);
        if (open == std::string::npos || open + 1 >= close - 1) return text;

        for (size_t i = open + 1; i + 1 < close; ++i) {
            if (!isDigit(text[i])) return text;
        }

        // Marker layout: " " + purpleCode + "(" + digits + "x)".
        if (open < purpleCodeLength + 1) return text;
        const size_t start = open - purpleCodeLength - 1;
        if (text[start] != ' ') return text;
        if (text.compare(start + 1, purpleCodeLength, purpleCode) != 0) return text;

        text.resize(start);
        return text;
    }

    std::string appendMarker(std::string const& text, int count) {
        std::string out = stripMarker(text);
        out += ' ';
        out += purpleCode;
        out += '(';
        out += std::to_string(count);
        out += "x)";
        return out;
    }

    // Case- and colour-insensitive form of a line: spammers get no free pass
    // from a §c prefix or from swapping the case.
    std::string spamKey(std::string const& text) {
        std::string folded;
        folded.reserve(text.size());

        for (size_t i = 0; i < text.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(text[i]);

            // Drop the § colour code in both encodings the game mixes.
            if (c == 0xC2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0xA7) {
                i += 2;
                continue;
            }
            if (c == 0xA7) {
                if (i + 1 < text.size()) ++i;
                continue;
            }

            unsigned char out = c == '\r' || c == '\n' || c == '\t' ? ' ' : c;
            if (out < 0x80) out = static_cast<unsigned char>(std::tolower(out));
            folded.push_back(static_cast<char>(out));
        }

        // Trim the ends and squeeze runs of spaces, so indentation cannot be
        // used to make the same line look new.
        std::string out;
        out.reserve(folded.size());
        bool pendingSpace = false;
        for (char c : folded) {
            if (c == ' ') {
                pendingSpace = !out.empty();
                continue;
            }
            if (pendingSpace) {
                out.push_back(' ');
                pendingSpace = false;
            }
            out.push_back(c);
        }
        return out;
    }
}

AntiSpam::AntiSpam()
    : Module("antispam", L"Anti Spam",
             L"Folds repeated chat lines into the first one, which gets a purple counter such as (2x) "
             L"instead of another copy of the message.",
             Module::GAME) {
    listen<ChatMessageEvent>(static_cast<EventListenerFunc>(&AntiSpam::onChatMessage));
    listen<LeaveGameEvent>(static_cast<EventListenerFunc>(&AntiSpam::onLeaveGame));
}

void AntiSpam::onEnable() {
    std::lock_guard lock(stateMutex);
    resetLocked();
}

void AntiSpam::onDisable() {
    std::lock_guard lock(stateMutex);
    resetLocked();
}

void AntiSpam::resetLocked() {
    runKey.clear();
    repeatCount = 0;
    lastSeen = {};
}

void AntiSpam::onLeaveGame(Event&) {
    std::lock_guard lock(stateMutex);
    resetLocked();
}

void AntiSpam::onChatMessage(Event& evGeneric) {
    auto& ev = reinterpret_cast<ChatMessageEvent&>(evGeneric);
    SDK::GuiMessage* incoming = ev.getGuiMessage();
    if (!incoming) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    SDK::GuiData* gui = client ? client->getGuiData() : nullptr;
    if (!gui) return;

    const std::string lineKey = spamKey(incoming->message);
    if (lineKey.empty()) return;

    const std::string runKeyNow = incoming->username + '\x1F' + lineKey;
    const auto now = std::chrono::steady_clock::now();

    std::lock_guard lock(stateMutex);

    if (runKeyNow != runKey || now - lastSeen > repeatWindow) {
        runKey = runKeyNow;
        repeatCount = 1;
        lastSeen = now;
        return;
    }

    // The first line of the run is still in the chat history unless it has
    // been scrolled out. Matching on the folded key means the counter already
    // on that line does not hide it.
    SDK::GuiMessage* original = nullptr;
    for (auto it = gui->messages.rbegin(); it != gui->messages.rend(); ++it) {
        if (it->username != incoming->username) continue;
        if (spamKey(stripMarker(it->message)) != lineKey) continue;
        original = &*it;
        break;
    }

    if (!original) {
        // Old line gone (history trimmed or chat cleared): accept this message
        // as the first line of a new run rather than drop it or merge into a
        // line that is no longer there. The insert is not cancelled, so it
        // becomes the line the next repeat will find.
        runKey = runKeyNow;
        repeatCount = 1;
        lastSeen = now;
        return;
    }

    ++repeatCount;
    lastSeen = now;

    // GuiMessage::message is the string the chat renders (GuiMessage::getString
    // returns the string at offset 8). The HUD reads that string once, when it
    // builds the chat_item for the line (hud_screen.json binds #text from the
    // chat_text_grid collection with binding_condition "once"), so a line that
    // is already drawn cannot gain the counter. The counter therefore lives on
    // the single history line, which the chat screen rebuilds from when it
    // opens, and the repeat itself is dropped without drawing anything.
    original->message = appendMarker(original->message, repeatCount);
    if (!original->fullString.empty()) {
        original->fullString = appendMarker(original->fullString, repeatCount);
    }

    // Skipping the insert keeps the duplicate out of the history; the hook
    // returns an empty message, so the HUD draws no line for it either.
    ev.setCancelled();
}
