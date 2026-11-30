#include "pch.h"
#include "ItemTracker.h"
#include "util/DrawContext.h"
#include "util/Util.h"
#include "util/WorldToScreen.h"
#include "client/event/Eventing.h"
#include "client/event/events/RenderOverlayEvent.h"
#include "mc/common/client/game/ClientInstance.h"
#include "mc/common/world/Minecraft.h"
#include "mc/common/world/Item.h"
#include "mc/common/world/ItemStack.h"
#include "mc/common/world/actor/Actor.h"
#include "mc/common/world/actor/item/ItemActor.h"
#include "mc/deps/core/StringUtils.h"
#include <algorithm>
#include <string>
#include <vector>

namespace {
    std::string lower(std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return text;
    }

    std::string itemKey(SDK::ItemStackBase* stack) {
        if (!stack || !stack->item) return {};
        SDK::Item* item = *stack->item;
        if (!item || IsBadReadPtr(item, sizeof(SDK::Item))) return {};
        return lower(item->id.getString());
    }
}

ItemTracker::ItemTracker()
    : Module("itemtracker", L"Item Tracker", L"Highlights dropped items so they stand out.", Module::GAME) {
    Eventing::get().listen<RenderOverlayEvent, &ItemTracker::onRenderOverlay>(this, 4, true);

    addSliderSetting("range", L"Range", L"How far away dropped items are highlighted.", range, FloatValue(4.f),
                     FloatValue(96.f), FloatValue(1.f));
    addSetting("filter", L"Filter", L"Only highlight items whose id contains this text. Empty means all items.",
               filter);
    addSetting("color", L"Box colour", L"Colour of the outline and the fill.", color);
    addSetting("fill", L"Fill", L"Tint the area inside the box.", fill);

    Setting::Condition fillCondition("fill");
    fillCondition.hideWhenUnmet = false;
    addSliderSetting("fillOpacity", L"Fill opacity", L"How solid the fill is.", fillOpacity, FloatValue(0.f),
                     FloatValue(1.f), FloatValue(0.01f), fillCondition);

    addSliderSetting("thickness", L"Outline", L"Thickness of the box outline, in pixels.", thickness, FloatValue(0.f),
                     FloatValue(4.f), FloatValue(0.5f));
    addSetting("showCount", L"Stack count", L"Write the combined stack count above the box when it is more than one.",
               showCount);

    auto combine = addSliderSetting("combineThreshold", L"Combine threshold",
                                    L"Stacks of the same item within this many blocks share one count label.",
                                    combineThreshold, FloatValue(0.5f), FloatValue(16.f), FloatValue(0.5f));
    combine->advanced = true;
}

void ItemTracker::onRenderOverlay(Event& evGeneric) {
    if (!isEnabled()) return;

    auto& ev = reinterpret_cast<RenderOverlayEvent&>(evGeneric);
    if (!ev.getDeviceContext()) return;

    SDK::ClientInstance* client = SDK::ClientInstance::get();
    if (!client || !client->minecraft) return;

    SDK::LocalPlayer* player = client->getLocalPlayer();
    SDK::Level* level = client->minecraft->getLevel();
    if (!player || !level) return;

    const float maxRange = std::get<FloatValue>(range);
    const std::string filterText = lower(util::WStrToStr(std::get<TextValue>(filter).str));
    const d2d::Color boxColor = std::get<ColorValue>(color).getMainColor();
    const bool drawFill = std::get<BoolValue>(fill).value;
    const float opacity = std::get<FloatValue>(fillOpacity);
    const float outline = std::get<FloatValue>(thickness);
    const bool countLabel = std::get<BoolValue>(showCount).value;
    const float combineRange = std::get<FloatValue>(combineThreshold);
    const Vec3 playerPos = player->getPos();

    // Everything that gets a box, kept so the count labels can be combined
    // across nearby stacks of the same item.
    struct Tracked {
        std::string key;
        int count = 0;
        Vec3 pos {};
        d2d::Rect box {};
        bool valid = false;
    };
    std::vector<Tracked> tracked;

    D2DUtil dc;

    for (SDK::Actor* actor : level->getRuntimeActorList()) {
        if (!actor || IsBadReadPtr(actor, sizeof(SDK::Actor)) || !actor->isItem()) continue;

        auto* itemActor = reinterpret_cast<SDK::ItemActor*>(actor);
        if (IsBadReadPtr(itemActor, sizeof(SDK::ItemActor))) continue;

        SDK::ItemStack* stack = itemActor->getItemStack();
        if (!stack || IsBadReadPtr(stack, sizeof(SDK::ItemStackBase))) continue;

        const int count = static_cast<int>(stack->itemCount);
        if (count <= 0) continue;

        const std::string key = itemKey(stack);
        if (!filterText.empty() && key.find(filterText) == std::string::npos) continue;

        const Vec3 pos = actor->getPos();
        if (playerPos.distance(pos) > maxRange) continue;

        // Project the eight corners of the item's hitbox and take the screen
        // space bounds of whatever projects in front of the camera.
        const AABB& bounds = actor->getBoundingBox();
        const float xs[2] { bounds.lower.x, bounds.higher.x };
        const float ys[2] { bounds.lower.y, bounds.higher.y };
        const float zs[2] { bounds.lower.z, bounds.higher.z };

        bool any = false;
        float minX = 0.f, minY = 0.f, maxX = 0.f, maxY = 0.f;
        for (float x : xs) {
            for (float y : ys) {
                for (float z : zs) {
                    auto screen = WorldToScreen::convert(Vec3 { x, y, z });
                    if (!screen) continue;
                    if (!any) {
                        minX = maxX = screen->x;
                        minY = maxY = screen->y;
                        any = true;
                    } else {
                        minX = (std::min)(minX, screen->x);
                        minY = (std::min)(minY, screen->y);
                        maxX = (std::max)(maxX, screen->x);
                        maxY = (std::max)(maxY, screen->y);
                    }
                }
            }
        }
        if (!any) continue;

        const d2d::Rect box { minX, minY, maxX, maxY };

        if (drawFill) {
            d2d::Color fillColor = boxColor;
            fillColor.a *= opacity;
            dc.fillRectangle(box, fillColor);
        }
        if (outline > 0.f) {
            dc.drawRectangle(box, boxColor, outline);
        }

        tracked.push_back(Tracked { key, count, pos, box, true });
    }

    if (!countLabel) return;

    // Only the first stack of a cluster carries the label; its count is the sum
    // of every matching stack within the combine threshold, so a nearby pile is
    // not a column of separate "x64" labels.
    for (std::size_t i = 0; i < tracked.size(); ++i) {
        const Tracked& item = tracked[i];
        if (!item.valid) continue;

        bool hasEarlier = false;
        for (std::size_t j = 0; j < i && !hasEarlier; ++j) {
            if (tracked[j].valid && tracked[j].key == item.key &&
                tracked[j].pos.distance(item.pos) <= combineRange) {
                hasEarlier = true;
            }
        }
        if (hasEarlier) continue;

        int total = 0;
        for (const Tracked& other : tracked) {
            if (other.valid && other.key == item.key && other.pos.distance(item.pos) <= combineRange) {
                total += other.count;
            }
        }
        if (total <= 1) continue;

        const std::wstring label = std::to_wstring(total) + L"x";
        const Vec2 measured = dc.getTextSize(label, Renderer::FontSelection::PrimaryRegular, 15.f, false);
        const float left = (item.box.left + item.box.right) * 0.5f - measured.x * 0.5f;
        const float top = item.box.top - measured.y - 2.f;
        dc.drawText(d2d::Rect { left, top, left + measured.x, top + measured.y }, label, boxColor,
                    Renderer::FontSelection::PrimaryRegular, 15.f, DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
    }
}
