#include "pch.h"
#include "CommandShortcuts.h"

#include "client/Latite.h"
#include "client/feature/command/CommandManager.h"
#include "client/event/events/KeyUpdateEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/player/LocalPlayer.h"
#include "mc/common/network/MinecraftPackets.h"
#include "mc/common/network/packet/CommandRequestPacket.h"
#include "mc/common/network/packet/TextPacket.h"
#include "util/Util.h"
#include <algorithm>
#include <cctype>

namespace {
    std::string trim(std::string text) {
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
            text.erase(text.begin());
        }
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
            text.pop_back();
        }
        return text;
    }

    bool sendPacket(SDK::PacketID id, std::string const& body) {
        SDK::ClientInstance* client = SDK::ClientInstance::get();
        if (!client) return false;

        SDK::LocalPlayer* player = client->getLocalPlayer();
        if (!player || !player->packetSender) return false;

        auto packet = SDK::MinecraftPackets::createPacket(id);
        if (!packet) return false;

        if (id == SDK::PacketID::COMMAND_REQUEST) {
            auto* commandPacket = reinterpret_cast<SDK::CommandRequestPacket*>(packet.get());
            commandPacket->applyCommand(body);
        } else if (id == SDK::PacketID::TEXT) {
            auto* chatPacket = reinterpret_cast<SDK::TextPacket*>(packet.get());
            chatPacket->chat(body);
        } else {
            return false;
        }

        player->packetSender->sendToServer(packet.get());
        return true;
    }
} // namespace

CommandShortcuts::CommandShortcuts()
    : Module("commandshortcuts", LocalizeString::get("client.module.commandShortcuts.name"),
             L"Run multiple commands or chat messages from their own keys without opening chat.", Module::GAME,
             Module::nokeybind) {
    // Every row is a hidden Command/Key setting pair. The ClickGUI draws the
    // pairs as one editor row and the config system saves them automatically.
    slots.reserve(maxShortcuts);
    for (size_t i = 0; i < maxShortcuts; ++i) {
        Slot slot;
        slot.command = std::make_unique<ValueType>(TextValue(L""));
        slot.key = std::make_unique<ValueType>(KeyValue(0));

        const std::string suffix = std::to_string(i);
        slot.commandSetting = addSetting("command" + suffix, L"Command", L"", *slot.command);
        slot.keySetting = addSetting("key" + suffix, L"Key", L"", *slot.key);
        slot.commandSetting->visible = false;
        slot.keySetting->visible = false;
        slots.push_back(std::move(slot));
    }

    auto countSetting = addSetting("shortcutCount", L"Shortcut count", L"", storedShortcutCount);
    countSetting->visible = false;

    // The old version had one visible command/key pair. Keep those settings
    // registered long enough to migrate a saved shortcut into the first row.
    auto oldCommand = addSetting("command", L"Legacy command", L"", legacyCommand);
    oldCommand->visible = false;
    auto oldKey = addSetting("key", L"Legacy key", L"", legacyKey);
    oldKey->visible = false;

    listen<KeyUpdateEvent>((EventListenerFunc)&CommandShortcuts::onKeyUpdate);
}

Setting* CommandShortcuts::commandSetting(size_t index) const {
    return index < slots.size() ? slots[index].commandSetting.get() : nullptr;
}

Setting* CommandShortcuts::keySetting(size_t index) const {
    return index < slots.size() ? slots[index].keySetting.get() : nullptr;
}

void CommandShortcuts::clearSlot(size_t index) {
    if (index >= slots.size()) return;
    std::get<TextValue>(*slots[index].command).str.clear();
    std::get<KeyValue>(*slots[index].key).value = 0;
}

void CommandShortcuts::syncCount() {
    std::get<IntValue>(storedShortcutCount).value = static_cast<int>(activeShortcuts);
}

void CommandShortcuts::afterLoadConfig() {
    size_t count = 1;
    if (std::holds_alternative<IntValue>(storedShortcutCount)) {
        count = static_cast<size_t>(std::max(1, std::get<IntValue>(storedShortcutCount).value));
    }

    for (size_t i = 0; i < slots.size(); ++i) {
        const bool used = !std::get<TextValue>(*slots[i].command).str.empty() ||
                          std::get<KeyValue>(*slots[i].key).value != 0;
        if (used) count = std::max(count, i + 1);
    }

    const std::wstring oldCommand = std::get<TextValue>(legacyCommand).str;
    const int oldKey = std::get<KeyValue>(legacyKey).value;
    if (!oldCommand.empty() || oldKey != 0) {
        if (std::get<TextValue>(*slots[0].command).str.empty() &&
            std::get<KeyValue>(*slots[0].key).value == 0) {
            std::get<TextValue>(*slots[0].command).str = oldCommand;
            std::get<KeyValue>(*slots[0].key).value = oldKey;
        }
        std::get<TextValue>(legacyCommand).str.clear();
        std::get<KeyValue>(legacyKey).value = 0;
    }

    activeShortcuts = std::clamp(count, size_t(1), maxShortcuts);
    for (size_t i = activeShortcuts; i < slots.size(); ++i) clearSlot(i);
    syncCount();
}

void CommandShortcuts::onEnable() {
    heldKeys.clear();
}

void CommandShortcuts::onDisable() {
    heldKeys.clear();
}

size_t CommandShortcuts::addShortcut() {
    if (activeShortcuts >= maxShortcuts) return maxShortcuts;

    const size_t index = activeShortcuts++;
    clearSlot(index);
    syncCount();
    return index;
}

void CommandShortcuts::removeShortcut(size_t index) {
    if (index >= activeShortcuts) return;

    const size_t oldCount = activeShortcuts;
    for (size_t i = index; i + 1 < oldCount; ++i) {
        std::get<TextValue>(*slots[i].command).str = std::get<TextValue>(*slots[i + 1].command).str;
        std::get<KeyValue>(*slots[i].key).value = std::get<KeyValue>(*slots[i + 1].key).value;
    }

    clearSlot(oldCount - 1);
    activeShortcuts = oldCount > 1 ? oldCount - 1 : 1;
    syncCount();
}

void CommandShortcuts::onKeyUpdate(Event& evGeneric) {
    auto& ev = reinterpret_cast<KeyUpdateEvent&>(evGeneric);
    const int keyCode = ev.getKey();
    if (keyCode == 0) return;

    if (!ev.isDown()) {
        heldKeys.erase(keyCode);
        return;
    }

    if (heldKeys.contains(keyCode)) return;
    heldKeys.insert(keyCode);
    if (ev.inUI()) return;

    for (size_t i = 0; i < activeShortcuts; ++i) {
        if (std::get<KeyValue>(*slots[i].key).value == keyCode) {
            runShortcut(i);
            break;
        }
    }
}

void CommandShortcuts::runShortcut(size_t index) {
    if (index >= activeShortcuts) return;

    const std::string text = trim(util::WStrToStr(std::get<TextValue>(*slots[index].command).str));
    if (text.empty()) return;

    const std::string& prefix = Latite::getCommandManager().prefix;
    if (!prefix.empty() && text.starts_with(prefix)) {
        Latite::getCommandManager().runCommand(text);
    } else if (text.front() == '/') {
        sendPacket(SDK::PacketID::COMMAND_REQUEST, text);
    } else {
        sendPacket(SDK::PacketID::TEXT, text);
    }
}
