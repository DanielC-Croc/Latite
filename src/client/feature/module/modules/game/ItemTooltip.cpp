#include "pch.h"
#include "ItemTooltip.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "client/event/events/RenderLayerEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/client/gui/GuiData.h"
#include "mc/common/client/gui/controls/UIControl.h"
#include "mc/common/client/gui/controls/VisualTree.h"
#include "mc/common/client/gui/ScreenView.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStackBase.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"
#include "util/DrawContext.h"
#include <algorithm>
#include <cctype>
#include <limits>
#include <string_view>

namespace {
constexpr std::size_t maxTagLength = 140;
constexpr float fontSize = 15.f;
constexpr float lineGap = 2.f;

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

std::string sanitizeTags(std::string tags) {
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (tags[i] == '\r' || tags[i] == '\n') {
            tags[i] = ' ';
        } else if (tags[i] == '\xA7') {
            tags[i] = '&';
        }
    }
    return tags;
}

bool isContainerScreen(SDK::UIControl* root) {
    if (!root) return false;
    const std::string name = lower(root->name);
    static constexpr std::string_view terms[] { "container", "inventory", "chest", "shulker", "barrel",
                                                "hopper",    "furnace",   "crafting", "anvil", "beacon",
                                                "dispenser", "dropper",   "smithing", "brew",  "creative" };
    for (auto term : terms) {
        if (name.find(term) != std::string::npos) return true;
    }
    return false;
}

struct NativeSlotData {
    std::string collection;
    int index = -1;
};
struct SelectedSlotInfo {
    NativeSlotData const* slot = nullptr;
    int amount = -1;
};
using GetSelectedSlotInfoFn = SelectedSlotInfo(__fastcall*)(void*);
}

ItemTooltip::ItemTooltip()
    : Module("itemtooltip", L"Item Tooltip", L"Shows durability and NBT tags in item tooltips.",
             Module::GAME, Module::nokeybind) {
    instance = this;
    // Vaulted modules are not listed in the ClickGUI at all.
    visible = false;
    // Read the hovered stack during the game's UI pass...
    Eventing::get().listen<RenderLayerEvent, &ItemTooltip::onRenderLayer>(this, 4, true);
    // ...and draw with Latite's own D2D overlay, like the rest of the client.
    Eventing::get().listen<RenderOverlayEvent, &ItemTooltip::onRenderOverlay>(this, 4, true);

    addSetting("durability", L"Show durability", L"Append the remaining and maximum durability.", showDurability);
    addSetting("tags", L"Show tags", L"Append the item's NBT tags.", showTags);
}

ItemTooltip::~ItemTooltip() {
    if (instance == this) instance = nullptr;
}

void ItemTooltip::onDisable() {
    hoveredStack = nullptr;
    renderedItems.clear();
    hoveredNames.clear();
}

void ItemTooltip::rememberHoverName(SDK::ItemStackBase* stack, std::string const& name) {
    if (vaulted) return;
    if (!hasItem(stack) || name.empty()) return;

    std::erase_if(hoveredNames, [stack](HoveredName const& entry) { return entry.stack == stack; });
    hoveredNames.push_back({ stack, name });
    if (hoveredNames.size() > 32) hoveredNames.erase(hoveredNames.begin());
}

void ItemTooltip::recordRenderedItem(SDK::ItemStackBase* stack, float x, float y, float scale) {
    if (vaulted) return;
    if (!hasItem(stack)) return;

    for (auto& item : renderedItems) {
        if (item.stack == stack) {
            item.x = x;
            item.y = y;
            item.scale = scale;
            return;
        }
    }

    renderedItems.push_back({ stack, x, y, scale });
    if (renderedItems.size() > 128) renderedItems.erase(renderedItems.begin());
}

SDK::ItemStackBase* ItemTooltip::selectedSlotStack(SDK::ScreenView* view) {
    if (!view || !view->visualTree || !isContainerScreen(view->visualTree->rootControl)) return nullptr;
    if (!view->screenController) return nullptr;

    void* controller = view->screenController;
    if (!controller || IsBadReadPtr(controller, sizeof(void*))) return nullptr;

    auto* vtable = *reinterpret_cast<void***>(controller);
    if (!vtable || IsBadReadPtr(vtable, 60 * sizeof(void*))) return nullptr;

    auto getSelected = reinterpret_cast<GetSelectedSlotInfoFn>(vtable[59]);
    if (!getSelected || IsBadCodePtr(reinterpret_cast<FARPROC>(getSelected))) return nullptr;

    // Latite's ContainerScreenController::_getSelectedSlotInfo is declared with
    // a void* return; call the same virtual through a typed wrapper so the
    // returned slot record can be read.
    const SelectedSlotInfo info = getSelected(controller);
    if (!info.slot || IsBadReadPtr(info.slot, sizeof(NativeSlotData))) return nullptr;

    const std::string& collection = info.slot->collection;
    if (collection.size() > 64) return nullptr;
    if (collection.size() > 15 && IsBadReadPtr(collection.data(), collection.size())) return nullptr;

    SDK::Player* player = SDK::ClientInstance::get()->getLocalPlayer();
    if (!player || !player->supplies || !player->supplies->inventory) return nullptr;

    auto icon = [&](int index) -> SDK::ItemStackBase* {
        if (index < 0 || index >= 36) return nullptr;
        SDK::ItemStackBase* stack = player->supplies->inventory->getItem(index);
        return hasItem(stack) ? stack : nullptr;
    };

    const std::string name = lower(collection);
    const int index = info.slot->index;
    if (name == "hotbar") return icon(index);
    if (name == "inventory") {
        if (auto* stack = icon(9 + index)) return stack;
        return icon(index);
    }
    return nullptr;
}

SDK::ItemStackBase* ItemTooltip::findHoveredStack(SDK::ScreenView* view, std::vector<RenderedItem> const& frameItems,
                                                   Vec2 const& cursor, float guiScale) {
    if (auto* selected = selectedSlotStack(view)) return selected;

    // Fall back to the GUI icon nearest the cursor.
    SDK::ItemStackBase* best = nullptr;
    float bestDistance = std::numeric_limits<float>::max();
    const float scale = guiScale > 0.f ? guiScale : 1.f;
    const float thresholdSq = 36.f * 36.f;

    for (auto const& item : frameItems) {
        if (!hasItem(item.stack)) continue;
        const float dxGui = cursor.x / scale - item.x;
        const float dyGui = cursor.y / scale - item.y;
        const float dxRaw = cursor.x - item.x;
        const float dyRaw = cursor.y - item.y;
        const float distance = (std::min)(dxGui * dxGui + dyGui * dyGui, dxRaw * dxRaw + dyRaw * dyRaw);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = item.stack;
        }
    }

    if (best && bestDistance <= thresholdSq) return best;

    if (!hoveredNames.empty() && hasItem(hoveredNames.back().stack)) return hoveredNames.back().stack;
    return nullptr;
}

std::vector<std::wstring> ItemTooltip::buildLines(SDK::ItemStackBase* stack) const {
    std::vector<std::wstring> lines;
    if (!hasItem(stack)) return lines;

    if (SDK::Item* item = stack->getItem()) {
        if (std::get<BoolValue>(showDurability).value) {
            const int maximum = item->getMaxDamage();
            if (maximum > 0) {
                const int remaining = std::clamp(maximum - static_cast<int>(stack->getDamageValue()), 0, maximum);
                wchar_t const* color = L"\u00A7a";
                if (remaining <= maximum / 4) {
                    color = L"\u00A7c";
                } else if (remaining <= maximum / 2) {
                    color = L"\u00A7e";
                }
                lines.push_back(std::wstring(color) + L"Durability: " + std::to_wstring(remaining) + L" / " +
                                std::to_wstring(maximum));
            }
        }
    }

    if (std::get<BoolValue>(showTags).value && hasItem(stack) && !IsBadReadPtr(stack, sizeof(SDK::ItemStackBase))) {
        if (stack->tag && !IsBadReadPtr(stack->tag.get(), sizeof(void*))) {
            std::string tags = sanitizeTags(stack->tag->toString());
            if (!tags.empty() && tags != "{}") {
                if (tags.size() > maxTagLength) {
                    tags.resize(maxTagLength - 3);
                    tags += "...";
                }
                lines.push_back(L"\u00A77Tags: " + util::StrToWStr(tags));
            }
        }
    }

    return lines;
}

void ItemTooltip::onRenderLayer(Event& evGeneric) {
    if (vaulted) return;

    // Consume this frame's icons so stale pointers cannot be reused.
    std::vector<RenderedItem> frameItems = std::move(renderedItems);
    renderedItems.clear();

    hoveredStack = nullptr;
    if (!isEnabled()) return;

    auto& ev = reinterpret_cast<RenderLayerEvent&>(evGeneric);
    SDK::ScreenView* view = ev.getScreenView();
    if (!view || !view->visualTree || !view->visualTree->rootControl) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraftGame || client->minecraftGame->isCursorGrabbed()) return;

    SDK::GuiData* guiData = client->getGuiData();
    if (!guiData) return;

    const float guiScale = guiData->guiScale > 0.f ? guiData->guiScale : 1.f;
    SDK::ItemStackBase* stack = findHoveredStack(view, frameItems, client->cursorPos, guiScale);
    if (!hasItem(stack)) return;

    bool hasLines = false;
    if (std::get<BoolValue>(showDurability).value) {
        if (SDK::Item* item = stack->getItem()) hasLines = item->getMaxDamage() > 0;
    }
    if (!hasLines && std::get<BoolValue>(showTags).value && stack->tag) {
        hasLines = sanitizeTags(stack->tag->toString()).size() > 2;
    }
    if (!hasLines) return;

    hoveredStack = stack;
}

void ItemTooltip::onRenderOverlay(Event& evGeneric) {
    if (vaulted || !isEnabled()) return;

    std::vector<std::wstring> lines = buildLines(hoveredStack);
    if (lines.empty()) return;

    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    if (!ev.getDeviceContext()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client) return;

    D2DUtil dc;
    const Vec2& mouse = client->cursorPos;

    float width = 0.f;
    float height = 0.f;
    std::vector<d2d::Rect> rects;
    rects.reserve(lines.size());
    for (auto& line : lines) {
        d2d::Rect rect = dc.getTextRect(line, Renderer::FontSelection::PrimaryRegular, fontSize, 4.f);
        width = (std::max)(width, rect.getWidth());
        rects.push_back(rect);
        height += rect.getHeight() + lineGap;
    }

    const float pad = 8.f;
    d2d::Rect panel { mouse.x + 16.f, mouse.y + 16.f, mouse.x + 16.f + width + pad * 2.f,
                      mouse.y + 16.f + height + pad * 2.f };

    dc.fillRoundedRectangle(panel, d2d::Color(0.f, 0.f, 0.f, 0.75f), 4.f);
    dc.drawRoundedRectangle(panel, d2d::Color(0.85f, 0.85f, 0.85f, 0.9f), 4.f, 1.f);

    float y = panel.top + pad;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        d2d::Rect lineRect { panel.left + pad, y, panel.right - pad, y + rects[i].getHeight() };
        dc.drawText(lineRect, lines[i], d2d::Color(1.f, 1.f, 1.f, 1.f), Renderer::FontSelection::PrimaryRegular,
                    fontSize, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        y += rects[i].getHeight() + lineGap;
    }
}
