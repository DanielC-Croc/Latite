#include "pch.h"
#include "ShulkerPreview.h"
#include "client/Latite.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderLayerEvent.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "client/screen/ScreenManager.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/gui/GuiData.h"
#include "mc/common/client/gui/ScreenView.h"
#include "mc/common/client/gui/controls/UIControl.h"
#include "mc/common/client/gui/controls/VisualTree.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/ItemStackBase.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"
#include "util/DrawContext.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace {
constexpr int columns = 9;
constexpr int rows = 3;
constexpr int slotCount = columns * rows;
constexpr float slotSize = 18.f;
constexpr float slotStride = slotSize + 2.f;
constexpr float panelPad = 5.f;
constexpr float panelWidth = columns * slotStride + panelPad * 2.f - 2.f;
constexpr float panelHeight = rows * slotStride + panelPad * 2.f - 2.f;

// SlotData is std::string collection + int index (40 bytes with padding).
constexpr std::size_t slotRecordSize = 0x28;
constexpr std::size_t indexWithinSlot = 0x20;

// ContainerScreenController member layout, in declaration order:
//   mSelectedSlotData (SlotData)      +0x00
//   mLastSelectedSlotData (SlotData)  +0x28
//   mHoveredSlotData (SlotData)       +0x50
//   mShowHoverText .. mHoverTextSkipNextGamepadHover (bools/ints)
//   mLastHoverTime (steady_clock::time_point)  +0x88
//   mStartDraggingSlotData (SlotData) +0x90
//   mPointerHasMoved (bool)           +0xB8
constexpr std::size_t hoveredWithinGroup = 0x50;
constexpr std::size_t groupSpan = 0xB9;

bool hasItem(SDK::ItemStackBase* stack) {
    if (!stack || IsBadReadPtr(stack, sizeof(SDK::ItemStackBase))) return false;
    if (!stack->item || IsBadReadPtr(stack->item, sizeof(void*))) return false;
    return *stack->item != nullptr && stack->itemCount > 0;
}

std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool endsWith(std::string const& text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool isSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trimView(std::string_view text) {
    while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);
    return text;
}

std::size_t matchingBracket(std::string_view text, std::size_t openPos) {
    if (openPos >= text.size()) return std::string_view::npos;

    const char open = text[openPos];
    const char close = open == '[' ? ']' : '}';
    if (open != '[' && open != '{') return std::string_view::npos;

    int depth = 0;
    bool inString = false;
    char quote = 0;

    for (std::size_t i = openPos; i < text.size(); ++i) {
        const char c = text[i];
        if (inString) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                inString = false;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            inString = true;
            quote = c;
            continue;
        }
        if (c == open) {
            ++depth;
        } else if (c == close) {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::string_view::npos;
}

// Finds `"Items": [ ... ]` anywhere in the NBT text, so top-level and
// BlockEntityTag-style layouts both work.
std::string_view findList(std::string_view nbt, std::string_view key) {
    std::size_t pos = 0;
    while ((pos = nbt.find(key, pos)) != std::string_view::npos) {
        std::size_t after = pos + key.size();
        pos = after;

        if (pos - key.size() > 0) {
            const char before = nbt[pos - key.size() - 1];
            if (!isSpace(before) && before != '{' && before != ',' && before != '"' && before != '\'') continue;
        }

        std::size_t i = after;
        while (i < nbt.size() && isSpace(nbt[i])) ++i;
        if (i < nbt.size() && (nbt[i] == '"' || nbt[i] == '\'')) ++i;
        while (i < nbt.size() && isSpace(nbt[i])) ++i;
        if (i >= nbt.size() || nbt[i] != ':') continue;
        ++i;
        while (i < nbt.size() && isSpace(nbt[i])) ++i;
        if (i >= nbt.size() || nbt[i] != '[') continue;
        return nbt.substr(i);
    }
    return {};
}

std::string readStringValue(std::string_view value) {
    value = trimView(value);
    if (value.empty()) return {};

    if (value.front() == '"' || value.front() == '\'') {
        const char quote = value.front();
        std::string out;
        for (std::size_t i = 1; i < value.size(); ++i) {
            const char c = value[i];
            if (c == '\\' && i + 1 < value.size()) {
                const char escaped = value[++i];
                switch (escaped) {
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                default: out += escaped; break;
                }
                continue;
            }
            if (c == quote) break;
            out += c;
        }
        return out;
    }

    std::size_t end = 0;
    while (end < value.size() && value[end] != ',' && value[end] != '}' && value[end] != ']' &&
           !isSpace(value[end])) {
        ++end;
    }
    return std::string(value.substr(0, end));
}

std::string_view valueForKey(std::string_view compound, std::string_view key) {
    std::size_t pos = 0;
    while ((pos = compound.find(key, pos)) != std::string_view::npos) {
        std::size_t after = pos + key.size();
        std::size_t i = after;
        while (i < compound.size() && isSpace(compound[i])) ++i;
        if (i < compound.size() && (compound[i] == '"' || compound[i] == '\'')) ++i;
        while (i < compound.size() && isSpace(compound[i])) ++i;
        if (i >= compound.size() || compound[i] != ':') {
            pos = after;
            continue;
        }
        ++i;
        while (i < compound.size() && isSpace(compound[i])) ++i;
        return compound.substr(i);
    }
    return {};
}

int readIntValue(std::string_view value, int fallback) {
    value = trimView(value);
    if (value.empty()) return fallback;

    std::size_t i = 0;
    int sign = 1;
    if (value[i] == '-' || value[i] == '+') {
        if (value[i] == '-') sign = -1;
        ++i;
    }

    int result = 0;
    bool found = false;
    while (i < value.size() && value[i] >= '0' && value[i] <= '9') {
        found = true;
        result = result * 10 + (value[i] - '0');
        ++i;
    }
    return found ? result * sign : fallback;
}

std::string shortItemName(std::string name) {
    constexpr std::string_view prefix = "minecraft:";
    if (name.starts_with(prefix)) name.erase(0, prefix.size());

    std::string out;
    for (char c : name) {
        if (c == '_' || c == ':' || c == '.') break;
        if (out.size() >= 3) break;
        out += c;
    }
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'A' + 'a' + 0);
    }
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return out;
}

bool validSlotRecord(char* p) {
    if (IsBadReadPtr(p, slotRecordSize)) return false;

    auto& collection = *reinterpret_cast<std::string*>(p);
    const std::size_t size = collection.size();
    if (size > 32) return false;
    if (size > 15 && IsBadReadPtr(collection.data(), size)) return false;

    for (std::size_t i = 0; i < size; ++i) {
        const char c = collection[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == ':' || c == '.' ||
                        c == '-';
        if (!ok) return false;
    }

    const int index = *reinterpret_cast<int*>(p + indexWithinSlot);
    return index >= -1 && index <= 255;
}
} // namespace

ShulkerPreview::ShulkerPreview()
    : Module("shulkerpreview", L"Shulker Preview", L"Shows the contents of the hovered shulker box.",
             Module::GAME, Module::nokeybind) {
    instance = this;
    // Vaulted modules are not listed in the ClickGUI at all.
    visible = false;
    Eventing::get().listen<RenderLayerEvent, &ShulkerPreview::onRenderLayer>(this, 5, true);
    Eventing::get().listen<RenderOverlayEvent, &ShulkerPreview::onRenderOverlay>(this, 5, true);
    addSetting("counts", L"Show stack counts", L"Draw the item count in each occupied slot.", showCounts);
}

ShulkerPreview::~ShulkerPreview() {
    if (instance == this) instance = nullptr;
}

void ShulkerPreview::onDisable() {
    lastController = nullptr;
    offsetController = nullptr;
    hoveredRecord = std::string::npos;
    cachedStack = nullptr;
    cachedContents.clear();
    cachedEmptyReason.clear();
}

std::size_t ShulkerPreview::findHoveredRecord(void* controller) {
    if (!controller) return std::string::npos;

    for (std::size_t offset = 0; offset + groupSpan < 0x2000; offset += 8) {
        auto* base = reinterpret_cast<char*>(controller) + offset;
        if (IsBadReadPtr(base, groupSpan)) break;

        // Three consecutive SlotData records, then the hover suppress fields,
        // a steady_clock time_point, a fourth SlotData and a bool.
        if (!validSlotRecord(base) || !validSlotRecord(base + 0x28) || !validSlotRecord(base + 0x50) ||
            !validSlotRecord(base + 0x90)) {
            continue;
        }

        const auto time = *reinterpret_cast<long long*>(base + 0x88);
        if (time != 0 && (time < 1'000'000'000LL || time > 4'000'000'000'000'000'000LL)) continue;

        const auto showHover = static_cast<unsigned char>(base[0x78]);
        const auto suppressed = static_cast<unsigned char>(base[0x79]);
        const auto skipNext = static_cast<unsigned char>(base[0x84]);
        const auto pointerMoved = static_cast<unsigned char>(base[0xB8]);
        if (showHover > 1 || suppressed > 1 || skipNext > 1 || pointerMoved > 1) continue;

        return offset + hoveredWithinGroup;
    }

    return std::string::npos;
}

SDK::ItemStackBase* ShulkerPreview::hoveredSlotStack() {
    if (!lastController) return nullptr;

    if (offsetController != lastController) {
        offsetController = lastController;
        hoveredRecord = findHoveredRecord(lastController);
    }
    if (hoveredRecord == std::string::npos) return nullptr;

    auto* record = reinterpret_cast<char*>(lastController) + hoveredRecord;
    if (IsBadReadPtr(record, slotRecordSize)) {
        hoveredRecord = std::string::npos;
        offsetController = nullptr;
        return nullptr;
    }

    auto& collection = *reinterpret_cast<std::string*>(record);
    const std::size_t size = collection.size();
    if (size == 0 || size > 32) return nullptr;
    if (size > 15 && IsBadReadPtr(collection.data(), size)) return nullptr;

    const int index = *reinterpret_cast<int*>(record + indexWithinSlot);
    if (index < 0) return nullptr;

    SDK::Player* player = SDK::ClientInstance::get()->getLocalPlayer();
    if (!player || !player->supplies || !player->supplies->inventory) return nullptr;

    const std::string name = lower(collection);
    int inventoryIndex = -1;
    if (name.find("hotbar") != std::string::npos) {
        inventoryIndex = index;
    } else if (name.find("inventory") != std::string::npos) {
        // The UI addresses the player inventory container directly, so 9-35
        // are the main slots; accept the 0-26 form as well.
        inventoryIndex = index >= 9 ? index : 9 + index;
    } else {
        return nullptr;
    }

    if (inventoryIndex < 0 || inventoryIndex >= 36) return nullptr;

    SDK::ItemStack* stack = player->supplies->inventory->getItem(inventoryIndex);
    return hasItem(stack) ? stack : nullptr;
}

bool ShulkerPreview::isShulker(SDK::ItemStackBase* stack) const {
    if (!hasItem(stack)) return false;

    if (SDK::Item* item = stack->getItem()) {
        return endsWith(item->namespacedId.getString(), "shulker_box");
    }
    return false;
}

std::vector<ShulkerPreview::ContentItem> ShulkerPreview::readContents(SDK::ItemStackBase* stack,
                                                                      std::wstring& emptyReason) {
    std::vector<ContentItem> items;
    emptyReason = L"no tag";

    if (!hasItem(stack) || !stack->tag) return items;
    if (IsBadReadPtr(stack->tag.get(), sizeof(void*))) return items;

    const std::string nbt = stack->tag->toString();
    if (nbt.empty()) return items;
    if (nbt.size() > 256 * 1024) {
        emptyReason = L"NBT too large";
        return items;
    }

    emptyReason = L"no Items";
    std::string_view list = findList(nbt, "Items");
    if (list.empty()) list = findList(nbt, "items");
    if (list.empty()) return items;

    emptyReason = L"0 items";
    const std::size_t listEnd = matchingBracket(list, 0);
    if (listEnd == std::string_view::npos) return items;

    const std::string_view inner = list.substr(1, listEnd - 1);
    std::size_t i = 0;
    while (i < inner.size()) {
        while (i < inner.size() && (isSpace(inner[i]) || inner[i] == ',')) ++i;
        if (i >= inner.size()) break;
        if (inner[i] != '{') {
            ++i;
            continue;
        }

        const std::size_t close = matchingBracket(inner, i);
        if (close == std::string_view::npos) break;
        const std::string_view compound = inner.substr(i + 1, close - i - 1);

        ContentItem entry;
        entry.name = readStringValue(valueForKey(compound, "Name"));
        if (entry.name.empty()) entry.name = readStringValue(valueForKey(compound, "name"));
        entry.count = readIntValue(valueForKey(compound, "Count"), 1);
        if (entry.count == 1) {
            const int alternate = readIntValue(valueForKey(compound, "count"), 1);
            if (alternate != 1) entry.count = alternate;
        }
        entry.slot = readIntValue(valueForKey(compound, "Slot"), static_cast<int>(items.size()));
        if (entry.slot < 0 || entry.slot >= slotCount) entry.slot = static_cast<int>(items.size());
        if (!entry.name.empty() && entry.count > 0) items.push_back(std::move(entry));

        i = close + 1;
    }

    if (!items.empty()) emptyReason.clear();
    return items;
}

void ShulkerPreview::drawPreview(Event& evGeneric, std::vector<ContentItem> const& items, float panelX,
                                 float panelY) {
    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    if (!ev.getDeviceContext()) return;

    D2DUtil dc;

    const d2d::Rect panel { panelX, panelY, panelX + panelWidth, panelY + panelHeight };
    dc.fillRoundedRectangle(panel, d2d::Color(0.07f, 0.07f, 0.08f, 0.94f), 5.f);
    dc.drawRoundedRectangle(panel, d2d::Color(0.32f, 0.32f, 0.35f, 1.f), 5.f, 1.f);

    for (int slot = 0; slot < slotCount; ++slot) {
        const int column = slot % columns;
        const int row = slot / columns;
        const float x = panelX + panelPad + static_cast<float>(column) * slotStride;
        const float y = panelY + panelPad + static_cast<float>(row) * slotStride;
        const d2d::Rect cell { x, y, x + slotSize, y + slotSize };
        dc.fillRoundedRectangle(cell, d2d::Color(1.f, 1.f, 1.f, 0.05f), 3.f);
        dc.drawRoundedRectangle(cell, d2d::Color(1.f, 1.f, 1.f, 0.10f), 3.f, 1.f);
    }

    const bool drawCounts = std::get<BoolValue>(showCounts);
    for (auto const& item : items) {
        const int column = item.slot % columns;
        const int row = item.slot / columns;
        const float x = panelX + panelPad + static_cast<float>(column) * slotStride;
        const float y = panelY + panelPad + static_cast<float>(row) * slotStride;

        const std::string name = shortItemName(item.name);
        const std::wstring label(name.begin(), name.end());
        if (!label.empty()) {
            dc.drawText({ x, y, x + slotSize, y + slotSize }, label, d2d::Color(0.92f, 0.92f, 0.92f, 1.f),
                        Renderer::FontSelection::PrimaryRegular, 8.f, DWRITE_TEXT_ALIGNMENT_CENTER,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        }

        if (drawCounts && item.count > 1) {
            const std::wstring text = std::to_wstring(item.count);
            dc.drawText({ x, y + slotSize * 0.45f, x + slotSize - 1.f, y + slotSize - 1.f }, text,
                        d2d::Color(1.f, 1.f, 1.f, 1.f), Renderer::FontSelection::PrimaryRegular, 9.f,
                        DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_FAR, false);
        }
    }

    if (items.empty()) {
        dc.drawText({ panelX + panelPad, panelY + panelPad, panelX + panelWidth - panelPad,
                      panelY + panelHeight - panelPad },
                    L"Empty (" + cachedEmptyReason + L")", d2d::Color(0.75f, 0.75f, 0.75f, 1.f),
                    Renderer::FontSelection::PrimaryRegular, 9.f, DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }
}

void ShulkerPreview::onRenderLayer(Event& evGeneric) {
    if (vaulted) return;

    auto& ev = reinterpret_cast<RenderLayerEvent&>(evGeneric);
    SDK::ScreenView* view = ev.getScreenView();
    lastController = view ? view->screenController : nullptr;
}

void ShulkerPreview::onRenderOverlay(Event& evGeneric) {
    if (vaulted || !isEnabled()) return;
    if (Latite::get().getScreenManager().getActiveScreen().has_value()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || client->minecraftGame->isCursorGrabbed()) return;

    SDK::GuiData* guiData = client->getGuiData();
    if (!guiData) return;

    SDK::ItemStackBase* stack = hoveredSlotStack();
    if (!hasItem(stack) || !isShulker(stack)) return;

    const auto now = std::chrono::steady_clock::now();
    if (stack != cachedStack || now - cachedAt > std::chrono::milliseconds(200)) {
        cachedAt = now;
        cachedStack = stack;
        cachedContents = readContents(stack, cachedEmptyReason);
    }

    const Vec2 mouse = client->cursorPos;
    const Vec2 screen = guiData->screenSize;
    if (screen.x <= 1.f || screen.y <= 1.f) return;

    float panelX = mouse.x + 16.f;
    float panelY = mouse.y + 16.f;
    if (panelX + panelWidth > screen.x - 4.f) panelX = mouse.x - panelWidth - 16.f;
    if (panelY + panelHeight > screen.y - 4.f) panelY = mouse.y - panelHeight - 16.f;
    panelX = std::clamp(panelX, 4.f, (std::max)(4.f, screen.x - panelWidth - 4.f));
    panelY = std::clamp(panelY, 4.f, (std::max)(4.f, screen.y - panelHeight - 4.f));

    drawPreview(evGeneric, cachedContents, panelX, panelY);
}
