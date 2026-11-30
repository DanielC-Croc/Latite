#include "pch.h"
#include "MessageLogger.h"
#include "client/event/events/ChatMessageEvent.h"
#include "client/Latite.h"
#include "client/misc/ClientMessageQueue.h"
#include "util/Util.h"

#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
    std::string stamp(const char* format) {
        const std::time_t now = std::time(nullptr);
        std::tm local {};
        localtime_s(&local, &now);

        char buffer[64] {};
        std::strftime(buffer, sizeof(buffer), format, &local);
        return buffer;
    }

    // Chat lines use the section sign for colour codes; drop the pair so the
    // log stays readable and does not depend on the game's formatting.
    std::string stripFormatting(std::string text) {
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\xA7') {
                ++i;
                continue;
            }
            if (text[i] == '\r' || text[i] == '\n') {
                out.push_back(' ');
            } else {
                out.push_back(text[i]);
            }
        }
        return out;
    }
}

MessageLogger::MessageLogger()
    : Module("messagelogger", L"Message Logger", L"Writes chat messages to a log file.", Module::GAME) {
    // Only capture chat while the module is enabled. The old callWhileInactive
    // registration kept writing (and announcing the file path in chat) even
    // when the module was off.
    listen<ChatMessageEvent>(static_cast<EventListenerFunc>(&MessageLogger::onChatMessage));

    addSetting("timestamps", L"Timestamps", L"Prefix every line with the local time.", timestamps);
    addSetting("stripCodes", L"Strip colour codes", L"Remove the game's formatting codes from the text.", stripCodes);
}

void MessageLogger::onChatMessage(Event& evGeneric) {
    auto& ev = reinterpret_cast<ChatMessageEvent&>(evGeneric);
    std::string message = ev.getMessage();
    if (message.empty()) return;

    if (std::get<BoolValue>(stripCodes).value) message = stripFormatting(message);
    if (message.empty()) return;

    std::error_code ec;
    const std::filesystem::path folder = util::GetLatitePath() / "ChatLogs";
    std::filesystem::create_directories(folder, ec);

    const std::filesystem::path file = folder / ("chat-" + stamp("%Y-%m-%d") + ".txt");
    std::ofstream out(file, std::ios::app | std::ios::binary);
    if (!out) return;

    if (std::get<BoolValue>(timestamps).value) {
        out << "[" << stamp("%H:%M:%S") << "] ";
    }
    out << message << "\n";
}
