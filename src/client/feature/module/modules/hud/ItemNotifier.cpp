#include "pch.h"
#include "ItemNotifier.h"
#include "HudText.h"
#include "client/event/Eventing.h"
#include "client/event/events/UpdateEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/ItemStackBase.h"
#include "mc/common/world/actor/player/Inventory.h"
#include "mc/common/world/actor/player/Player.h"
#include "mc/common/world/actor/player/PlayerInventory.h"
#include <algorithm>

namespace {
constexpr int firstSlot = 0;
constexpr int slotCount = 36;
constexpr float textSize = 18.f;
constexpr float iconSize = 26.f;
constexpr float iconGap = 8.f;
constexpr float padX = 8.f;
constexpr float padY = 5.f;
constexpr float rowGap = 4.f;
constexpr std::size_t maxToasts = 5;
constexpr float fadeTime = 0.6f;

bool hasItem(SDK::ItemStack* stack) {
    if (!stack || IsBadReadPtr(stack, sizeof(SDK::ItemStackBase))) return false;
    if (!stack->item || IsBadReadPtr(stack->item, sizeof(void*))) return false;
    if (!*stack->item || IsBadReadPtr(*stack->item, 0x140)) return false;
    return stack->itemCount > 0;
}

std::string itemKey(SDK::ItemStack* stack) {
    if (!hasItem(stack)) return {};
    SDK::Item* item = stack->getItem();
    if (!item) return {};
    return item->id.getString() + ":" + std::to_string(stack->aux);
}

std::string prettyItemName(SDK::ItemStack* stack) {
    if (!hasItem(stack)) return {};
    SDK::Item* item = stack->getItem();
    if (!item) return {};

    std::string id = item->id.getString();
    if (const auto colon = id.find(':'); colon != std::string::npos) id = id.substr(colon + 1);
    if (id.empty()) id = "item";

    bool capitalise = true;
    for (char& c : id) {
        if (c == '_') {
            c = ' ';
            capitalise = true;
        } else if (capitalise && c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
            capitalise = false;
        } else {
            capitalise = false;
        }
    }
    return id;
}

SDK::Player* localPlayer() {
    SDK::ClientInstance* client = SDK::ClientInstance::get();
    return client ? client->getLocalPlayer() : nullptr;
}

SDK::ItemStack* findStack(std::string const& key) {
    SDK::Player* player = localPlayer();
    if (!player || !player->supplies || !player->supplies->inventory) return nullptr;

    for (int i = firstSlot; i < slotCount; ++i) {
        SDK::ItemStack* stack = player->supplies->inventory->getItem(i);
        if (!hasItem(stack)) continue;
        if (itemKey(stack) == key) return stack;
    }
    return nullptr;
}

void scanInventory(SDK::Player* player, std::map<std::string, int>& counts,
                   std::map<std::string, std::string>& names) {
    counts.clear();
    names.clear();
    if (!player || !player->supplies || !player->supplies->inventory) return;

    for (int i = firstSlot; i < slotCount; ++i) {
        SDK::ItemStack* stack = player->supplies->inventory->getItem(i);
        if (!hasItem(stack)) continue;

        const std::string key = itemKey(stack);
        if (key.empty()) continue;

        counts[key] += stack->itemCount;
        if (!names.contains(key)) names[key] = prettyItemName(stack);
    }
}
}

ItemNotifier::ItemNotifier()
    : HUDModule("itemnotifier", L"Item Notifier",
                L"Shows a toast with the icon, name and amount of newly picked-up items.", Module::HUD) {
    addSetting("plate", L"Plate", L"Draw a background behind the notifications.", plate);

    Setting::Condition plateCondition("plate");
    plateCondition.hideWhenUnmet = false;

    addSetting("plateColor", L"Plate colour", L"Fill colour of the plate.", plateColor, plateCondition);
    addSliderSetting("plateOpacity", L"Plate opacity", L"How solid the plate is.", plateOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), plateCondition);

    addSetting("textColor", L"Text colour", L"Colour of the item names.", textColor);
    addSetting("bold", L"Bold text", L"Draw the names in a heavier weight.", bold);
    addSliderSetting("duration", L"Duration", L"How long each notification stays on screen.", duration,
                     FloatValue(1.f), FloatValue(8.f), FloatValue(0.5f));
    addSetting("textOutput", L"Text Output",
               L"Format of each notification. Variables: {item} name, {amount} gained, {icon}", textOutput);

    Eventing::get().listen<UpdateEvent, &ItemNotifier::onUpdate>(this, 0, false);
    addSyncThemeSetting();
}

void ItemNotifier::onEnable() {
    counts.clear();
    toasts.clear();
    backdropIcons.clear();
    initialized = false;
}

void ItemNotifier::onDisable() {
    counts.clear();
    toasts.clear();
    backdropIcons.clear();
    initialized = false;
}

void ItemNotifier::onUpdate(Event&) {
    SDK::Player* player = localPlayer();

    std::map<std::string, int> current;
    std::map<std::string, std::string> names;
    scanInventory(player, current, names);

    // The first scan only records what was already there, so enabling the
    // module does not announce the whole inventory.
    if (!initialized) {
        counts = std::move(current);
        initialized = player != nullptr;
        return;
    }

    if (!player) {
        counts.clear();
        initialized = false;
        return;
    }

    for (auto const& [key, count] : current) {
        const auto old = counts.find(key);
        const int previous = old == counts.end() ? 0 : old->second;
        if (count <= previous) continue;

        const auto nameIt = names.find(key);
        if (nameIt == names.end() || nameIt->second.empty()) continue;

        Toast toast;
        toast.key = key;
        toast.name = util::StrToWStr(nameIt->second);
        toast.amount = count - previous;
        toast.created = std::chrono::steady_clock::now();
        toasts.push_back(std::move(toast));
    }

    // Keep the newest notifications and discard the oldest.
    if (toasts.size() > maxToasts) {
        toasts.erase(toasts.begin(), toasts.begin() + static_cast<std::ptrdiff_t>(toasts.size() - maxToasts));
    }

    counts = std::move(current);
}

void ItemNotifier::render(DrawUtil& ctx, bool isDefault, bool inEditor) {
    (void)isDefault;

    const auto now = std::chrono::steady_clock::now();
    const float lifetime = std::max(0.5f, static_cast<float>(std::get<FloatValue>(duration)));

    std::erase_if(toasts, [&](Toast const& toast) {
        const float age = std::chrono::duration<float>(now - toast.created).count();
        return age >= lifetime;
    });

    const bool preview = inEditor && toasts.empty();

    if (toasts.empty() && !preview) {
        backdropIcons.clear();
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    const auto font = std::get<BoolValue>(bold) ? Renderer::FontSelection::PrimaryBold
                                                : Renderer::FontSelection::PrimaryRegular;
    const bool drawPlate = std::get<BoolValue>(plate);
    const std::wstring format = std::get<TextValue>(textOutput).str;

    struct Row {
        hudtext::IconLayout layout;
        SDK::ItemStack* stack = nullptr;
        std::string key;
        float alpha = 1.f;
    };
    std::vector<Row> rows;
    rows.reserve(preview ? 1 : toasts.size());

    if (preview) {
        const auto layout = hudtext::layoutIconText(
            ctx, format, { { L"item", L"Item" }, { L"amount", L"1" } }, false, iconSize, iconGap, font, textSize);
        if (layout.visible()) rows.push_back({ layout, nullptr, {}, 1.f });
    } else {
        for (auto const& toast : toasts) {
            const float age = std::chrono::duration<float>(now - toast.created).count();
            float alpha = 1.f;
            if (age > lifetime - fadeTime) alpha = std::clamp((lifetime - age) / fadeTime, 0.f, 1.f);

            // Resolve the stack now instead of keeping a pointer across frames;
            // inventory updates can move the stack after a pickup.
            SDK::ItemStack* stack = findStack(toast.key);
            const auto layout = hudtext::layoutIconText(
                ctx, format, { { L"item", toast.name }, { L"amount", std::to_wstring(toast.amount) } },
                stack != nullptr, iconSize, iconGap, font, textSize);
            if (layout.visible()) rows.push_back({ layout, stack, toast.key, alpha });
        }
    }

    if (rows.empty()) {
        backdropIcons.clear();
        rect.right = rect.left;
        rect.bottom = rect.top;
        return;
    }

    float contentWidth = 0.f;
    float contentHeight = 0.f;
    for (auto const& row : rows) {
        contentWidth = std::max(contentWidth, row.layout.width);
        contentHeight += row.layout.height;
    }
    if (rows.size() > 1) contentHeight += rowGap * static_cast<float>(rows.size() - 1);

    const float totalWidth = contentWidth + padX * 2.f;
    const float totalHeight = contentHeight + padY * 2.f;
    d2d::Rect box { 0.f, 0.f, totalWidth, totalHeight };

    auto drawRowText = [&](DrawUtil& draw, Row const& row, float y) {
        d2d::Color color = std::get<ColorValue>(textColor).getMainColor();
        color.a *= row.alpha;
        auto drawPart = [&](std::wstring const& part, float x, float width) {
            if (part.empty() || width <= 0.f) return;
            draw.drawText({ padX + x, y, padX + x + width, y + row.layout.height }, part, color, font, textSize,
                          DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        };
        drawPart(row.layout.before, row.layout.beforeX, row.layout.beforeWidth);
        drawPart(row.layout.after, row.layout.afterX, row.layout.afterWidth);
    };

    if (ctx.isMinecraft()) {
        auto& dc = static_cast<MCDrawUtil&>(ctx);

        if (drawPlate) {
            d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
            fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
            dc.fillRoundedRectangle(box, fill, 5.f);
            // Flush the plate before item icons so it cannot cover them.
            dc.flush(false, true);
        }

        float y = padY;
        for (auto const& row : rows) {
            if (row.layout.iconShown && row.stack && hasItem(row.stack)) {
                dc.drawItem(row.stack,
                            { padX + row.layout.iconX, y + (row.layout.height - iconSize) / 2.f },
                            iconSize / 48.f, row.alpha);
            }
            drawRowText(dc, row, y);
            y += row.layout.height + rowGap;
        }

        backdropIcons.clear();
        rect.right = rect.left + box.right;
        rect.bottom = rect.top + box.bottom;
        dc.flush();
        return;
    }

    if (drawPlate) {
        d2d::Color fill = std::get<ColorValue>(plateColor).getMainColor();
        fill.a *= static_cast<float>(std::get<FloatValue>(plateOpacity));
        ctx.fillRoundedRectangle(box, fill, 5.f);
    }

    backdropIcons.clear();
    float y = padY;
    for (auto const& row : rows) {
        if (row.layout.iconShown && row.stack && hasItem(row.stack)) {
            backdropIcons.push_back({ row.key,
                                      { padX + row.layout.iconX, y + (row.layout.height - iconSize) / 2.f },
                                      iconSize, row.alpha });
        }
        drawRowText(ctx, row, y);
        y += row.layout.height + rowGap;
    }

    rect.right = rect.left + box.right;
    rect.bottom = rect.top + box.bottom;
    ctx.flush();
}

void ItemNotifier::renderMcBackdrop(MCDrawUtil& dc) {
    for (auto const& icon : backdropIcons) {
        // Resolve again for the Minecraft pass and validate right before the
        // item renderer sees it.
        SDK::ItemStack* stack = findStack(icon.key);
        if (!hasItem(stack)) continue;
        dc.drawItem(stack, icon.pos, icon.size / 48.f, icon.opacity);
    }
    backdropIcons.clear();
}
